#include "rd_access.h"
#include "rd_pair.h"
#include "rd_design.h"
#include <wincrypt.h>
#include <wchar.h>

int rd_policy_read(rd_policy *p) {
    wchar_t file[MAX_PATH];
    *p=(rd_policy){.version=1,.automatic=RD_POLICY_FULL,.requests=1};
    if(rd_profile_path(file,L"access.dat"))return -1;
    HANDLE h=CreateFileW(file,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(h==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND?0:-1;
    BYTE blob[2048];
    DATA_BLOB enc={0,blob},plain={0};
    int ok=ReadFile(h,blob,sizeof(blob),&enc.cbData,NULL)&&enc.cbData>0&&enc.cbData<sizeof(blob);
    CloseHandle(h);
    if(!ok||!CryptUnprotectData(&enc,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&plain))return -1;
    ok=plain.cbData==sizeof(*p);
    if(ok)memcpy(p,plain.pbData,sizeof(*p));
    SecureZeroMemory(plain.pbData,plain.cbData);
    LocalFree(plain.pbData);
    return ok&&p->version==1&&p->automatic<=RD_POLICY_FULL&&p->has_key<=1&&p->requests<=2&&p->lock_on_end<=1&&p->idle_minutes<=1440?1:-1;
}
int rd_policy_write(rd_policy *p) {
    wchar_t file[MAX_PATH],temp[MAX_PATH];
    DATA_BLOB data={sizeof(*p),(BYTE*)p},enc={0};
    if(rd_profile_path(file,L"access.dat")||rd_profile_path(temp,L"access.new")||
       !CryptProtectData(&data,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&enc))return -1;
    HANDLE h=CreateFileW(temp,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    DWORD n=0;int ok=0;
    if(h!=INVALID_HANDLE_VALUE){
        ok=WriteFile(h,enc.pbData,enc.cbData,&n,NULL)&&n==enc.cbData&&FlushFileBuffers(h);
        CloseHandle(h);
        ok=ok&&MoveFileExW(temp,file,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
        if(!ok)DeleteFileW(temp);
    }
    LocalFree(enc.pbData);
    return ok?0:-1;
}
static int update_password(HWND w,rd_policy *policy) {
    wchar_t a[98]={0},b[98]={0};
    char pass[193]={0},id[10];
    GetDlgItemTextW(w,1811,a,98);GetDlgItemTextW(w,1812,b,98);
    int ok=1;
    if(*a||*b) {
        ok=!wcscmp(a,b)&&WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,a,-1,pass,sizeof(pass),NULL,NULL)
           &&rd_personal_valid(pass)&&!rd_id_load(id)&&!rd_personal_key(id,pass,policy->key);
        if(ok)policy->has_key=1;
    }
    SecureZeroMemory(a,sizeof(a));SecureZeroMemory(b,sizeof(b));SecureZeroMemory(pass,sizeof(pass));
    return ok;
}
static INT_PTR CALLBACK policy_proc(HWND w,UINT m,WPARAM a,LPARAM b) {
    INT_PTR color=rd_colors(m,a,b,PAPER);
    if(color)return color;
    rd_policy *p=(rd_policy*)GetWindowLongPtrW(w,GWLP_USERDATA);
    if(m==WM_INITDIALOG){
        p=(rd_policy*)b;
        SetWindowLongPtrW(w,GWLP_USERDATA,b);
        rd_brand_window(w);
        rd_textfont(GetDlgItem(w,1810),20,600);
        rd_style(GetDlgItem(w,IDOK),RD_PRIMARY,0,PAPER);
        rd_style(GetDlgItem(w,IDCANCEL),RD_SECONDARY,0,PAPER);
        rd_style(GetDlgItem(w,1813),RD_SECONDARY,0,PAPER);
        rd_style(GetDlgItem(w,1817),RD_PLAIN,0,PAPER);
        rd_style(GetDlgItem(w,1819),RD_PLAIN,0,PAPER);
        CheckDlgButton(w,1819,p->lock_on_end?BST_CHECKED:BST_UNCHECKED);
        SetDlgItemTextW(w,1810,p->has_key?L"Постоянный пароль установлен":L"Постоянный пароль");
        EnableWindow(GetDlgItem(w,1813),p->has_key);
        for(int i=1811;i<=1812;i++)SendDlgItemMessageW(w,i,EM_SETLIMITTEXT,96,0);
        const wchar_t *names[]={L"Спрашивать разрешение владельца",L"Сразу разрешать просмотр",
            L"Сразу разрешать просмотр и управление",L"Полный доступ без подтверждения"};
        for(unsigned i=0;i<ARRAYSIZE(names);i++)SendDlgItemMessageW(w,1814,CB_ADDSTRING,0,(LPARAM)names[i]);
        SendDlgItemMessageW(w,1814,CB_SETCURSEL,p->automatic,0);
        const wchar_t *requests[]={L"Отключить запросы по ID",L"Принимать по ID, в том числе в трее",L"Принимать по ID только при открытом окне"};
        for(unsigned i=0;i<3;i++)SendDlgItemMessageW(w,1815,CB_ADDSTRING,0,(LPARAM)requests[i]);
        SendDlgItemMessageW(w,1815,CB_SETCURSEL,p->requests,0);
        CheckDlgButton(w,1817,p->idle_minutes?BST_CHECKED:BST_UNCHECKED);
        SendDlgItemMessageW(w,1818,EM_SETLIMITTEXT,4,0);
        SetDlgItemInt(w,1818,p->idle_minutes?p->idle_minutes:10,FALSE);
        return TRUE;
    }
    if(m==WM_COMMAND&&LOWORD(a)==1813){
        if(MessageBoxW(w,L"Удалить постоянный пароль после сохранения настроек?",L"Remote Desktop",MB_YESNO|MB_DEFBUTTON2)==IDYES) {
            SecureZeroMemory(p->key,sizeof(p->key));p->has_key=0;
            SetDlgItemTextW(w,1811,L"");SetDlgItemTextW(w,1812,L"");
            SetDlgItemTextW(w,1810,L"Пароль будет удалён при сохранении");
            EnableWindow(GetDlgItem(w,1813),FALSE);
        }
        return TRUE;
    }
    if(m==WM_COMMAND&&LOWORD(a)==IDOK){
        p->automatic=(DWORD)SendDlgItemMessageW(w,1814,CB_GETCURSEL,0,0);
        p->requests=(DWORD)SendDlgItemMessageW(w,1815,CB_GETCURSEL,0,0);
        p->lock_on_end=IsDlgButtonChecked(w,1819)==BST_CHECKED;
        p->idle_minutes=IsDlgButtonChecked(w,1817)?GetDlgItemInt(w,1818,NULL,FALSE):0;
        if(p->requests>2||p->idle_minutes>1440||(!p->idle_minutes&&IsDlgButtonChecked(w,1817))){
            SetDlgItemTextW(w,1816,L"Укажите время ожидания от 1 до 1440 минут.");return TRUE;
        }
        if(!update_password(w,p)) {
            SetDlgItemTextW(w,1816,L"Пароли должны совпадать. Используйте от 8 символов без учёта пробелов.");
            return TRUE;
        }
        if(p->automatic>RD_POLICY_FULL||rd_policy_write(p)) {
            SetDlgItemTextW(w,1816,L"Не удалось сохранить настройки в вашем профиле.");
            return TRUE;
        }
        EndDialog(w,IDOK);return TRUE;
    }
    if(m==WM_CLOSE||(m==WM_COMMAND&&LOWORD(a)==IDCANCEL)){EndDialog(w,IDCANCEL);return TRUE;}
    if(m==WM_DESTROY){
        for(int i=1811;i<=1812;i++){SetDlgItemTextW(w,i,L"");SendDlgItemMessageW(w,i,EM_EMPTYUNDOBUFFER,0,0);}
    }
    return FALSE;
}
int rd_policy_dialog(HWND parent) {
    rd_policy p;
    int rc=rd_policy_read(&p);
    if(rc<0)MessageBoxW(parent,L"Не удалось прочитать защищённые настройки входа.",L"Remote Desktop",MB_ICONWARNING);
    else rc=DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(112),parent,policy_proc,(LPARAM)&p)==IDOK;
    SecureZeroMemory(&p,sizeof(p));
    return rc;
}
