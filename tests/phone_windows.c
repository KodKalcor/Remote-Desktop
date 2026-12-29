/* Exercise the mobile client's actual TLS and packet handling against an
 * isolated rd-test-host. Only generated frames are received. */
#define SDL_MAIN_HANDLED
#define RD_PHONE_TEST 1
#define RD_SERVERS "127.0.0.1,127.0.0.1"
static unsigned test_port;
#define RD_LINK_PORT test_port
/* Avoid a name collision with the Windows painter. */
#define rd_end mobile_end
#include "../portable/link.c"

static int frames;
int rd_receive(App *a,int type,const unsigned char *p,unsigned n) {
    if(type==RD_MSG_HELLO&&a->state==WAIT&&!n)return 0;
    if(type==RD_MSG_ACCESS&&a->state==WAIT&&n==1&&*p==27) {
        a->state=ACTIVE;a->access=*p;return 0;
    }
    if(a->state!=ACTIVE)return -1;
    if(type==RD_MSG_DISPLAYS)return rd_displays_unpack(&a->displays,p,n);
    if(type==RD_MSG_CURSOR)return 0;
    if(type!=RD_MSG_SCREEN_FRAME)return -1;
    rd_frame_wire_info f;
    if(rd_frame_wire_unpack(p,n,&f)||f.width!=800||f.flags!=RD_FRAME_FLAG_JPEG)return -1;
    uint32_t seq=htonl(f.frame_number);
    frames++;
    return rd_send(a,RD_MSG_ACK,&seq,4);
}

int phone_windows_login(HWND owner,unsigned port,const char *id,const char *password,int personal) {
    App client={0};
    test_port=port;
    frames=0;
    strcpy(client.target,id);
    if(SDL_Init(SDL_INIT_TIMER))return 0;
    int ok=0,sent=0;
    if(rd_open(&client))goto done;
    Uint32 start=SDL_GetTicks();
    while(SDL_GetTicks()-start<14000) {
        if(rd_poll(&client))break;
        if(!sent&&client.state==WAIT&&IsWindowEnabled(GetDlgItem(owner,1110))) {
            if(client.method!=RD_REQUEST||!client.can_switch||!*client.comparison||
                client.access||frames||!client.phone_protocol||IsWindowEnabled(GetDlgItem(owner,1114)))break;
            if(!password)PostMessageW(owner,WM_COMMAND,1110,0);
            else {
                if(rd_password_method(password,0)!=(personal?RD_PERSONAL:RD_TEMPORARY))break;
                strcpy(client.pass,password);
                client.personal=personal;
                client.switch_pending=1;
                if(rd_send(&client,RD_MSG_SWITCH_LOGIN,NULL,0))break;
            }
            sent=1;
        }
        if(frames) {
            ok=sent&&client.phone_protocol&&client.access==27&&client.displays.count==2&&
                client.method==(!password?RD_REQUEST:personal?RD_PERSONAL:RD_TEMPORARY)&&
                client.redial==!!password&&!*client.pass;
            break;
        }
        SDL_Delay(5);
    }
    if(!ok)fprintf(stderr,"Phone test state %d, method %d, sent %d, redial %d, rights %d, frames %d\n",
        client.state,client.method,sent,client.redial,client.access,frames);
    if(client.state==ACTIVE)rd_send(&client,RD_MSG_DISCONNECT,NULL,0);
done:
    rd_end(&client);SDL_Quit();
    SecureZeroMemory(&client,sizeof(client));
    return ok;
}
