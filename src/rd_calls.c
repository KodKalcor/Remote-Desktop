#include "rd_agent.h"
#include <yyjson.h>
#include <string.h>

#define OBJ "{\"type\":\"object\",\"additionalProperties\":false,\"properties\":{"
#define ZERO OBJ "}}"
#define POS "\"x\":{\"type\":\"integer\",\"minimum\":0},\"y\":{\"type\":\"integer\",\"minimum\":0}"
#define XY OBJ POS "},\"required\":[\"x\",\"y\"]}"
#define KEY_SET "\"Enter\",\"Tab\",\"Escape\",\"Backspace\",\"Space\",\"Left\",\"Right\",\"Up\",\"Down\",\"Home\",\"End\",\"PageUp\",\"PageDown\",\"Delete\""
#define COMBOS "\"Ctrl+A\",\"Ctrl+C\",\"Ctrl+V\",\"Ctrl+Z\",\"Ctrl+S\",\"Ctrl+F\",\"Ctrl+Y\",\"Ctrl+X\""
#define CHOICE(field,options) OBJ "\"" field "\":{\"type\":\"string\",\"enum\":[" options "]}},\"required\":[\"" field "\"]}"

static const struct { const char *name,*schema; } tools[RD_TOOL_COUNT]={
    {"session_status", ZERO},
    {"screenshot", ZERO},
    {"move_mouse", XY},
    {"click", XY},
    {"double_click", XY},
    {"right_click", XY},
    {"scroll", OBJ POS ",\"steps\":{\"type\":\"integer\",\"minimum\":-10,\"maximum\":10}},\"required\":[\"x\",\"y\",\"steps\"]}"},
    {"drag", OBJ POS ",\"to_x\":{\"type\":\"integer\",\"minimum\":0},\"to_y\":{\"type\":\"integer\",\"minimum\":0}},\"required\":[\"x\",\"y\",\"to_x\",\"to_y\"]}"},
    {"type_text", OBJ "\"text\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":1024}},\"required\":[\"text\"]}"},
    {"press_key", CHOICE("key",KEY_SET)},
    {"shortcut", CHOICE("keys",COMBOS)},
    {"open_app", CHOICE("app","\"notepad\",\"calculator\"")},
    {"list_monitors",ZERO},
    {"select_monitor", OBJ "\"monitor\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":16}},\"required\":[\"monitor\"]}"},
    {"get_active_window",ZERO},
    {"get_ui_tree",ZERO},
    {"find_text", OBJ "\"text\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":256}},\"required\":[\"text\"]}"},
    {"read_text",ZERO},
    {"wait_for_window", OBJ "\"title\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":256},\"timeout_ms\":{\"type\":\"integer\",\"minimum\":100,\"maximum\":10000}},\"required\":[\"title\"]}"},
    {"stop_agent",ZERO}
};

const char *rd_tool_name(int i) { return tools[i].name; }
const char *rd_tool_schema(int i) { return tools[i].schema; }

static int field(yyjson_val *args,const char *name,int low,int high,int *out) {
    yyjson_val *v=yyjson_obj_get(args,name);
    if (!yyjson_is_int(v) || (yyjson_is_uint(v) && yyjson_get_uint(v)>INT_MAX)) return -1;
    int64_t n=yyjson_get_sint(v);
    if (n<low || n>high) return -1;
    *out=(int)n;
    return 0;
}

static int match(yyjson_val *obj,rd_call *c,int w,int h) {
    yyjson_val *name=yyjson_obj_get(obj,"name"), *args=yyjson_obj_get(obj,"arguments");
    if (!yyjson_is_obj(obj) || !yyjson_is_str(name) || !yyjson_is_obj(args) ||
        yyjson_obj_size(obj)!=2) return -1;
    int i=0;
    while (i<RD_TOOL_COUNT && !yyjson_equals_str(name,tools[i].name)) ++i;
    if (i==RD_TOOL_COUNT) return -1;
    c->tool=(enum rd_tool)i;
    size_t count=yyjson_obj_size(args);
    if(i==RD_STATUS||i==RD_SCREENSHOT||i==RD_MONITORS||i==RD_ACTIVE_WINDOW||i==RD_UI_TREE||
       i==RD_READ_TEXT||i==RD_STOP_AGENT)return count?-1:0;
    if(i==RD_SELECT_MONITOR)return count==1&&!field(args,"monitor",1,RD_DISPLAY_LIMIT,&c->x)?0:-1;
    if(i==RD_FIND_TEXT||i==RD_WAIT_WINDOW){
        const char *key=i==RD_FIND_TEXT?"text":"title";
        yyjson_val *arg=yyjson_obj_get(args,key);
        const char *s=yyjson_get_str(arg);
        if(!s||!*s||strlen(s)>256||strlen(s)!=yyjson_get_len(arg))return -1;
        for(const unsigned char *p=(const unsigned char *)s;*p;p++)if(*p<32||*p==127)return -1;
        c->steps=5000;
        if(count==2&&i==RD_WAIT_WINDOW){
            if(field(args,"timeout_ms",100,10000,&c->steps))return -1;
        }else if(count!=1)return -1;
        strcpy(c->argument,s);return 0;
    }
    if (i>=RD_MOVE && i<=RD_DRAG) {
        if (field(args,"x",0,w-1,&c->x) || field(args,"y",0,h-1,&c->y)) return -1;
        if (i==RD_SCROLL)
            return count==3 && !field(args,"steps",-10,10,&c->steps) && c->steps ? 0 : -1;
        if (i==RD_DRAG)
            return count==4 && !field(args,"to_x",0,w-1,&c->to_x) &&
                   !field(args,"to_y",0,h-1,&c->to_y) ? 0 : -1;
        return count==2 ? 0 : -1;
    }
    const char *key=i==RD_TYPE?"text":i==RD_PRESS?"key":i==RD_SHORTCUT?"keys":"app";
    yyjson_val *value=yyjson_obj_get(args,key);
    const char *v=yyjson_get_str(value);
    if (count!=1 || !v || !*v || yyjson_get_len(value)>=sizeof(c->argument) ||
        strlen(v)!=yyjson_get_len(value)) return -1;
    if (i!=RD_TYPE) {
        yyjson_doc *schema=yyjson_read(tools[i].schema,strlen(tools[i].schema),0);
        yyjson_val *props=yyjson_obj_get(yyjson_doc_get_root(schema),"properties");
        yyjson_val *allowed=yyjson_obj_get(yyjson_obj_get(props,key),"enum");
        size_t j,max;
        yyjson_val *entry;
        int valid=0;
        yyjson_arr_foreach(allowed,j,max,entry) if (yyjson_equals_str(entry,v)) valid=1;
        yyjson_doc_free(schema);
        if (!valid) return -1;
    } else {
        for (const unsigned char *p=(const unsigned char *)v;*p;++p)
            if (*p<32 || *p==127) return -1;
    }
    memcpy(c->argument,v,strlen(v)+1);
    return 0;
}

int rd_parse_call(const void *json,size_t length,int w,int h,rd_call *out) {
    if (!json || !length || length>RD_CALL_LIMIT || !out || w<0 || h<0) return -1;
    yyjson_doc *doc=yyjson_read(json,length,0);
    if (!doc) return -1;
    memset(out,0,sizeof(*out));
    int rc=match(yyjson_doc_get_root(doc),out,w,h);
    yyjson_doc_free(doc);
    return rc;
}
