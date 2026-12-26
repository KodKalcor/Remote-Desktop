#include "rd_agent.h"
#include "rd_design.h"

static INT_PTR CALLBACK agent_dialog(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    INT_PTR color=rd_colors(msg,wp,lp,PAPER);
    if(color)return color;
    if(msg==WM_INITDIALOG) {
        rd_brand_window(w);
        rd_textfont(GetDlgItem(w,1800),19,600);
        rd_style(GetDlgItem(w,IDOK),RD_PRIMARY,0xe8c8,PAPER);
        rd_style(GetDlgItem(w,IDCANCEL),RD_SECONDARY,0,PAPER);
        for(size_t i=0;rd_agent_preset_at(i);i++)
            SendDlgItemMessageW(w,1801,CB_ADDSTRING,0,(LPARAM)rd_agent_preset_at(i)->label);
        SendDlgItemMessageW(w,1801,CB_SETCURSEL,0,0);
    }
    if(msg==WM_INITDIALOG || (msg==WM_COMMAND&&LOWORD(wp)==1801&&HIWORD(wp)==CBN_SELCHANGE)) {
        int i=(int)SendDlgItemMessageW(w,1801,CB_GETCURSEL,0,0);
        const rd_agent_preset *preset=rd_agent_preset_at((size_t)i);
        if(!preset)return FALSE;
        wchar_t value[RD_CONFIG_CHARS];
        int ok=!rd_agent_config(preset->format,value);
        SetDlgItemTextW(w,1802,preset->where);
        SetDlgItemTextW(w,1803,ok?value:L"Не удалось определить путь к rd-mcp.exe");
        SetDlgItemTextW(w,IDOK,L"Скопировать");
        EnableWindow(GetDlgItem(w,IDOK),ok);
        return TRUE;
    }
    if(msg==WM_COMMAND&&LOWORD(wp)==IDOK) {
        wchar_t text[RD_CONFIG_CHARS];
        if(GetDlgItemTextW(w,1803,text,ARRAYSIZE(text)))
            SetDlgItemTextW(w,IDOK,rd_clip_set(w,text)?L"Ошибка копирования":L"Скопировано");
        return TRUE;
    }
    if(msg==WM_CLOSE||(msg==WM_COMMAND&&LOWORD(wp)==IDCANCEL)) {
        EndDialog(w,0);return TRUE;
    }
    return FALSE;
}
void rd_agent_settings(HWND owner) {
    DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(111),owner,agent_dialog,0);
}
