/* Read-only UI Automation. A worker only visits labels in the approved
 * process and visible portion of a single user-selected foreground window. */
#define COBJMACROS
#include <windows.h>
#include <oleauto.h>
#include <initguid.h>
#include <uiautomationclient.h>
#include <yyjson.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <stdlib.h>

typedef struct traversal {
    HWND window;
    DWORD pid;
    ULONGLONG until;
    RECT screen,visible;
    int width,height;
    LONG volatile *cancel;
    unsigned scanned,found;
    wchar_t search[257];
    IUIAutomationTreeWalker *walker;
    yyjson_mut_doc *doc;
    yyjson_mut_val *items;
} traversal;
static int expired(traversal *v){
    return v->found>=64||v->scanned>=320||GetTickCount64()>=v->until||
           InterlockedCompareExchange(v->cancel,0,0)||!IsWindow(v->window);
}
static const char *role(CONTROLTYPEID type){
    switch(type){
    case UIA_ButtonControlTypeId:return "button";
    case UIA_CheckBoxControlTypeId:return "checkbox";
    case UIA_ListItemControlTypeId:return "list_item";
    case UIA_MenuItemControlTypeId:return "menu_item";
    case UIA_RadioButtonControlTypeId:return "radio_button";
    case UIA_TextControlTypeId:return "text";
    case UIA_HyperlinkControlTypeId:return "link";
    case UIA_TabItemControlTypeId:return "tab";
    case UIA_TreeItemControlTypeId:return "tree_item";
    case UIA_WindowControlTypeId:return "window";
    default:return "control";
    }
}
static void add_label(traversal *v,IUIAutomationElement *element,CONTROLTYPEID type,unsigned depth){
    RECT bounds,area;
    if(FAILED(IUIAutomationElement_get_CurrentBoundingRectangle(element,&bounds))||
       !IntersectRect(&area,&v->visible,&bounds))return;
    POINT center={area.left+(area.right-area.left)/2,area.top+(area.bottom-area.top)/2};
    HWND hit=WindowFromPoint(center);
    if(!hit||GetAncestor(hit,GA_ROOT)!=v->window)return;
    BSTR label=NULL;
    if(FAILED(IUIAutomationElement_get_CurrentName(element,&label))||!label)return;
    char utf8[385];
    size_t n=SysStringLen(label);
    if(n&&n<=128&&!wmemchr(label,0,n)&&
       (!*v->search||FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,
                                   label,-1,v->search,-1,NULL,NULL,NULL,0)>=0)&&
       WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,label,-1,utf8,sizeof(utf8),NULL,NULL)){
        yyjson_mut_val *row=yyjson_mut_arr_add_obj(v->doc,v->items);
        if(row){
            yyjson_mut_obj_add_str(v->doc,row,"role",role(type));
            yyjson_mut_obj_add_strcpy(v->doc,row,"label",utf8);
            yyjson_mut_obj_add_uint(v->doc,row,"depth",depth);
            int x=MulDiv(center.x-v->screen.left,v->width-1,v->screen.right-v->screen.left-1);
            int y=MulDiv(center.y-v->screen.top,v->height-1,v->screen.bottom-v->screen.top-1);
            yyjson_mut_obj_add_int(v->doc,row,"x",x);
            yyjson_mut_obj_add_int(v->doc,row,"y",y);
            v->found++;
        }
    }
    SysFreeString(label);
}
static void walk(traversal *v,IUIAutomationElement *element,unsigned depth){
    if(depth>10||expired(v))return;
    v->scanned++;
    BOOL sensitive=TRUE,hidden=TRUE;
    int pid=0;CONTROLTYPEID type=0;
    if(FAILED(IUIAutomationElement_get_CurrentProcessId(element,&pid))||(DWORD)pid!=v->pid||
       FAILED(IUIAutomationElement_get_CurrentIsPassword(element,&sensitive))||sensitive||
       FAILED(IUIAutomationElement_get_CurrentIsOffscreen(element,&hidden))||hidden||
       FAILED(IUIAutomationElement_get_CurrentControlType(element,&type))||
       type==UIA_EditControlTypeId||type==UIA_ComboBoxControlTypeId)return;
    add_label(v,element,type,depth);
    if(depth==10||expired(v))return;
    IUIAutomationElement *child=NULL;
    if(FAILED(IUIAutomationTreeWalker_GetFirstChildElement(v->walker,element,&child)))return;
    while(child){
        IUIAutomationElement *next=NULL;
        walk(v,child,depth+1);
        if(!expired(v))IUIAutomationTreeWalker_GetNextSiblingElement(v->walker,child,&next);
        IUIAutomationElement_Release(child);child=next;
    }
}
int rd_visible_labels(HWND window,DWORD pid,RECT screen,int width,int height,const char *search,
                      LONG volatile *cancel,char *out,size_t cap){
    traversal v={.window=window,.pid=pid,.screen=screen,.width=width,.height=height,
                 .cancel=cancel,.until=GetTickCount64()+4800};
    RECT bounds;
    if(screen.right-screen.left<2||screen.bottom-screen.top<2||width<2||height<2||
       !GetWindowRect(window,&bounds)||!IntersectRect(&v.visible,&bounds,&screen)||
       (search&&!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,search,-1,v.search,257)))return -1;
    HRESULT hr=CoInitializeEx(NULL,COINIT_MULTITHREADED);
    if(FAILED(hr))return -1;
    int rc=-1;
    IUIAutomation *client=NULL;
    IUIAutomationElement *root=NULL;
    v.doc=yyjson_mut_doc_new(NULL);
    if(!v.doc)goto done;
    v.items=yyjson_mut_arr(v.doc);if(!v.items)goto done;
    yyjson_mut_doc_set_root(v.doc,v.items);
    if(FAILED(CoCreateInstance(&CLSID_CUIAutomation,NULL,CLSCTX_INPROC_SERVER,&IID_IUIAutomation,(void **)&client))||
       FAILED(IUIAutomation_ElementFromHandle(client,(UIA_HWND)window,&root))||!root||
       FAILED(IUIAutomation_get_ControlViewWalker(client,&v.walker))||!v.walker)goto done;
    walk(&v,root,0);
    size_t length=0;
    char *text=yyjson_mut_write(v.doc,0,&length);
    if(text&&length<cap){memcpy(out,text,length+1);rc=0;}
    free(text);
done:
    if(root)IUIAutomationElement_Release(root);
    if(v.walker)IUIAutomationTreeWalker_Release(v.walker);
    if(client)IUIAutomation_Release(client);
    yyjson_mut_doc_free(v.doc);
    CoUninitialize();return rc;
}
