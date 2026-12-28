#include "rd_devices.h"
#include "rd_design.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    rd_trust book;
    rd_device *current;
    int index,added;
} device_editor;
static const unsigned permits[]={RD_ACCESS_CONTROL,RD_ACCESS_EXCHANGE,RD_ACCESS_SOUND,RD_ACCESS_AI};
static void self_label(HWND w){
    wchar_t text[86]=L"Ключ не передаётся",key[48];
    if(IsDlgButtonChecked(w,2201)==BST_CHECKED){
        if(!rd_device_self(key))swprintf(text,86,L"Ваш ключ    %ls",key);
        else{CheckDlgButton(w,2201,BST_UNCHECKED);wcscpy(text,L"Не удалось открыть ключ устройства.");}
    }
    SetDlgItemTextW(w,2202,text);
}
static void populate(HWND w,device_editor *ed){
    SendDlgItemMessageW(w,2205,CB_RESETCONTENT,0,0);
    for(unsigned i=0;i<ed->book.count;i++){
        const rd_device *d=ed->book.devices+i;
        wchar_t label[80];
        swprintf(label,80,L"%ls%ls",d->mask?L"":L"Блокировка · ",*d->name?d->name:L"Текущее устройство");
        SendDlgItemMessageW(w,2205,CB_ADDSTRING,0,(LPARAM)label);
    }
    if(!ed->book.count){
        SendDlgItemMessageW(w,2205,CB_ADDSTRING,0,(LPARAM)L"Нет сохранённых устройств");
        ed->index=-1;
    }
    SendDlgItemMessageW(w,2205,CB_SETCURSEL,ed->index<0?0:ed->index,0);
}
static void fields(HWND w,device_editor *ed){
    int selected=ed->index>=0&&(unsigned)ed->index<ed->book.count;
    EnableWindow(GetDlgItem(w,2205),selected&&!ed->current);
    EnableWindow(GetDlgItem(w,2206),selected&&!ed->current);
    EnableWindow(GetDlgItem(w,2203),ed->book.count>0);
    for(int id=2208;id<=2212;id++)EnableWindow(GetDlgItem(w,id),selected);
    rd_device empty={0};
    const rd_device *d=selected?ed->book.devices+ed->index:&empty;
    wchar_t key[48],text[96];
    if(selected){rd_key_label(d->key,key);swprintf(text,96,L"Ключ    %ls",key);}
    else wcscpy(text,L"Сохранить устройство можно в окне входящего сеанса.");
    SetDlgItemTextW(w,2207,text);
    SetDlgItemTextW(w,2208,d->name);
    for(int i=0;i<4;i++)CheckDlgButton(w,2209+i,d->mask&permits[i]?BST_CHECKED:BST_UNCHECKED);
    EnableWindow(GetDlgItem(w,2214),selected);
    CheckDlgButton(w,2214,selected&&!d->mask?BST_CHECKED:BST_UNCHECKED);
    for(int id=2209;id<=2211;id++)EnableWindow(GetDlgItem(w,id),selected&&d->mask);
    EnableWindow(GetDlgItem(w,2212),(d->mask&RD_ACCESS_CONTROL)!=0);
}
static int capture(HWND w,device_editor *ed){
    if(ed->index<0)return 1;
    rd_device *d=ed->book.devices+ed->index;
    wchar_t name[48]={0};
    GetDlgItemTextW(w,2208,name,48);
    if(!*name||wcsspn(name,L" \t")==wcslen(name)||wcspbrk(name,L"\r\n\t")){
        MessageBoxW(w,L"Введите имя устройства.",L"Доверенные устройства",MB_ICONINFORMATION);
        SetFocus(GetDlgItem(w,2208));return 0;
    }
    wcscpy(d->name,name);d->mask=RD_ACCESS_VIEW;
    for(int i=0;i<4;i++)if(IsDlgButtonChecked(w,2209+i)==BST_CHECKED)d->mask|=permits[i];
    if(IsDlgButtonChecked(w,2214)==BST_CHECKED)d->mask=0;
    return 1;
}
static INT_PTR CALLBACK procedure(HWND w,UINT m,WPARAM a,LPARAM b){
    INT_PTR color=rd_colors(m,a,b,PAPER);if(color)return color;
    device_editor *ed=(device_editor *)GetWindowLongPtrW(w,GWLP_USERDATA);
    if(m==WM_INITDIALOG){
        ed=(device_editor *)b;SetWindowLongPtrW(w,GWLP_USERDATA,b);rd_brand_window(w);
        rd_textfont(GetDlgItem(w,2200),19,600);rd_textfont(GetDlgItem(w,2204),19,600);
        rd_style(GetDlgItem(w,2206),RD_SECONDARY,0,PAPER);
        rd_style(GetDlgItem(w,IDOK),RD_PRIMARY,0,PAPER);
        rd_style(GetDlgItem(w,IDCANCEL),RD_SECONDARY,0,PAPER);
        const int checks[]={2201,2203,2209,2210,2211,2212,2214};
        for(unsigned i=0;i<ARRAYSIZE(checks);i++)rd_style(GetDlgItem(w,checks[i]),RD_PLAIN,0,PAPER);
        SendDlgItemMessageW(w,2208,EM_SETLIMITTEXT,47,0);
        CheckDlgButton(w,2201,ed->book.advertise?BST_CHECKED:BST_UNCHECKED);
        CheckDlgButton(w,2203,ed->book.listed_only?BST_CHECKED:BST_UNCHECKED);
        self_label(w);populate(w,ed);fields(w,ed);
        if(ed->added)SetDlgItemTextW(w,IDOK,L"Запомнить");
        return TRUE;
    }
    if(m!=WM_COMMAND||!ed)return FALSE;
    switch(LOWORD(a)){
    case IDCANCEL:EndDialog(w,IDCANCEL);return TRUE;
    case 2201:self_label(w);return TRUE;
    case 2205:
        if(!ed->current&&HIWORD(a)==CBN_SELCHANGE){
            int next=(int)SendDlgItemMessageW(w,2205,CB_GETCURSEL,0,0);
            if(capture(w,ed)&&next>=0&&(unsigned)next<ed->book.count)ed->index=next;
            populate(w,ed);fields(w,ed);
        }
        return TRUE;
    case 2206:
        if(ed->current||ed->index<0)return TRUE;
        if(ed->book.listed_only&&ed->book.count==1&&IsDlgButtonChecked(w,2203)==BST_CHECKED){
            MessageBoxW(w,L"Сначала отключите режим входа только для доверенных устройств.",
                        L"Доверенные устройства",MB_ICONINFORMATION);return TRUE;
        }
        if(MessageBoxW(w,L"Убрать компьютер из доверенных устройств при сохранении?",
           L"Доверенные устройства",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES)return TRUE;
        ed->book.count--;
        memmove(ed->book.devices+ed->index,ed->book.devices+ed->index+1,
                (ed->book.count-ed->index)*sizeof(rd_device));
        memset(ed->book.devices+ed->book.count,0,sizeof(rd_device));
        if(!ed->book.count)CheckDlgButton(w,2203,BST_UNCHECKED);
        ed->index=0;populate(w,ed);fields(w,ed);return TRUE;
    case 2214:{
        int on=IsDlgButtonChecked(w,2214)!=BST_CHECKED;
        for(int i=2209;i<=2211;i++)EnableWindow(GetDlgItem(w,i),on);
        EnableWindow(GetDlgItem(w,2212),on&&IsDlgButtonChecked(w,2209)==BST_CHECKED);
        return TRUE;
    }
    case 2209:{
        int on=IsDlgButtonChecked(w,2209)==BST_CHECKED;
        EnableWindow(GetDlgItem(w,2212),on);
        if(!on)CheckDlgButton(w,2212,BST_UNCHECKED);
        return TRUE;
    }
    case IDOK:{
        if(!capture(w,ed))return TRUE;
        unsigned strict=IsDlgButtonChecked(w,2203)==BST_CHECKED;
        if(strict&&!ed->book.listed_only&&MessageBoxW(w,L"Отклонять все подключения с незнакомых устройств? Старые версии и другие платформы без ключа тоже не смогут подключиться.",
            L"Ограничение входа",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES)return TRUE;
        int allowed=0;
        for(unsigned i=0;i<ed->book.count;i++)if(ed->book.devices[i].mask)allowed=1;
        if(strict&&!allowed){
            MessageBoxW(w,L"Оставьте хотя бы одно разрешённое устройство или отключите строгий режим.",
                        L"Доверенные устройства",MB_ICONWARNING);return TRUE;
        }
        ed->book.listed_only=strict;
        ed->book.advertise=IsDlgButtonChecked(w,2201)==BST_CHECKED;
        if(rd_trust_write(&ed->book)){
            MessageBoxW(w,L"Не удалось сохранить список.",L"Доверенные устройства",MB_ICONERROR);return TRUE;
        }
        if(ed->current&&ed->index>=0)*ed->current=ed->book.devices[ed->index];
        EndDialog(w,IDOK);return TRUE;
    }}
    return FALSE;
}
int rd_devices_dialog(HWND parent,rd_device *current){
    device_editor ed={0};
    if(rd_trust_read(&ed.book)){
        MessageBoxW(parent,L"Не удалось открыть профиль устройств. Проверьте учётную запись Windows.",
                    L"Доверенные устройства",MB_ICONERROR);return 0;
    }
    ed.current=current;
    if(current){
        unsigned i=0;
        while(i<ed.book.count&&memcmp(ed.book.devices[i].key,current->key,64))i++;
        if(i==ed.book.count){
            if(i==RD_DEVICE_LIMIT){MessageBoxW(parent,L"Список заполнен.",L"Доверенные устройства",MB_ICONINFORMATION);return 0;}
            ed.book.devices[i]=*current;
            ed.book.devices[i].mask=RD_ACCESS_VIEW;
            ed.added=1;ed.book.count++;
        }
        ed.index=(int)i;
    }
    return DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(114),parent,procedure,(LPARAM)&ed)==IDOK;
}
