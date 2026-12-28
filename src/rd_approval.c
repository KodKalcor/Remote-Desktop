#include "rd_agent.h"
#include <commctrl.h>
#include <shellapi.h>
#include <wchar.h>

static HRESULT CALLBACK deadline(HWND h,UINT message,WPARAM elapsed,LPARAM data,LONG_PTR ctx) {
    (void)data;
    (void)ctx;
    if (message==TDN_TIMER && elapsed>30000) SendMessageW(h,TDM_CLICK_BUTTON,IDNO,0);
    return S_OK;
}

int rd_call_confirm(HWND panel,const rd_call *c) {
    static const wchar_t *names[RD_TOOL_COUNT]={
        L"Состояние",L"Снимок экрана",L"Переместить курсор",L"Щелчок",L"Двойной щелчок",
        L"Щелчок правой кнопкой",L"Прокрутить",L"Перетащить",L"Напечатать текст",
        L"Нажать клавишу",L"Сочетание клавиш",L"Открыть приложение",
        L"Список мониторов",L"Переключить монитор",L"Передать заголовок активного окна",
        L"Передать видимые подписи и координаты элементов активного окна",L"Найти подписи в активном окне",
        L"Распознать текст в активном окне и передать его агенту",L"Дождаться активного окна",L"Остановить ИИ"
    };
    wchar_t text[1500],arg[1025];
    if(c->tool==RD_SELECT_MONITOR)
        swprintf(text,1500,L"Переключить показ на монитор %d? Для нового экрана потребуется повторно включить ИИ.",c->x);
    else if(c->tool==RD_ACTIVE_WINDOW||c->tool==RD_UI_TREE||c->tool==RD_READ_TEXT)
        swprintf(text,1500,L"%ls.\n\nПроверьте, что в окне нет конфиденциальных данных.",names[c->tool]);
    else if (c->tool>=RD_TYPE) {
        if (!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,c->argument,-1,arg,1025)) return 0;
        for (const wchar_t *p=arg;*p;++p)
            if ((*p>=0x202a && *p<=0x202e) || (*p>=0x2066 && *p<=0x2069)) return 0;
        if(c->tool==RD_WAIT_WINDOW)swprintf(text,1500,L"%ls в течение %d мс. Вернётся только результат поиска.\n\n%ls",names[c->tool],c->steps,arg);
        else swprintf(text,1500,L"%ls\n\n%ls",names[c->tool],arg);
    } else if (c->tool==RD_DRAG)
        swprintf(text,1500,L"Перетащить (%d, %d) → (%d, %d)",c->x,c->y,c->to_x,c->to_y);
    else if (c->tool==RD_SCROLL)
        swprintf(text,1500,L"Прокрутить на %d в точке (%d, %d)",c->steps,c->x,c->y);
    else swprintf(text,1500,L"%ls (%d, %d)",names[c->tool],c->x,c->y);
    TASKDIALOGCONFIG dialog={.cbSize=sizeof(dialog),.hwndParent=panel,
        .dwFlags=TDF_ALLOW_DIALOG_CANCELLATION|TDF_CALLBACK_TIMER|TDF_SIZE_TO_CONTENT,
        .pszWindowTitle=L"Remote Desktop   ·   ИИ-агенты",
        .pszMainInstruction=L"Разрешить ИИ-агенту это действие на вашем ПК?",
        .pszContent=text,.pszFooter=L"Без ответа запрос будет отклонён через 30 секунд.",
        .dwCommonButtons=TDCBF_YES_BUTTON|TDCBF_NO_BUTTON,.nDefaultButton=IDNO,
        .pfCallback=deadline};
    int button=IDNO;
    HWND target=GetForegroundWindow();
    if (TaskDialogIndirect(&dialog,&button,NULL,NULL)!=S_OK || button!=IDYES) return 0;
    if (target && IsWindow(target)) SetForegroundWindow(target);
    if (c->tool==RD_TYPE || c->tool==RD_SHORTCUT || c->tool==RD_PRESS)
        return target && GetForegroundWindow()==target && GetAncestor(target,GA_ROOTOWNER)!=panel;
    return 1;
}

static int pointer(int (*apply)(rd_input_event *),int x,int y,int w,int h,
                   rd_input_type type,rd_mouse_button button,int steps) {
    rd_input_event event={.type=type};
    event.data.mouse.x=MulDiv(x,65535,w-1);
    event.data.mouse.y=MulDiv(y,65535,h-1);
    event.data.mouse.button=button;
    event.data.mouse.wheel_delta=steps*WHEEL_DELTA;
    return apply(&event);
}

int rd_call_execute(const rd_call *c,rd_input_injector *input,int w,int h,
                    int (*apply)(rd_input_event *)) {
    if (!input || w<2 || h<2||c->tool<RD_MOVE||c->tool>RD_OPEN) return -1;
    if (c->tool==RD_TYPE) return rd_input_text(input,c->argument);
    if (c->tool==RD_OPEN) {
        wchar_t path[MAX_PATH];
        UINT n=GetSystemDirectoryW(path,MAX_PATH);
        if (!n || n>=MAX_PATH-14) return -1;
        wcscat(path,!strcmp(c->argument,"notepad") ? L"\\notepad.exe" : L"\\calc.exe");
        return (INT_PTR)ShellExecuteW(NULL,L"open",path,NULL,NULL,SW_SHOWNORMAL)>32 ? 0 : -1;
    }
    if (c->tool==RD_PRESS || c->tool==RD_SHORTCUT) {
        static const struct {const char *name; int key;} keys[]={
            {"Enter",VK_RETURN},{"Tab",VK_TAB},{"Escape",VK_ESCAPE},{"Backspace",VK_BACK},
            {"Space",VK_SPACE},{"Left",VK_LEFT},{"Right",VK_RIGHT},{"Up",VK_UP},{"Down",VK_DOWN},
            {"Home",VK_HOME},{"End",VK_END},{"PageUp",VK_PRIOR},{"PageDown",VK_NEXT},{"Delete",VK_DELETE}
        };
        rd_input_event ev[4]={0};
        size_t count=c->tool==RD_PRESS ? 2 : 4;
        if (count==4) {
            ev[0].data.key.key=ev[3].data.key.key=RD_KEY_CTRL;
            ev[1].data.key.key=ev[2].data.key.key=(rd_key_code)c->argument[5];
        } else {
            for (size_t i=0;i<ARRAYSIZE(keys);++i)
                if (!strcmp(keys[i].name,c->argument)) ev[0].data.key.key=ev[1].data.key.key=keys[i].key;
            if (!ev[0].data.key.key) return -1;
        }
        for (size_t i=0;i<count;++i) ev[i].type=i<count/2?RD_INPUT_KEY_DOWN:RD_INPUT_KEY_UP;
        return rd_input_inject_batch(input,ev,count);
    }
    if (c->tool<RD_MOVE || c->tool>RD_DRAG) return -1;
    rd_mouse_button btn=c->tool==RD_RIGHT_CLICK ? RD_MOUSE_RIGHT : RD_MOUSE_LEFT;
    if (pointer(apply,c->x,c->y,w,h,RD_INPUT_MOUSE_MOVE,btn,0)) return -1;
    if (c->tool==RD_MOVE) return 0;
    if (c->tool==RD_SCROLL) return pointer(apply,c->x,c->y,w,h,RD_INPUT_MOUSE_WHEEL,btn,c->steps);
    for (int i=0;i<(c->tool==RD_DOUBLE_CLICK?2:1);++i) {
        if (pointer(apply,c->x,c->y,w,h,RD_INPUT_MOUSE_DOWN,btn,0)) return -1;
        int x=c->x,y=c->y;
        if (c->tool==RD_DRAG) {
            for (int j=1;j<=16;++j) {
                x=c->x+MulDiv(c->to_x-c->x,j,16);
                y=c->y+MulDiv(c->to_y-c->y,j,16);
                Sleep(10);
                if (pointer(apply,x,y,w,h,RD_INPUT_MOUSE_MOVE,btn,0)) return -1;
            }
        }
        if (pointer(apply,x,y,w,h,RD_INPUT_MOUSE_UP,btn,0)) return -1;
    }
    return 0;
}
