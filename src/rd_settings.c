/* Desktop settings are a child of the active RemoteDesktopUI window. The
 * navigation, viewport and footer have separate lifetimes from a session.
 * Every option is a real Win32 control with a stable ID for keyboard/AT. */
#define UNICODE
#include "rd_window.h"
#include "rd_access.h"
#include "rd_agent.h"
#include "rd_record.h"
#include "rd_background.h"
#include "rd_updates.h"
#include "rd_book.h"
#include "rd_devices.h"
#include "rd_audit.h"
#include "rd_local.h"
#include "rd_wake.h"
#include "rd_direct.h"
#include <shlobj.h>
#include <shellapi.h>
#include <windowsx.h>
#include <uxtheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

enum { FIELD_GROUP, FIELD_NOTE, FIELD_OPTION, FIELD_CHOICE, FIELD_ACTION, FIELD_FIRST, FIELD_SECOND, FIELD_PRESET, FIELD_RANGE, FIELD_VALUE, FIELD_EDIT_MAC, FIELD_PRODUCT };
typedef struct {
    int kind,id;
    const wchar_t *label;
    int arg;
} field;
typedef struct {
    int id,icon;
    const wchar_t *title;
    const field *items;
} section;

#define CARD(title) {FIELD_GROUP,0,L##title,0}
#define TIP(words) {FIELD_NOTE,0,L##words,0}
#define ROW(value,words) {FIELD_OPTION,value,L##words,0}
#define RADIO(value,words,group) {FIELD_CHOICE,value,L##words,group}
#define BUTTON(value,words,icon) {FIELD_ACTION,value,L##words,icon}
#define PAIR(a,t1,g1,b,t2,g2) {FIELD_FIRST,a,L##t1,g1},{FIELD_SECOND,b,L##t2,g2}
#define CAPTION(value,words) {FIELD_VALUE,value,L##words,0}
#define END_PAGE {0,0,NULL,0}

static const field interface_page[]={
    CARD("Главное окно"),
    ROW(1003,"Показывать адресную книгу"),
    ROW(2036,"Открывать список вместо карточек"),
    ROW(1005,"Тёмная тема"),
    CARD("Панель сеанса"),
    ROW(1002,"Показывать задержку, частоту кадров и скорость передачи"),
    TIP("Во время сеанса на панели доступны переключение монитора, чат и файлы."),
    CARD("Адресная книга"),
    TIP("Задавайте имена компьютерам и синхронизируйте избранное и историю через личное хранилище WebDAV."),
    PAIR(2090,"Профиль и история",0xe77b,2039,"Как подключиться",0xe897),
    END_PAGE
};
static const field security_page[]={
    CARD("Запросы по ID"),
    RADIO(2160,"Принимать запросы, в том числе в трее",1),
    RADIO(2161,"Только когда открыто окно приложения",0),
    RADIO(2162,"Отключить запросы без пароля",0),
    CAPTION(2163,""),
    CARD("Пароль и права доступа"),
    CAPTION(2164,""),
    PAIR(2025,"Пароль и доступ",0xe8d7,2060,"Двухфакторная защита",0xe72e),
    TIP("Здесь можно изменить постоянный пароль, права после входа, время ожидания и блокировку ПК в конце сеанса."),
    CARD("Доверенные устройства"),
    TIP("Задайте права для каждого устройства или разрешите вход только знакомым компьютерам."),
    PAIR(2091,"Список устройств",0xe772,2092,"Сеть и события",0xe9d9),
    CARD("Фоновая работа"),
    TIP("Для приёма подключений после закрытия окна можно настроить работу в трее или службу Windows."),
    BUTTON(2026,"Фоновая служба",0xe713),
    END_PAGE
};
static const field privacy_page[]={
    CARD("Предпросмотр рабочего места"),
    ROW(2140,"Показывать сохранённые миниатюры на карточках"),
    TIP("Миниатюра сохраняется только по вашей команде в сеансе. Удалить её можно через меню карточки компьютера."),
    CARD("Трансляция экрана"),
    ROW(2038,"Показывать мой курсор при трансляции"),
    TIP("В окне входящего сеанса можно ограничить показ одним окном."),
    CARD("Личные данные"),
    TIP("Управляйте историей подключений и журналом действий. Пароли и снимки экрана в журнал не записываются."),
    PAIR(2148,"Профиль и история",0xe77b,2149,"Журнал событий",0xe9d9),
    END_PAGE
};
static const field display_page[]={
    CARD("Качество изображения"),
    {FIELD_PRESET,2021,L"Скорость",0},{FIELD_PRESET,2022,L"Баланс",1},{FIELD_PRESET,2023,L"Качество",2},
    {FIELD_RANGE,2001,L"Качество",2011},{FIELD_RANGE,2002,L"Частота кадров",2012},
    TIP("Это верхние пределы. При задержках приложение временно снижает качество и частоту кадров."),
    CARD("Размер и положение"),
    ROW(2141,"Открывать изображение в оригинальном размере"),
    ROW(2142,"Запускать новые сеансы в полноэкранном режиме"),
    CARD("Параметры каждого компьютера"),
    ROW(2037,"Запоминать качество и частоту кадров для каждого ID"),
    END_PAGE
};
static const field audio_page[]={
    CARD("Воспроизведение"),
    ROW(1004,"Воспроизводить звук с удалённого компьютера"),
    {FIELD_RANGE,2143,L"Громкость сеанса",2144},
    TIP("Изменяется только громкость сеанса. Для воспроизведения используется выбранное в Windows устройство вывода."),
    BUTTON(2145,"Параметры звука Windows",0xe767),
    CARD("Передача звука"),
    TIP("Владелец управляет передачей системного звука в окне входящего сеанса. Микрофон не используется."),
    END_PAGE
};
static const field network_page[]={
    CARD("Сервер ID"),
    TIP("По умолчанию программа выбирает доступный сервер. В параметрах сети можно выбрать собственный сервер."),
    BUTTON(2061,"Параметры сети",0xe774),
    CARD("Прямое соединение"),
    ROW(2080,"Разрешить прямую передачу видео (P2P)"),
    TIP("Если оба участника включат P2P, их устройства узнают сетевые адреса друг друга. При потере связи видео вернётся на сервер."),
    CARD("Восстановление связи"),
    ROW(2081,"Повторить запрос после обрыва связи"),
    TIP("До трёх попыток. Для входа снова потребуется разрешение или пароль."),
    END_PAGE
};
static const field files_page[]={
    CARD("Приём файлов"),
    ROW(2146,"Начинать выбор места сохранения в папке «Загрузки»"),
    TIP("Для каждого файла вы выбираете имя и путь. Чтобы продолжить загрузку, выберите то же имя в прежней папке."),
    BUTTON(2034,"Открыть загрузки",0xe896),
    CARD("Буфер обмена"),
    ROW(2147,"Разрешить обмен текстом через буфер обмена"),
    TIP("Текст передаётся по кнопке. Для замены содержимого вашего буфера приложение запрашивает подтверждение."),
    END_PAGE
};
static const field recording_page[]={
    CARD("Автоматическая запись"),
    ROW(2031,"Записывать входящие сеансы"),
    ROW(2032,"Записывать исходящие сеансы"),
    TIP("Запись сохраняется в формате AVI без звука. Новые параметры применяются со следующего сеанса."),
    CARD("Папка для записей"),
    CAPTION(2150,""),
    PAIR(2151,"Выбрать папку",0xe8b7,2152,"По умолчанию",0xe72c),
    BUTTON(2033,"Открыть записи",0xe838),
    END_PAGE
};
static const field printing_page[]={
    CARD("Исходящие задания печати"),
    CAPTION(2153,""),
    TIP("Сохраните документ в PDF и отправьте его из окна входящего сеанса. Подойдёт и встроенный принтер Microsoft Print to PDF."),
    BUTTON(2154,"Принтеры и сканеры",0xe749),
    CARD("Входящие задания печати"),
    ROW(2155,"Принимать запросы на печать PDF"),
    TIP("Выберите, куда сохранить PDF. Программа спросит, открыть ли документ для печати. Если снять галочку, задания будут отклонены."),
    END_PAGE
};
static const field wake_page[]={
    CARD("Пробуждение компьютера"),
    TIP("Отправьте сигнал включения компьютеру в своей локальной сети. Введите MAC-адрес сетевой карты этого компьютера."),
    {FIELD_EDIT_MAC,2156,L"00:11:22:33:44:55",0},
    BUTTON(2157,"Отправить сигнал",0xe945),
    CAPTION(2158,""),
    CARD("Перед включением"),
    TIP("Включите Wake-on-LAN в настройках сетевой карты и UEFI целевого ПК. После его запуска подключитесь по обычному ID."),
    TIP("Сигнал отправляется только по нажатию кнопки. Адрес не сохраняется и не передаётся серверам ID."),
    END_PAGE
};
static const field agent_page[]={
    CARD("Доступ к сеансу"),
    TIP("Владелец включает доступ в окне сеанса. Каждое действие требует его отдельного подтверждения. При смене монитора доступ нужно разрешить заново."),
    BUTTON(2024,"Настроить ИИ-агентов",0xe943),
    CARD("Подключение агента"),
    TIP("В настройках агента можно выбрать инструменты и скопировать конфигурацию для клиента MCP. Также доступен обмен командами через JSON."),
    BUTTON(2159,"Руководство по подключению",0xe8a5),
    END_PAGE
};
static const field update_page[]={
    CARD("Проверка обновлений"),
    RADIO(2071,"Устанавливать автоматически",1),
    RADIO(2070,"Спрашивать перед скачиванием и установкой",0),
    RADIO(2072,"Никогда не проверять автоматически",0),
    CAPTION(1502,""),
    CARD("Текущая версия"),
    CAPTION(2073,""),
    BUTTON(2074,"Проверить сейчас",0xe72c),
    END_PAGE
};
static const field licenses_page[]={
    CARD("Лицензии компонентов"),
    TIP("В сборке используются сторонние библиотеки. Условия их использования и сведения об авторах находятся в файле THIRD-PARTY-NOTICES.txt."),
    BUTTON(2165,"Открыть лицензии",0xe8a5),
    CARD("Исходный код"),
    TIP("История изменений, исходный код приложения и инструкции по сборке доступны в репозитории проекта."),
    BUTTON(2166,"Репозиторий проекта",0xe8a7),
    END_PAGE
};
static const field about_page[]={
    {FIELD_PRODUCT,0,L"Remote Desktop",0},
    CARD("Информация о программе"),
    TIP("Версия " RD_VERSION_W "   ·   Windows x64"),
    TIP("Издатель   ·   VARNETH INTERACTIVE"),
    PAIR(2167,"varneth.ru",0xe774,2168,"Все версии",0xe895),
    CARD("Поддержка"),
    TIP("В руководстве описаны подключение по ID, вход по паролю и настройка двухфакторной защиты."),
    PAIR(2169,"Руководство",0xe8a5,2170,"Сообщить об ошибке",0xe8bd),
    END_PAGE
};
static const section sections[]={
    {2050,0xe713,L"Интерфейс",interface_page},
    {2051,0xe72e,L"Безопасность",security_page},
    {2100,0xe890,L"Приватность",privacy_page},
    {2052,0xe7f4,L"Отображение",display_page},
    {2053,0xe767,L"Аудио",audio_page},
    {2057,0xe774,L"Соединение",network_page},
    {2054,0xe8b7,L"Передача файлов",files_page},
    {2055,0xe7c8,L"Запись",recording_page},
    {2101,0xe749,L"Принтер",printing_page},
    {2102,0xe839,L"Wake-on-LAN",wake_page},
    {2056,0xe943,L"ИИ-агенты",agent_page},
    {2058,0xe895,L"Обновления",update_page},
    {2103,0xe8a5,L"Лицензии",licenses_page},
    {2104,0xe946,L"О программе",about_page}
};
typedef struct {
    rd_ui *ui;
    rd_ui_config *config;
    HWND tab,body;
    int index,scroll,extent,height,width,left,content,top;
    int arranging,scroll_remainder;
    unsigned requests;
    int valid_policy,custom_folder,folder_changed;
    int changed,update_changed;
    wchar_t folder[MAX_PATH];
} options;
static const int presets[][2]={{52,60},{80,30},{95,30}};

static LRESULT CALLBACK slider_skin(HWND w,UINT msg,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR context) {
    (void)context;
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(w,slider_skin,id);
    if(msg==WM_PAINT){
        RECT thumb={0},track={0};
        SendMessageW(w,TBM_GETTHUMBRECT,0,(LPARAM)&thumb);
        SendMessageW(w,TBM_GETCHANNELRECT,0,(LPARAM)&track);
        rd_paint p;
        rd_begin(&p,w);
        int x=rd_units(w,(thumb.left+thumb.right)/2),y=p.h/2;
        int left=rd_units(w,track.left),right=rd_units(w,track.right);
        rd_box(&p,0,0,p.w+2,p.h+2,0,PAPER,PAPER);
        rd_box(&p,left,y-2,right-left,4,2,LINE,LINE);
        rd_box(&p,left,y-2,x-left,4,2,BRAND,BRAND);
        rd_box(&p,x-8,y-8,16,16,8,BRAND,BRAND);
        if(GetFocus()==w)rd_box(&p,x-4,y-4,8,8,4,PAPER,PAPER);
        rd_end(&p);
        return 0;
    }
    return DefSubclassProc(w,msg,a,b);
}

static void update_help(HWND hwnd) {
    const wchar_t *help=IsDlgButtonChecked(hwnd,2072)?
        L"Фоновые проверки отключены. Нажмите «Проверить сейчас», чтобы узнать о новой версии и решить, устанавливать ли её.":
        IsDlgButtonChecked(hwnd,2071)?
        L"Проверяем GitHub при запуске и каждые 6 часов. После завершения сеанса установим обновление, перезапустим программу и сообщим номер версии.":
        L"Проверяем GitHub при запуске и каждые 6 часов. Перед загрузкой покажем номер версии и размер пакета. Для установки нужно ваше согласие.";
    SetDlgItemTextW(hwnd,1502,help);
}

static int pref_value(HWND body,int id){
    return IsDlgButtonChecked(body,id)==BST_CHECKED;
}
static void check(HWND body,int id,int value){
    CheckDlgButton(body,id,value?BST_CHECKED:BST_UNCHECKED);
}
static unsigned request_value(HWND body){
    return pref_value(body,2160)?1:pref_value(body,2161)?2:0;
}
static void refresh_access(options *s,int reset){
    HWND b=s->body;
    int edited=s->valid_policy&&request_value(b)!=s->requests;
    rd_policy p={0};
    s->valid_policy=rd_policy_read(&p)>=0;
    int can=s->valid_policy&&rd_share_can_configure();
    if(reset||!edited){
        s->requests=s->valid_policy?p.requests:0;
        CheckRadioButton(b,2160,2162,s->requests==1?2160:s->requests==2?2161:2162);
    }
    for(int id=2160;id<=2162;id++)EnableWindow(GetDlgItem(b,id),can);
    EnableWindow(GetDlgItem(b,2025),rd_share_can_configure());
    EnableWindow(GetDlgItem(b,2060),rd_share_can_configure()&&IsWindowEnabled(GetDlgItem(s->ui->share,1121)));
    EnableWindow(GetDlgItem(b,2061),rd_share_can_configure());
    EnableWindow(GetDlgItem(b,2091),!rd_tabs_parent()&&!rd_share_has_peer());
    const wchar_t *names[]={L"Подтверждение владельца",L"Только просмотр",L"Просмотр и управление",L"Полный доступ"};
    wchar_t text[150]={0};
    if(s->valid_policy)swprintf(text,ARRAYSIZE(text),L"%ls   ·   %ls",names[p.automatic],
        p.has_key?L"Постоянный пароль задан":L"Постоянный пароль не задан");
    SecureZeroMemory(&p,sizeof(p));
    SetDlgItemTextW(b,2164,*text?text:L"Настройки доступа недоступны.");
    SetDlgItemTextW(b,2163,!can?L"Для изменений откройте главное окно вне сеанса.":
        L"Без пароля каждый запрос подтверждает владелец компьютера.");
}
static void update_folder(options *s){
    SetDlgItemTextW(s->body,2150,s->custom_folder<0?L"Папка недоступна. Выберите другую папку.":
        *s->folder?s->folder:L"По умолчанию   ·   Видео  \\  Remote Desktop");
    EnableWindow(GetDlgItem(s->body,2152),s->custom_folder!=0);
}
static void update_levels(HWND b){
    int values[3]={0};
    for(int i=0;i<3;i++){
        int id=i==2?2143:2001+i;
        values[i]=(int)SendDlgItemMessageW(b,id,TBM_GETPOS,0,0);
        wchar_t value[32]={0};
        swprintf(value,ARRAYSIZE(value),i==1?L"%d кадр/с":L"%d %%",values[i]);
        SetDlgItemTextW(b,i==2?2144:2011+i,value);
        InvalidateRect(GetDlgItem(b,id),NULL,FALSE);
    }
    for(int i=0;i<3;i++)rd_style(GetDlgItem(b,2021+i),
        presets[i][0]==values[0]&&presets[i][1]==values[1]?RD_TINT:RD_SECONDARY,0,PAPER);
    EnableWindow(GetDlgItem(b,2143),pref_value(b,1004));
}
static void load_options(options *s) {
    HWND b=s->body;const rd_ui_config *c=s->config;
    check(b,1002,c->show_statusbar);
    check(b,1003,c->show_connection_bar);
    check(b,1004,c->enable_audio);
    check(b,1005,c->dark);
    check(b,2031,c->automatic_in);
    check(b,2032,c->automatic_out);
    check(b,2036,c->compact_book);
    check(b,2037,c->per_device);
    check(b,2038,c->show_cursor);
    check(b,2140,c->show_previews);
    check(b,2141,c->original_size);
    check(b,2142,c->start_fullscreen);
    check(b,2146,c->prefer_downloads);
    check(b,2147,c->enable_clipboard);
    check(b,2155,c->accept_print);
    int status=rd_record_get_folder(s->folder);
    s->custom_folder=status<0?-1:status==0;
    update_folder(s);
    rd_network_options(b,0);
    for(int i=0;i<3;i++){
        int id=i==2?2143:2001+i;
        SendDlgItemMessageW(b,id,TBM_SETRANGE,TRUE,i==2?MAKELONG(0,100):i?MAKELONG(1,60):MAKELONG(20,95));
        SendDlgItemMessageW(b,id,TBM_SETPOS,TRUE,i==2?c->volume:i?c->fps_limit:c->quality);
    }
    update_levels(b);
    for(int i=0;i<2;i++)EnableWindow(GetDlgItem(b,i?2148:2090),!rd_tabs_parent());
    refresh_access(s,1);
    rd_updates_controls(b);
    update_help(b);
}
static int apply_options(options *s,int manual){
    HWND b=s->body;
    if(s->valid_policy&&s->requests!=request_value(b)){
        if(rd_share_change_requests(s->requests,request_value(b))){
            MessageBoxW(s->tab,L"Не удалось сохранить приём по ID. Завершите входящий сеанс и проверьте настройки доступа.",
                L"Безопасность",MB_ICONWARNING);
            refresh_access(s,1);
            return 0;
        }
        s->requests=request_value(b);
    }
    if(s->folder_changed&&rd_record_save_folder(s->folder)){
        MessageBoxW(s->tab,L"Проверьте доступ к выбранной папке и повторите попытку.",L"Запись",MB_ICONWARNING);
        return 0;
    }
    if(!rd_updates_save(b,manual))return 0;
    rd_network_options(b,1);
    rd_ui_config *c=s->config;
    c->show_statusbar=pref_value(b,1002);
    c->show_connection_bar=pref_value(b,1003);
    c->enable_audio=pref_value(b,1004);
    c->dark=pref_value(b,1005);
    c->automatic_in=pref_value(b,2031);
    c->automatic_out=pref_value(b,2032);
    c->compact_book=pref_value(b,2036);
    c->per_device=pref_value(b,2037);
    c->show_cursor=pref_value(b,2038);
    c->show_previews=pref_value(b,2140);
    c->original_size=pref_value(b,2141);
    c->start_fullscreen=pref_value(b,2142);
    c->prefer_downloads=pref_value(b,2146);
    c->enable_clipboard=pref_value(b,2147);
    c->accept_print=pref_value(b,2155);
    c->quality=(int)SendDlgItemMessageW(b,2001,TBM_GETPOS,0,0);
    c->fps_limit=(int)SendDlgItemMessageW(b,2002,TBM_GETPOS,0,0);
    c->volume=(int)SendDlgItemMessageW(b,2143,TBM_GETPOS,0,0);
    return 1;
}

static void wake(options *s) {
    char text[32]={0};
    uint8_t packet[102];
    GetDlgItemTextA(s->body,2156,text,ARRAYSIZE(text));
    if(rd_wake_packet(text,packet)){
        SetDlgItemTextW(s->body,2158,L"Проверьте MAC-адрес. Например, 02:1A:2B:3C:4D:5E.");
        SetFocus(GetDlgItem(s->body,2156));
        return;
    }
    BOOL yes=TRUE;
    SOCKET sock=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    struct sockaddr_in dst={0};
    dst.sin_family=AF_INET;
    dst.sin_addr.s_addr=htonl(INADDR_BROADCAST);
    dst.sin_port=htons(9);
    int sent=sock!=INVALID_SOCKET&&
        !setsockopt(sock,SOL_SOCKET,SO_BROADCAST,(const char*)&yes,sizeof(yes))&&
        sendto(sock,(const char*)packet,sizeof(packet),0,(struct sockaddr*)&dst,sizeof(dst))==(int)sizeof(packet);
    if(sock!=INVALID_SOCKET)closesocket(sock);
    SecureZeroMemory(packet,sizeof(packet));
    SetDlgItemTextW(s->body,2158,sent?L"Сигнал отправлен. Подождите, пока компьютер включится.":
        L"Не удалось отправить сигнал. Проверьте подключение к сети.");
}
static void open_item(HWND w,const wchar_t *target){
    if(!target||!*target||(INT_PTR)ShellExecuteW(w,L"open",target,NULL,NULL,SW_SHOWNORMAL)<=32)
        MessageBoxW(w,L"Не удалось открыть выбранный объект.",L"Remote Desktop",MB_ICONWARNING);
}
static void open_licenses(HWND w){
    wchar_t file[MAX_PATH],*tail;
    DWORD length=GetModuleFileNameW(NULL,file,MAX_PATH);
    if(length&&length<MAX_PATH-36&&(tail=wcsrchr(file,L'\\'))){
        wcscpy(tail+1,L"THIRD-PARTY-NOTICES.txt");
        if(GetFileAttributesW(file)!=INVALID_FILE_ATTRIBUTES){open_item(w,file);return;}
        *tail=0;
        if((tail=wcsrchr(file,L'\\'))&&!_wcsicmp(tail+1,L"bin")){
            wcscpy(tail+1,L"THIRD-PARTY-NOTICES.txt");
            if(GetFileAttributesW(file)!=INVALID_FILE_ATTRIBUTES){open_item(w,file);return;}
        }
    }
    open_item(w,L"https://github.com/KodKalcor/Remote-Desktop/releases/download/v" RD_VERSION_W L"/THIRD-PARTY-NOTICES.txt");
}
static void choose_folder(options *s){
    BROWSEINFOW browse={.hwndOwner=s->tab,.lpszTitle=L"Папка для записи сеансов",
        .ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE|BIF_EDITBOX};
    PIDLIST_ABSOLUTE folder=SHBrowseForFolderW(&browse);
    if(!folder)return;
    wchar_t path[MAX_PATH]={0};
    int ok=SHGetPathFromIDListW(folder,path);
    CoTaskMemFree(folder);
    if(!ok||wcslen(path)>MAX_PATH-72||path[1]!=L':'||path[2]!=L'\\'){
        MessageBoxW(s->tab,L"Выберите папку на диске с более коротким путём.",L"Запись",MB_ICONWARNING);
        return;
    }
    wcscpy(s->folder,path);
    s->custom_folder=s->folder_changed=1;
    update_folder(s);
}
static void run_action(options *s,int id){
    HWND w=s->tab,b=s->body;
    switch(id){
    case 2025:case 2060:case 2061:
        SendMessageW(s->ui->share,WM_COMMAND,id==2025?1130:id==2060?1131:1132,(LPARAM)w);
        refresh_access(s,0);
        break;
    case 2092:case 2149: rd_audit_dialog(w);break;
    case 2091:
        if(!rd_tabs_parent()&&!rd_share_has_peer())rd_devices_dialog(w,NULL);
        break;
    case 2090:case 2148:
        if(!rd_tabs_parent())rd_account_show(w,s->ui);
        break;
    case 2024:rd_agent_settings(w);break;
    case 2026:rd_background_settings(w);break;
    case 2039:
        MessageBoxW(w,L"1. Введите ID и нажмите «Подключиться». Сверьте код с владельцем, прежде чем он нажмёт «Разрешить».\n\n"
            L"2. Пока ждёте ответа, можно войти по одноразовому или постоянному паролю. При включённой двухфакторной защите потребуется код из приложения.\n\n"
            L"3. На Android нажмите «Принять сеанс», разрешите касания и выберите приложения. Управляйте левой кнопкой, перетаскиванием и колёсиком. Правая кнопка возвращает назад.",
            L"Как подключиться",MB_OK|MB_ICONINFORMATION);break;
    case 2033:{
        wchar_t path[MAX_PATH]={0};
        if(s->custom_folder==1)wcscpy(path,s->folder);
        else if(s->custom_folder==0)rd_record_default_folder(path);
        open_item(w,path);break;
    }
    case 2034:{
        PWSTR dir=NULL;
        SHGetKnownFolderPath(&FOLDERID_Downloads,0,NULL,&dir);
        open_item(w,dir);
        CoTaskMemFree(dir);break;
    }
    case 2145:open_item(w,L"ms-settings:sound");break;
    case 2151:choose_folder(s);break;
    case 2152:
        s->folder[0]=0;
        s->folder_changed=1;s->custom_folder=0;
        update_folder(s);break;
    case 2154:open_item(w,L"ms-settings:printers");break;
    case 2157:wake(s);break;
    case 2159:open_item(w,L"https://github.com/KodKalcor/Remote-Desktop#ии-агенты");break;
    case 2165:open_licenses(w);break;
    case 2166:open_item(w,L"https://github.com/KodKalcor/Remote-Desktop");break;
    case 2167:open_item(w,L"https://varneth.ru/");break;
    case 2168:open_item(w,L"https://github.com/KodKalcor/Remote-Desktop/releases");break;
    case 2169:open_item(w,L"https://github.com/KodKalcor/Remote-Desktop#подключение");break;
    case 2170:open_item(w,L"https://github.com/KodKalcor/Remote-Desktop/issues");break;
    case 2021:case 2022:case 2023:
        for(int j=0;j<2;j++)SendDlgItemMessageW(b,2001+j,TBM_SETPOS,TRUE,presets[id-2021][j]);
        update_levels(b);break;
    case 1004:update_levels(b);break;
    case 2070:case 2071:case 2072:update_help(b);break;
    }
}

static LRESULT CALLBACK value_proc(HWND w,UINT msg,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR ctx){
    (void)ctx;
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(w,value_proc,id);
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_PAINT){
        rd_paint p;
        rd_begin(&p,w);
        wchar_t text[460]={0};GetWindowTextW(w,text,ARRAYSIZE(text));
        int code=GetDlgCtrlID(w),level=code==2011||code==2012||code==2144;
        rd_box(&p,0,0,p.w+2,p.h+2,0,PAPER,PAPER);
        rd_label(&p,0,0,p.w,p.h,text,14,level?600:400,level?BRAND:MUTED,
                 level?DT_RIGHT:code==2150?DT_PATH_ELLIPSIS:DT_WORDBREAK);
        rd_end(&p);
        return 0;
    }
    return DefSubclassProc(w,msg,a,b);
}
static HWND control(HWND parent,int id,LPCWSTR cls,LPCWSTR label,DWORD style){
    return CreateWindowExW(0,cls,label,WS_CHILD|style,0,0,1,1,parent,(HMENU)(INT_PTR)id,
                          GetModuleHandleW(NULL),NULL);
}
static HWND value_label(HWND parent,int id){
    HWND w=control(parent,id,L"STATIC",L"",SS_LEFT|SS_NOPREFIX|WS_GROUP);
    if(w)SetWindowSubclass(w,value_proc,1,0);
    return w;
}
static int make_fields(options *s){
    HWND b=s->body;
    for(unsigned n=0;n<ARRAYSIZE(sections);n++){
        for(const field *f=sections[n].items;f->label;f++){
            HWND w=NULL;
            if(!f->id)continue;
            switch(f->kind){
            case FIELD_OPTION:case FIELD_CHOICE:{
                DWORD style=f->kind==FIELD_OPTION?BS_AUTOCHECKBOX|WS_TABSTOP|WS_GROUP:
                      BS_AUTORADIOBUTTON|(f->arg?WS_GROUP|WS_TABSTOP:0);
                w=control(b,f->id,L"BUTTON",f->label,style);
                if(w)rd_style(w,RD_PLAIN,0,PAPER);
                break;
            }
            case FIELD_RANGE:
                w=control(b,f->id,TRACKBAR_CLASSW,f->label,TBS_NOTICKS|WS_TABSTOP|WS_GROUP);
                if(!w||!value_label(b,f->arg))return 0;
                SetWindowSubclass(w,slider_skin,1,0);
                break;
            case FIELD_VALUE:w=value_label(b,f->id);break;
            case FIELD_EDIT_MAC:
                w=control(b,f->id,L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL|WS_GROUP);
                if(w)rd_edit(w,f->label,17);
                break;
            default:
                w=control(b,f->id,L"BUTTON",f->label,BS_PUSHBUTTON|WS_TABSTOP|WS_GROUP);
                if(w)rd_style(w,f->id==2157||f->id==2025||f->id==2074?RD_PRIMARY:RD_SECONDARY,
                              f->kind==FIELD_PRESET?0:(wchar_t)f->arg,PAPER);
                break;
            }
            if(!w)return 0;
        }
    }
    return 1;
}
static int line_height(const field *f) {
    switch(f->kind){
        case FIELD_OPTION:return 32;
        case FIELD_CHOICE:return 37;
        case FIELD_RANGE:return 60;
        case FIELD_PRESET:return f->arg==2?50:0;
        case FIELD_FIRST:return 0;
        case FIELD_EDIT_MAC:return 54;
        case FIELD_NOTE:return wcslen(f->label)>74?47:30;
        case FIELD_VALUE:return f->id==1502?68:f->id==2073?50:31;
        default:return 48;
    }
}
static const field *measure_group(const field *f,int *height){
    int h=48;
    for(f++;f->label&&f->kind!=FIELD_GROUP;f++)h+=line_height(f);
    *height=h+12;
    return f;
}
static void position_control(HWND b,int id,int x,int y,int w,int h){
    rd_place(b,id,x,y,w,h);
    HWND child=GetDlgItem(b,id);
    if(!(GetWindowLongPtrW(child,GWL_STYLE)&WS_VISIBLE))ShowWindow(child,SW_SHOWNA);
}
/* Both layout and painting consume the same rows in logical 96-DPI units.
 * The viewport's own client rectangle clips controls when scrolled. */
static int content(options *s,rd_paint *p,int position){
    HWND b=s->body;
    const field *items=sections[s->index].items;
    int x=s->left+22,width=s->content-44,y=4-s->scroll;
    for(const field *g=items;g->label;){
        if(g->kind==FIELD_PRODUCT){
            if(p){
                rd_box(p,s->left,y,s->content,93,11,BLUE,BLUE);
                rd_box(p,x,y+21,51,51,12,RGB(255,255,255),RGB(255,255,255));
                rd_logo(p,x+12,y+12+21);
                rd_label(p,x+69,y+14,width-72,36,L"Remote Desktop",24,600,RGB(255,255,255),0);
                rd_label(p,x+70,y+48,width-72,26,L"VARNETH INTERACTIVE",13,500,RGB(227,239,255),0);
            }
            y+=109;g++;continue;
        }
        int height;
        const field *next=measure_group(g,&height);
        if(p){
            rd_box(p,s->left,y,s->content,height,10,PAPER,LINE);
            rd_label(p,x,y+12,width,29,g->label,17,600,INK,0);
        }
        int row=y+48;
        for(const field *f=g+1;f<next;f++){
            int h=line_height(f);
            if(p){
                if(f->kind==FIELD_NOTE)rd_label(p,x,row+2,width,h-2,f->label,14,400,MUTED,DT_WORDBREAK);
                if(f->kind==FIELD_RANGE)rd_label(p,x,row,width-102,23,f->label,14,500,INK,0);
                if(f->kind==FIELD_EDIT_MAC)rd_field(p,f->id,x,row,min(width,342),41);
            }
            if(position&&f->id){
                int half=(width-12)/2,third=(width-20)/3;
                switch(f->kind){
                case FIELD_PRESET:position_control(b,f->id,x+f->arg*(third+10),row,third,37);break;
                case FIELD_FIRST:case FIELD_SECOND:
                    position_control(b,f->id,x+(f->kind==FIELD_SECOND?half+12:0),row,half,37);break;
                case FIELD_ACTION:position_control(b,f->id,x,row,min(width,294),37);break;
                case FIELD_RANGE:
                    position_control(b,f->arg,x+width-104,row,104,23);
                    position_control(b,f->id,x-3,row+21,width+6,30);break;
                case FIELD_EDIT_MAC:position_control(b,f->id,x+12,row+9,min(width,342)-24,24);break;
                case FIELD_VALUE:position_control(b,f->id,x,row+2,width,h-5);break;
                default:position_control(b,f->id,x,row,width,h-3);break;
                }
            }
            row+=h;
        }
        y+=height+16;
        g=next;
    }
    return max(0,y+s->scroll-10);
}
static void arrange_body(options *s){
    if(s->arranging||!s->body)return;
    s->arranging=1;
    RECT r;GetClientRect(s->body,&r);
    s->height=rd_units(s->body,r.bottom);
    s->extent=content(s,NULL,0);
    s->scroll=max(0,min(s->scroll,s->extent-s->height));
    SCROLLINFO si={.cbSize=sizeof(si),.fMask=SIF_PAGE|SIF_RANGE|SIF_POS,.nMin=0,
        .nMax=max(0,s->extent-1),.nPage=(UINT)max(1,s->height),.nPos=s->scroll};
    SetScrollInfo(s->body,SB_VERT,&si,TRUE);
    GetClientRect(s->body,&r);
    int w=rd_units(s->body,r.right);
    s->content=max(1,min(810,w-48));
    s->left=max(14,(w-s->content)/2);
    content(s,NULL,1);
    InvalidateRect(s->body,NULL,FALSE);
    s->arranging=0;
}
static void move_page(options *s,int position){
    int y=max(0,min(s->extent-s->height,position));
    if(y!=s->scroll){s->scroll=y;arrange_body(s);}
}
static void reveal_control(options *s,HWND w){
    if(GetParent(w)!=s->body)return;
    RECT r;GetWindowRect(w,&r);
    MapWindowPoints(NULL,s->body,(POINT*)&r,2);
    int top=rd_units(w,r.top),bottom=rd_units(w,r.bottom);
    if(top<0)move_page(s,s->scroll+top-10);
    else if(bottom>s->height)move_page(s,s->scroll+bottom-s->height+10);
}
static void select_section(options *s,int index) {
    if(index<0||index>=(int)ARRAYSIZE(sections))return;
    if(s->index!=index){
        if(s->index>=0){
            for(const field *f=sections[s->index].items;f->label;f++)if(f->id){
                ShowWindow(GetDlgItem(s->body,f->id),SW_HIDE);
                if(f->kind==FIELD_RANGE)ShowWindow(GetDlgItem(s->body,f->arg),SW_HIDE);
            }
        }
        s->index=s->ui->settings_page=index;
        s->scroll=s->scroll_remainder=0;
    }
    for(int i=0;i<(int)ARRAYSIZE(sections);i++){
        HWND btn=GetDlgItem(s->tab,sections[i].id);
        rd_style(btn,i==index?RD_NAV_ACTIVE:RD_NAV,(wchar_t)sections[i].icon,PAPER);
    }
    if(sections[index].id==2051||sections[index].id==2057)refresh_access(s,0);
    if(sections[index].id==2058&&!s->update_changed){
        rd_updates_controls(s->body);
        update_help(s->body);
    }
    if(sections[index].id==2101){
        HKEY key;
        int found=RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"SYSTEM\\CurrentControlSet\\Control\\Print\\Printers\\Remote Desktop PDF",
            0,KEY_READ,&key)==ERROR_SUCCESS;
        if(found)RegCloseKey(key);
        SetDlgItemTextW(s->body,2153,found?L"Принтер Remote Desktop PDF установлен.":L"Принтер Remote Desktop PDF не найден.");
    }
    arrange_body(s);
    InvalidateRect(s->tab,NULL,FALSE);
}
static void arrange_tab(options *s){
    RECT r;GetClientRect(s->tab,&r);
    int w=rd_units(s->tab,r.right),h=rd_units(s->tab,r.bottom);
    if(w<330||h<200)return;
    int nav=s->width=w>=1000?232:212;
    int count=(int)ARRAYSIZE(sections),step=min(43,max(25,(h-82)/count));
    int y=54;
    s->top=64;
    for(int i=0;i<count;i++){
        if(i==10||i==12)y+=9;
        rd_place(s->tab,sections[i].id,10,y,nav-20,step);
        y+=step;
    }
    rd_place(s->tab,RD_SETTINGS_BODY,nav+1,s->top,w-nav-1,h-s->top-66);
    rd_place(s->tab,IDCANCEL,w-318,h-51,128,37);
    rd_place(s->tab,IDOK,w-179,h-51,150,37);
    arrange_body(s);
    InvalidateRect(s->tab,NULL,FALSE);
}
static void paint_tab(options *s){
    rd_paint p;rd_begin(&p,s->tab);
    int nav=s->width,title=max(nav+25,nav+1+s->left);
    rd_box(&p,0,0,p.w+2,p.h+2,0,SIDE,SIDE);
    rd_box(&p,0,0,nav,p.h+2,0,PAPER,PAPER);
    rd_box(&p,nav,0,1,p.h,0,LINE,LINE);
    rd_box(&p,0,0,p.w,1,0,LINE,LINE);
    rd_label(&p,22,10,nav-32,34,L"Настройки",20,600,INK,0);
    if(s->index>=0){
        const section *page=sections+s->index;
        rd_label(&p,title,11,p.w-title-154,43,page->title,23,600,INK,0);
        rd_label(&p,p.w-146,13,116,40,L"Версия " RD_VERSION_W,13,400,MUTED,DT_RIGHT);
    }
    rd_box(&p,nav+1,p.h-66,p.w-nav-1,66,0,PAPER,PAPER);
    rd_box(&p,nav+1,p.h-66,p.w-nav-1,1,0,LINE,LINE);
    rd_label(&p,nav+26,p.h-64,p.w-nav-360,63,L"Esc   ·   Закрыть без изменений",13,400,MUTED,0);
    rd_end(&p);
}

static void finish(options *s,int apply,int manual){
    if(manual&&!s->changed){
        /* Checking for updates alone must not rewrite network or access preferences. */
        if(!rd_updates_save(s->body,1))return;
        apply=0;
    }else if(apply){
        if(manual&&MessageBoxW(s->tab,L"Применить изменения во всех разделах и проверить обновления?",
                L"Настройки",MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDOK)return;
        if(!apply_options(s,manual))return;
    }
    rd_ui *ui=s->ui;
    DestroyWindow(s->tab);
    rd_settings_return(ui,apply);
}
static INT_PTR CALLBACK pane_proc(HWND w,UINT msg,WPARAM a,LPARAM b){
    if(msg==WM_INITDIALOG){
        SetWindowLongPtrW(w,GWLP_USERDATA,b);return TRUE;
    }
    options *s=(options*)GetWindowLongPtrW(w,GWLP_USERDATA);
    if(!s||s->index<0)return FALSE;
    INT_PTR color=rd_colors(msg,a,b,PAPER);
    if(color)return color;
    switch(msg){
    case WM_ERASEBKGND:return TRUE;
    case WM_PAINT:{
        rd_paint p;rd_begin(&p,w);
        rd_box(&p,0,0,p.w+2,p.h+2,0,SIDE,SIDE);
        content(s,&p,0);
        rd_end(&p);return TRUE;
    }
    case WM_VSCROLL:{
        int page=max(1,s->height-26);
        switch(LOWORD(a)){
        case SB_LINEUP:move_page(s,s->scroll-36);break;
        case SB_LINEDOWN:move_page(s,s->scroll+36);break;
        case SB_PAGEUP:move_page(s,s->scroll-page);break;
        case SB_PAGEDOWN:move_page(s,s->scroll+page);break;
        case SB_BOTTOM:move_page(s,s->extent);break;
        case SB_TOP:move_page(s,0);break;
        case SB_THUMBTRACK:case SB_THUMBPOSITION:{
            SCROLLINFO info={.cbSize=sizeof(info),.fMask=SIF_TRACKPOS};
            if(GetScrollInfo(w,SB_VERT,&info))move_page(s,info.nTrackPos);
            break;
        }}
        return TRUE;
    }
    case WM_HSCROLL:
        if(b)s->ui->settings_pending=s->changed=1;
        update_levels(w);return TRUE;
    case WM_CLOSE:finish(s,0,0);return TRUE;
    case WM_COMMAND:{
        int id=LOWORD(a);
        if(id==IDOK||id==IDCANCEL){finish(s,id==IDOK,0);return TRUE;}
        if(id==2156&&(HIWORD(a)==EN_SETFOCUS||HIWORD(a)==EN_KILLFOCUS))InvalidateRect(w,NULL,FALSE);
        if(HIWORD(a)!=BN_CLICKED)return FALSE;
        if(id==2074){
            if(IsWindowEnabled(GetDlgItem(w,id)))finish(s,1,1);
            return TRUE;
        }
        if(id>=2070&&id<=2072)s->ui->settings_pending=s->update_changed=1;
        else for(const field *f=sections[s->index].items;f->label;f++){
            if(f->id==id&&(f->kind==FIELD_OPTION||f->kind==FIELD_CHOICE||f->kind==FIELD_PRESET)){
                s->ui->settings_pending=s->changed=1;
                break;
            }
        }
        run_action(s,id);
        if(s->folder_changed)s->ui->settings_pending=s->changed=1;
        return TRUE;
    }}
    return FALSE;
}
static INT_PTR CALLBACK tab_proc(HWND w,UINT msg,WPARAM a,LPARAM b){
    if(msg==WM_INITDIALOG){
        SetWindowLongPtrW(w,GWLP_USERDATA,b);return TRUE;
    }
    options *s=(options*)GetWindowLongPtrW(w,GWLP_USERDATA);
    if(!s)return FALSE;
    switch(msg){
    case WM_ERASEBKGND:return TRUE;
    case WM_PAINT:paint_tab(s);return TRUE;
    case WM_SIZE:case WM_DPICHANGED_AFTERPARENT:
        if(s->index>=0)arrange_tab(s);
        return TRUE;
    case WM_CLOSE:finish(s,0,0);return TRUE;
    case WM_COMMAND:{
        int id=LOWORD(a);
        if(id==IDOK||id==IDCANCEL){finish(s,id==IDOK,0);return TRUE;}
        for(unsigned i=0;i<ARRAYSIZE(sections);i++)if(sections[i].id==id){
            select_section(s,(int)i);
            return TRUE;
        }
        break;
    }
    case WM_NCDESTROY:
        s->ui->settings=NULL;
        s->ui->settings_pending=0;
        SetWindowLongPtrW(w,GWLP_USERDATA,0);
        free(s);
        return FALSE;
    }
    return FALSE;
}
static int init_tab(rd_ui *u,rd_ui_config *config){
    options *s=calloc(1,sizeof(*s));
    if(!s)return 0;
    s->ui=u;s->config=config;s->index=-1;
    HWND w=CreateDialogParamW(u->hinstance,MAKEINTRESOURCEW(102),u->hwnd,tab_proc,(LPARAM)s);
    if(!w){free(s);return 0;}
    u->settings=s->tab=w;
    SetWindowLongPtrW(w,GWLP_ID,RD_SETTINGS_TAB);
    for(unsigned i=0;i<ARRAYSIZE(sections);i++){
        const section *page=sections+i;
        if(!rd_button(w,page->id,page->title,RD_NAV,page->icon))goto fail;
    }
    s->body=CreateDialogParamW(u->hinstance,MAKEINTRESOURCEW(117),w,pane_proc,(LPARAM)s);
    if(!s->body)goto fail;
    SetWindowLongPtrW(s->body,GWLP_ID,RD_SETTINGS_BODY);
    SetWindowTheme(s->body,rd_dark?L"DarkMode_Explorer":L"Explorer",NULL);
    if(!make_fields(s))goto fail;
    if(!rd_button(w,IDCANCEL,L"Отмена",RD_SECONDARY,0)||
       !rd_button(w,IDOK,L"Применить",RD_PRIMARY,0xe73e))goto fail;
    load_options(s);
    select_section(s,u->settings_page);
    ShowWindow(s->body,SW_SHOWNA);
    return 1;
fail:
    DestroyWindow(w);
    return 0;
}
int rd_ui_show_settings_dialog(rd_ui *u,rd_ui_config *config){
    if(!u||!config)return -1;
    if(!u->settings&&!init_tab(u,config))return -1;
    options *s=(options*)GetWindowLongPtrW(u->settings,GWLP_USERDATA);
    if(!s)return -1;
    for(HWND w=GetWindow(u->hwnd,GW_CHILD);w;w=GetWindow(w,GW_HWNDNEXT)){
        if(w==u->settings||GetDlgCtrlID(w)==H_NEW||GetDlgCtrlID(w)==RD_UI_BTN_SETTINGS||
           GetPropW(w,L"RD.TabRank"))continue;
        if(GetWindowLongPtrW(w,GWL_STYLE)&WS_VISIBLE)ShowWindow(w,SW_HIDE);
    }
    select_section(s,s->index);
    RECT r;GetClientRect(u->hwnd,&r);
    int top=rd_px(u->hwnd,38);
    SetWindowPos(u->settings,HWND_TOP,0,top,r.right,max(1,r.bottom-top),SWP_SHOWWINDOW|SWP_NOACTIVATE);
    SetFocus(GetDlgItem(u->settings,sections[s->index].id));
    return 1;
}
void rd_settings_layout(rd_ui *u,int width,int height){
    HWND w=u->hwnd;
    HWND button=GetDlgItem(w,RD_UI_BTN_SETTINGS);
    SetWindowTextW(button,L"Настройки");
    rd_style(button,RD_SELECTED,0xe713,SIDE);
    rd_tabs_layout(u,width,1);
    rd_place(w,RD_SETTINGS_TAB,0,38,width,max(1,height-38));
    InvalidateRect(w,NULL,FALSE);
}
int rd_settings_route(rd_ui *u,MSG *msg){
    if(!rd_settings_visible(u)||!IsWindowVisible(u->settings))return 0;
    HWND tab=u->settings;
    options *s=(options*)GetWindowLongPtrW(tab,GWLP_USERDATA);
    if(!s||s->index<0)return 0;
    if(msg->message==WM_MOUSEWHEEL&&(msg->hwnd==tab||IsChild(tab,msg->hwnd))){
        s->scroll_remainder+=GET_WHEEL_DELTA_WPARAM(msg->wParam);
        move_page(s,s->scroll-78*(s->scroll_remainder/WHEEL_DELTA));
        s->scroll_remainder%=WHEEL_DELTA;
        return 1;
    }
    if(msg->hwnd!=tab&&!IsChild(tab,msg->hwnd))return 0;
    if(msg->message==WM_KEYDOWN){
        int key=(int)msg->wParam;
        if(key==VK_ESCAPE){finish(s,0,0);return 1;}
        if((key==VK_UP||key==VK_DOWN)&&GetParent(msg->hwnd)==tab){
            for(unsigned n=0;n<ARRAYSIZE(sections);n++)if(GetDlgCtrlID(msg->hwnd)==sections[n].id){
                int count=(int)ARRAYSIZE(sections);
                int page=((int)n+count+(key==VK_DOWN?1:-1))%count;
                select_section(s,page);
                SetFocus(GetDlgItem(tab,sections[page].id));
                return 1;
            }
        }
        if((key==VK_PRIOR||key==VK_NEXT)&&GetDlgCtrlID(msg->hwnd)!=2001&&
           GetDlgCtrlID(msg->hwnd)!=2002&&GetDlgCtrlID(msg->hwnd)!=2143){
            move_page(s,s->scroll+(key==VK_PRIOR?-1:1)*max(1,s->height-26));return 1;
        }
    }
    if(IsDialogMessageW(tab,msg)){
        if(u->settings==tab&&msg->message==WM_KEYDOWN)reveal_control(s,GetFocus());
        return 1;
    }
    return 0;
}
