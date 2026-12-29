#include "rd_session.h"
#include "rd_access.h"
#include "rd_pair.h"
#include "rd_identity.h"
#include "rd_otp.h"
#include <time.h>
#include "rd_agent.h"
#include "rd_audio.h"
#include "rd_record.h"
#include "rd_wake.h"
#include "rd_record.h"
#include <vfw.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Failed at %d: %s\n",__LINE__,#x); return 1; } } while (0)

static rd_input_event trace[32];
static int used;
static int record(rd_input_event *event) {
    if (used>=32) return -1;
    trace[used++]=*event;
    return 0;
}

int main(void) {
    rd_displays screens={.count=2,.active=2,.width={1280,1920},.height={800,1080}},roundtrip;
    uint8_t list[RD_DISPLAYS_WIRE_SIZE];
    CHECK(rd_displays_pack(list,&screens)==10);
    CHECK(!rd_displays_unpack(&roundtrip,list,10) && roundtrip.active==2 && roundtrip.width[1]==1920);
    CHECK(rd_displays_unpack(&roundtrip,list,9)<0);
    list[1]=0;
    CHECK(rd_displays_unpack(&roundtrip,list,10)<0);
    list[1]=3;
    CHECK(rd_displays_unpack(&roundtrip,list,10)<0);
    const unsigned char seed[]="12345678901234567890";
    char otp[7];
    CHECK(!rd_otp_value(seed,59/30,otp) && !strcmp(otp,"287082"));
    CHECK(!rd_otp_value(seed,1111111109/30,otp) && !strcmp(otp,"081804"));
    wchar_t scratch[MAX_PATH],dir[MAX_PATH],old_profile[MAX_PATH],key_path[MAX_PATH];
    CHECK(GetEnvironmentVariableW(L"LOCALAPPDATA",old_profile,MAX_PATH)<MAX_PATH);
    CHECK(GetTempPathW(MAX_PATH,scratch) && GetTempFileNameW(scratch,L"otp",0,dir));
    CHECK(DeleteFileW(dir)&&CreateDirectoryW(dir,NULL)&&SetEnvironmentVariableW(L"LOCALAPPDATA",dir));
    rd_policy policy,loaded_policy;
    uint8_t signal[102];
    CHECK(!rd_wake_packet("02:1A:2b:3C:4D:5E",signal));
    for(int k=0;k<6;k++)CHECK(signal[k]==255);
    for(int k=1;k<=16;k++)CHECK(!memcmp(signal+k*6,"\x02\x1a\x2b\x3c\x4d\x5e",6));
    CHECK(!rd_wake_packet("021A2B3C4D5E",signal)&&!rd_wake_packet("02-1A-2B-3C-4D-5E",signal));
    CHECK(rd_wake_packet("00:00:00:00:00:00",signal)&&rd_wake_packet("ff:ff:ff:ff:ff:ff",signal));
    CHECK(rd_wake_packet("02-1A:2B-3C-4D-5E",signal)&&rd_wake_packet("12 34",signal));
    wchar_t saved_dir[MAX_PATH];
    CHECK(rd_record_get_folder(saved_dir)==1&&!rd_record_save_folder(dir));
    CHECK(!rd_record_folder(saved_dir)&&!wcscmp(saved_dir,dir));
    CHECK(!rd_record_save_folder(NULL)&&rd_record_get_folder(saved_dir)==1);
    CHECK(rd_policy_read(&policy)==0&&policy.requests&&policy.automatic==RD_POLICY_FULL&&!policy.has_key);
    CHECK(!rd_personal_valid("1234567")&&!rd_personal_valid("  1234 567  "));
    CHECK(rd_personal_valid("12345678")&&rd_personal_valid("абвг дежз"));
    CHECK(!rd_personal_valid("абвгдеж")&&!rd_personal_valid("abcdefgh\t"));
    CHECK(rd_password_method("АБВГдежз",0)==RD_PERSONAL);
    CHECK(rd_password_method("abcd-efgh-2345-6789",0)==RD_TEMPORARY);
    CHECK(rd_password_method("abcd-efgh-2345-6789",1)==RD_PERSONAL);
    CHECK(rd_password_method("",0)<0&&rd_password_method("1234567",1)<0);
    for(unsigned mode=RD_POLICY_CONFIRM;mode<=RD_POLICY_FULL;++mode){
        policy.automatic=mode;
        CHECK(!rd_policy_write(&policy)&&rd_policy_read(&loaded_policy)==1&&loaded_policy.automatic==mode);
    }
    CHECK(!rd_personal_key("123456789","Тестовая фраза 123",policy.key));
    policy.automatic=2;policy.has_key=1;policy.requests=2;policy.idle_minutes=5;policy.lock_on_end=1;
    CHECK(!rd_policy_write(&policy)&&rd_policy_read(&loaded_policy)==1&&!memcmp(&loaded_policy,&policy,sizeof(loaded_policy)));
    CHECK(!rd_profile_path(key_path,L"access.dat"));
    FILE *protected_file=_wfopen(key_path,L"rb+");
    BYTE sealed[2048];
    CHECK(protected_file);
    size_t protected_size=fread(sealed,1,sizeof(sealed),protected_file);
    CHECK(protected_size>sizeof(loaded_policy)&&protected_size<sizeof(sealed));
    for(size_t n=0;n+16<=protected_size;n++)CHECK(memcmp(sealed+n,policy.key,16));
    CHECK(!fseek(protected_file,-1,SEEK_END)&&fputc(sealed[protected_size-1]^1,protected_file)!=EOF);
    fclose(protected_file);
    CHECK(rd_policy_read(&loaded_policy)<0&&DeleteFileW(key_path));
    CHECK(!rd_otp_enabled());
    uint64_t step=(uint64_t)time(NULL)/30;
    CHECK(!rd_otp_value(seed,step,otp) && !rd_otp_enroll(seed,otp));
    CHECK(rd_otp_enabled()==1 && rd_otp_verify(otp) && rd_otp_verify("123x56"));
    CHECK(!rd_otp_value(seed,step+1,otp) && !rd_otp_verify(otp) && rd_otp_verify(otp));
    CHECK(!rd_profile_path(key_path,L"otp.key") && DeleteFileW(key_path));
    HANDLE bad_key=CreateFileW(key_path,GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
    CHECK(bad_key!=INVALID_HANDLE_VALUE && CloseHandle(bad_key) && rd_otp_enabled()<0 && DeleteFileW(key_path));
    CHECK(!rd_profile_path(key_path,L"") && RemoveDirectoryW(key_path) && RemoveDirectoryW(dir));
    CHECK(SetEnvironmentVariableW(L"LOCALAPPDATA",old_profile));
    unsigned char key[16], parsed[16];
    char id[10],pass[20],room_id[9];
    wchar_t shown[16];
    CHECK(!rd_id_parse("123 456 789",id)&&!strcmp(id,"123456789"));
    rd_id_label(shown,id);
    CHECK(!wcscmp(shown,L"123 456 789"));
    rd_id_room(id,room_id);
    CHECK(!strcmp(room_id,"075BCD15"));
    CHECK(rd_id_parse("001234567",id)&&rd_id_parse("1234567890",id)&&rd_id_parse("127.0.0.1",id));
    CHECK(!rd_password_new(pass)&&strlen(pass)==19&&rd_password_valid(pass));
    CHECK(!rd_password_valid("1234")&&!rd_password_valid("AAAABBBBCCCCDDDDZ"));
    CHECK(!rd_password_key("123456789","ABCD-EFGH-2345-6789",key));
    CHECK(!rd_password_key("123 456 789","abcdefgh23456789",parsed)&&!memcmp(key,parsed,16));
    CHECK(!rd_password_key("123456788","abcdefgh23456789",parsed)&&memcmp(key,parsed,16));
    rd_network net;
    CHECK(!rd_network_parse("",&net)&&!*net.relay);
    CHECK(!rd_network_parse("example.test",&net)&&net.port==21118);
    CHECK(!rd_network_parse("example.test:31001",&net)&&net.port==31001);
    CHECK(rd_network_parse("server:70000",&net)&&rd_network_parse("https://server",&net));
    CHECK(rd_network_parse("id.test,",&net) && rd_network_parse("one,two,three",&net));
    CHECK(rd_network_parse("id.test,id.test:21118",&net));
    CHECK(!rd_network_parse("one.test:30001, two.test",&net));
    rd_transport_config host={0},viewer={0};
    CHECK(!rd_network_route(&net,"100000000",1,0,&host) && !rd_network_route(&net,"100000000",0,0,&viewer));
    CHECK(!strcmp(host.bind_address,"one.test") && host.port==30001 && viewer.port==30001);
    CHECK(!strcmp(host.alternate_relay,viewer.alternate_relay) && viewer.alternate_port==21118);
    CHECK(!rd_network_route(&net,"100000001",1,0,&host) && host.port==30001);
    CHECK(!rd_network_parse("127.0.0.1,two.test",&net) && rd_network_route(&net,"100000000",1,1,&host));
    wchar_t routes[544];
    rd_network_format(&net,routes);
    CHECK(!wcscmp(routes,L"127.0.0.1, two.test"));
    int config=rd_network_default(&net);
    CHECK(config==RD_NETWORK_MISSING || (config==0 && net.relay[0] && net.port));
    puts("Device ID, password and relay settings verified");
    char code[RD_CODE_SIZE];
    CHECK(!rd_pair_new(key,code));
    CHECK(!rd_pair_parse(code,parsed) && !memcmp(key,parsed,16));
    CHECK(rd_pair_parse("password123",parsed));
    CHECK(rd_pair_parse("0123456789abcdef0123456789abcdef0",parsed));
    uint16_t port;
    CHECK(!rd_pair_port("21117",&port) && port==21117);
    CHECK(rd_pair_port("65536",&port) && rd_pair_port("-1",&port) && rd_pair_port("0",&port));

    RECT r=rd_fit(1000,1000,1920,1080);
    int x,y;
    CHECK(r.left==0 && r.right==1000 && r.bottom-r.top==563);
    CHECK(rd_map_pointer(r,(POINT){500,0},&x,&y,0));
    CHECK(!rd_map_pointer(r,(POINT){0,r.top},&x,&y,0) && !x && !y);
    CHECK(!rd_map_pointer(r,(POINT){999,r.bottom-1},&x,&y,0) && x==65535 && y==65535);
    CHECK(!rd_map_pointer(r,(POINT){1000,1000},&x,&y,1) && x==65535 && y==65535);
    rd_input_event e={.type=RD_INPUT_MOUSE_WHEEL}, copy;
    e.data.mouse.x=30000;
    e.data.mouse.wheel_delta=-120;
    unsigned char buf[RD_INPUT_SIZE];
    rd_input_pack(buf,&e);
    CHECK(!rd_input_unpack(buf,sizeof(buf),&copy) && copy.data.mouse.x==30000 && copy.data.mouse.wheel_delta==-120);
    CHECK(rd_input_unpack(buf,sizeof(buf)-1,&copy));
    buf[4]=1;
    CHECK(rd_input_unpack(buf,sizeof(buf),&copy));
    e=(rd_input_event){.type=RD_INPUT_KEY_DOWN};
    e.data.key.key=RD_KEY_ENTER;
    rd_input_pack(buf,&e);
    CHECK(!rd_input_unpack(buf,sizeof(buf),&copy) && copy.data.key.key==RD_KEY_ENTER);
    buf[19]=1;
    CHECK(rd_input_unpack(buf,sizeof(buf),&copy));

    rd_image enc={0},dec={0};
    unsigned char pixels[63*47*4];
    memset(pixels,111,sizeof(pixels));
    size_t n;
    rd_frame_info info;
    CHECK(!rd_frame_encode(&enc,pixels,63,47,80,74,5000000000ULL,&n));
    CHECK(n<sizeof(pixels) && !rd_frame_decode(&dec,enc.pixels,n,&info));
    wchar_t tmp[MAX_PATH],avi[MAX_PATH];
    DWORD len=GetTempPathW(MAX_PATH,tmp);
    CHECK(len && len<MAX_PATH-50);
    swprintf(avi,MAX_PATH,L"%lsrd-%lu-%llu.avi",tmp,GetCurrentProcessId(),GetTickCount64());
    rd_record *rec=rd_record_create(avi,63,47,1000);
    CHECK(rec);
    const uint8_t *jpeg=enc.pixels+RD_FRAME_WIRE_HEADER_SIZE;
    size_t bytes=n-RD_FRAME_WIRE_HEADER_SIZE;
    CHECK(!rd_record_write(rec,jpeg,bytes,63,47,1000));
    CHECK(!rd_record_tick(rec,1199) && !rd_record_tick(rec,1201));
    CHECK(rd_record_write(rec,jpeg,bytes,64,47,1202)<0);
    CHECK(!rd_record_finish(&rec) && !rec);
    CHECK(!rd_record_create(avi,63,47,1000));
    AVIFileInit();
    PAVIFILE file=NULL;
    PAVISTREAM stream=NULL;
    CHECK(!AVIFileOpenW(&file,avi,OF_READ,NULL));
    CHECK(!AVIFileGetStream(file,&stream,streamtypeVIDEO,0));
    CHECK(AVIStreamLength(stream)==3);
    uint8_t sample[16384];
    LONG read=0;
    CHECK(!AVIStreamRead(stream,2,1,sample,sizeof(sample),&read,NULL));
    CHECK((size_t)read==bytes && !memcmp(jpeg,sample,bytes));
    AVIStreamRelease(stream);
    AVIFileRelease(file);
    AVIFileExit();
    CHECK(DeleteFileW(avi));
    puts("Recorded AVI frames verified");
    CHECK(info.width==63 && info.height==47 && info.frame_number==74 && info.timestamp_us==5000000000ULL);
    CHECK(dec.pixels[0]>=109 && dec.pixels[0]<=113);
    CHECK(rd_frame_decode(&dec,enc.pixels,n-1,&info));
    rd_frame_wire_pack(enc.pixels,62,47,248,0,RD_FRAME_FLAG_JPEG,1,1,n-RD_FRAME_WIRE_HEADER_SIZE);
    CHECK(rd_frame_decode(&dec,enc.pixels,n,&info));
    rd_image_free(&enc);
    rd_image_free(&dec);
    rd_call c;
#define CALL(s) rd_parse_call(s,strlen(s),1280,720,&c)
    CHECK(!CALL("{\"name\":\"type_text\",\"arguments\":{\"text\":\"\\u0410\\u0411\"}}"));
    CHECK(strlen(c.argument)==4);
    CHECK(!CALL("{\"name\":\"shortcut\",\"arguments\":{\"keys\":\"Ctrl+S\"}}"));
    CHECK(!CALL("{\"name\":\"click\",\"arguments\":{\"x\":1279,\"y\":719}}"));
    rd_input_injector *input=rd_input_create(NULL);
    CHECK(input && !rd_call_execute(&c,input,1280,720,record));
    CHECK(used==3 && trace[0].data.mouse.x==65535 && trace[0].data.mouse.y==65535);
    CHECK(trace[1].type==RD_INPUT_MOUSE_DOWN && trace[2].type==RD_INPUT_MOUSE_UP);
    CHECK(!CALL("{\"name\":\"drag\",\"arguments\":{\"x\":10,\"y\":20,\"to_x\":0,\"to_y\":0}}"));
    used=0;
    CHECK(!rd_call_execute(&c,input,1280,720,record));
    CHECK(used==19 && trace[18].type==RD_INPUT_MOUSE_UP && trace[18].data.mouse.x==0);
    rd_input_destroy(input);
    rd_sound *audio=NULL;
    uint8_t invalid[8]={0};
    CHECK(rd_sound_play(&audio,invalid,sizeof(invalid),100)<0);
    CHECK(rd_sound_play(&audio,invalid,7,50)<0 && !audio);
    CHECK(rd_sound_play(&audio,invalid,sizeof(invalid),101)<0 && !audio);
    CHECK(CALL("{\"name\":\"type_text\",\"arguments\":{\"text\":\"a\\u0000b\"}}"));
    CHECK(CALL("{\"name\":\"click\",\"arguments\":{\"x\":1280,\"y\":0}}"));
    CHECK(CALL("{\"name\":\"click\",\"arguments\":{\"x\":3,\"x\":4,\"y\":0}}"));
    CHECK(CALL("{\"name\":\"scroll\",\"arguments\":{\"x\":12,\"y\":0,\"steps\":200}}"));
    CHECK(CALL("{\"name\":\"press_key\",\"arguments\":{\"key\":\"Unknown\"}}"));
    CHECK(CALL("{\"name\":\"open_app\",\"arguments\":{\"app\":\"other.exe\"}}"));
    CHECK(CALL("{\"name\":\"read_file\",\"arguments\":{}}"));
    CHECK(CALL("{\"name\":\"type_text\",\"arguments\":{\"text\":\"a\\nb\"}}"));
    CHECK(!CALL("{\"name\":\"list_monitors\",\"arguments\":{}}")&&c.tool==RD_MONITORS);
    CHECK(!CALL("{\"name\":\"select_monitor\",\"arguments\":{\"monitor\":2}}")&&c.x==2);
    CHECK(CALL("{\"name\":\"select_monitor\",\"arguments\":{\"monitor\":0}}"));
    CHECK(CALL("{\"name\":\"select_monitor\",\"arguments\":{\"monitor\":17}}"));
    CHECK(!CALL("{\"name\":\"get_active_window\",\"arguments\":{}}")&&c.tool==RD_ACTIVE_WINDOW);
    CHECK(!CALL("{\"name\":\"get_ui_tree\",\"arguments\":{}}")&&c.tool==RD_UI_TREE);
    CHECK(!CALL("{\"name\":\"find_text\",\"arguments\":{\"text\":\"Сохранить\"}}")&&c.tool==RD_FIND_TEXT);
    CHECK(CALL("{\"name\":\"find_text\",\"arguments\":{\"text\":\"\"}}"));
    CHECK(CALL("{\"name\":\"find_text\",\"arguments\":{\"text\":\"z\\u0000x\"}}"));
    CHECK(!CALL("{\"name\":\"read_text\",\"arguments\":{}}")&&c.tool==RD_READ_TEXT);
    CHECK(CALL("{\"name\":\"read_text\",\"arguments\":{\"path\":\"file\"}}"));
    CHECK(!CALL("{\"name\":\"wait_for_window\",\"arguments\":{\"title\":\"Hello\"}}")&&c.steps==5000);
    CHECK(!CALL("{\"name\":\"wait_for_window\",\"arguments\":{\"title\":\"Hello\",\"timeout_ms\":400}}")&&c.steps==400);
    CHECK(CALL("{\"name\":\"wait_for_window\",\"arguments\":{\"title\":\"Hello\",\"timeout_ms\":10001}}"));
    CHECK(!CALL("{\"name\":\"stop_agent\",\"arguments\":{}}")&&c.tool==RD_STOP_AGENT);
    puts("Pairing, coordinates, input, agent arguments and frame tests passed");
    return 0;
}
