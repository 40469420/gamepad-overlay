#include "lan-sender.hpp"
#include <vector>
#include <utility>
#include <cmath>
#define GAMEPAD_SENDER
#define blog(...) ((void)0)
#include "controller-input.hpp"
#undef blog

namespace {
using namespace padlink;
struct Reader {
    int selected;
    uint64_t batteryAt{},probeAt{},retryAt{};
    int battery=-1,slot=-1;
    unsigned previous{};
    void operator()(Message &m){
        pads110::MotionBatch activity;
        activity.since=Clock::now();
        auto dev=pads110::resolve(selected,&activity);
        auto now=nowMs();
        if(dev.key==pads110::automatic && !dev.instance){
            if(now>=probeAt){
                probeAt=now+500;slot=-1;
                XINPUT_STATE test{};
                for(int i=0;i<4;i++)if(XInputGetState(i,&test)==ERROR_SUCCESS){slot=i;break;}
            }
            dev.key=slot;
        }
        if(dev.key>=0 && dev.key<4){
            XINPUT_STATE input{};
            if(now<retryAt)return;
            if(XInputGetState(dev.key,&input)!=ERROR_SUCCESS){
                // Disconnected slots can block on a device search.
                retryAt=now+240;batteryAt=0;slot=-1;
                return;
            }
            dev.pad=input.Gamepad;
            if(!dev.instance)dev.instance=0x80000000u+unsigned(dev.key);
            if(now>=batteryAt || dev.instance!=previous){
                XINPUT_BATTERY_INFORMATION b{};battery=-1;
                if(XInputGetBatteryInformation(dev.key,BATTERY_DEVTYPE_GAMEPAD,&b)==ERROR_SUCCESS)
                    battery=b.BatteryType==BATTERY_TYPE_WIRED?4:b.BatteryType==BATTERY_TYPE_DISCONNECTED?-1:int(b.BatteryLevel);
                batteryAt=now+5000;previous=dev.instance;
            }
            dev.battery=battery;
        }
        if(!dev.instance)return;
        m.device=dev.instance;m.pad=dev.pad;m.battery=uint8_t(dev.battery+1);m.ps=dev.ps;
    }
};
struct Window {
    Sender sender;
    HWND hwnd{},code{},ip{},devices{},toggle{},status{},forget{};
    HFONT font{},title{};
    HBRUSH bg=CreateSolidBrush(RGB(27,27,30)),box=CreateSolidBrush(RGB(47,47,52));
    unsigned revision{};
    int scale=96;
    bool sending{};
    std::wstring last;
    ~Window(){DeleteObject(font);DeleteObject(title);DeleteObject(bg);DeleteObject(box);}
    int px(int v){return MulDiv(v,scale,96);}
    HWND add(const wchar_t *kind,const wchar_t *label,int x,int y,int w,int h,DWORD style=0,int id=0){
        HWND item=CreateWindowExW(0,kind,label,WS_CHILD|WS_VISIBLE|style,px(x),px(y),px(w),px(h),
            hwnd,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
        SendMessageW(item,WM_SETFONT,WPARAM(font),TRUE);return item;
    }
    int selected(){
        return int(SendMessageW(devices,CB_GETITEMDATA,SendMessageW(devices,CB_GETCURSEL,0,0),0));
    }
    void refresh(){
        int value=selected();
        SendMessageW(devices,CB_RESETCONTENT,0,0);
        auto append=[&](const wchar_t *name,int id){
            auto pos=SendMessageW(devices,CB_ADDSTRING,0,LPARAM(name));
            SendMessageW(devices,CB_SETITEMDATA,pos,id);
            if(value==id)SendMessageW(devices,CB_SETCURSEL,pos,0);
        };
        append(L"Auto detect",-1);
        bool listed[4]{};
        {
            std::lock_guard lock(pads110::gate);
            revision=pads110::revision.load();
            for(auto &item:pads110::devices){
                wchar_t name[256]{};
                if(!MultiByteToWideChar(CP_UTF8,0,item.name.c_str(),-1,name,256))wcscpy_s(name,L"Controller");
                append(name,item.key);
                if(item.key>=0 && item.key<4)listed[item.key]=true;
            }
        }
        for(int i=0;i<4;i++)if(!listed[i])append((L"XInput slot "+std::to_wstring(i)).c_str(),i);
        if(SendMessageW(devices,CB_GETCURSEL,0,0)==CB_ERR)SendMessageW(devices,CB_SETCURSEL,0,0);
    }
    void show(const std::wstring &s){
        if(last!=s){SetWindowTextW(status,s.c_str());last=s;}
    }
    void init(){
        scale=GetDpiForWindow(hwnd);
        auto face=[&](int size,int weight){return CreateFontW(-px(size),0,0,0,weight,0,0,0,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");};
        font=face(15,FW_NORMAL);title=face(24,FW_SEMIBOLD);
        auto header=add(L"STATIC",L"Gamepad Sender",24,19,400,36);
        SendMessageW(header,WM_SETFONT,WPARAM(title),TRUE);
        add(L"STATIC",L"On the streaming PC, open Customizer → Appearance.\nSelect Gaming PC over LAN and show the pairing code.",24,63,426,51);
        add(L"STATIC",L"Controller",24,125,420,23);
        devices=add(L"COMBOBOX",L"",24,150,424,245,CBS_DROPDOWNLIST|WS_VSCROLL|WS_TABSTOP);
        refresh();
        add(L"STATIC",L"Pairing code",24,197,410,22);
        code=add(L"EDIT",L"",24,222,333,31,WS_TABSTOP|ES_PASSWORD|ES_AUTOHSCROLL|WS_BORDER);
        forget=add(L"BUTTON",L"Forget",365,222,83,31,WS_TABSTOP,2);
        SendMessageW(code,EM_SETLIMITTEXT,48,0);
        auto key=load(L"Sender");
        if(key!=Key{})SetWindowTextW(code,format(key).c_str());
        add(L"STATIC",L"Streaming PC IPv4  ·  Leave blank for auto discovery",24,271,428,23);
        ip=add(L"EDIT",L"",24,297,424,31,WS_TABSTOP|ES_AUTOHSCROLL|WS_BORDER);
        SendMessageW(ip,EM_SETLIMITTEXT,15,0);
        toggle=add(L"BUTTON",L"Start sending",24,353,424,40,WS_TABSTOP|BS_DEFPUSHBUTTON,1);
        status=add(L"STATIC",L"",24,413,424,48);
        show(L"Ready. Only controller input and battery are shared.");
        SetTimer(hwnd,1,250,nullptr);
    }
    void clearKey(){
        if(sending)return;
        auto result=RegDeleteKeyValueW(HKEY_CURRENT_USER,storePath,L"Sender");
        if(result!=ERROR_SUCCESS && result!=ERROR_FILE_NOT_FOUND){
            show(L"Could not remove the saved code for this Windows account.");return;
        }
        SetWindowTextW(code,L"");SetFocus(code);
        show(L"Code cleared on this PC. Use Forget in OBS to revoke the pairing.");
    }
    void click(){
        if(sending){sender.close();sending=false;show(L"Stopped. No input is being sent.");}
        else{
            wchar_t text[64]{};GetWindowTextW(code,text,64);
            Key key{};sockaddr_in target{};
            if(!parse(text,key)){show(L"Enter all 20 characters of the code shown in OBS.");return;}
            GetWindowTextW(ip,text,64);
            if(!destination(text,target)){show(L"Enter a private IPv4 address or leave it blank.");return;}
            if(!sender.start(key,target,Reader{selected()})){show(L"Could not start the sending thread.");return;}
            save(L"Sender",key);sending=true;show(L"Looking for the paired streaming PC…");
        }
        for(auto control:{code,ip,devices,forget})EnableWindow(control,!sending);
        SetWindowTextW(toggle,sending?L"Stop sending":L"Start sending");
    }
    void tick(){
        if(!sending && revision!=pads110::revision && !SendMessageW(devices,CB_GETDROPPEDSTATE,0,0))refresh();
        if(!sending)return;
        switch(sender.state.load()){
        case -1:show(L"Network error. Check the address and network connection.");break;
        case 0:show(L"Searching… Check the code and keep the LAN source visible in OBS. Try an IPv4 address if needed.");break;
        case 1:show(L"Sending controller input   ·   "+std::to_wstring(sender.rtt.load())+L" ms round trip");break;
        case 2:show(L"Paired. Waiting for the selected controller…");break;
        }
    }
} ui;
LRESULT CALLBACK windowProc(HWND h,UINT m,WPARAM w,LPARAM l){
    switch(m){
    case WM_CREATE:ui.hwnd=h;ui.init();return 0;
    case WM_COMMAND:
        if(HIWORD(w)==BN_CLICKED){
            if(LOWORD(w)==1)ui.click();
            else if(LOWORD(w)==2 && HWND(l)==ui.forget)ui.clearKey();
        }
        return 0;
    case WM_TIMER:ui.tick();return 0;
    case WM_CLOSE:ui.sender.close();DestroyWindow(h);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:{
        bool edit=m==WM_CTLCOLOREDIT;
        SetTextColor((HDC)w,RGB(239,239,243));
        SetBkColor((HDC)w,edit?RGB(47,47,52):RGB(27,27,30));
        return LRESULT(edit?ui.box:ui.bg);
    }}
    return DefWindowProcW(h,m,w,l);
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    WNDCLASSW wc{};wc.lpfnWndProc=windowProc;wc.hInstance=instance;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hbrBackground=ui.bg;wc.lpszClassName=L"GamepadOverlaySender";
    if(!RegisterClassW(&wc))return 1;
    ui.scale=GetDpiForSystem();
    RECT rect{0,0,ui.px(472),ui.px(472)};
    DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
    AdjustWindowRectExForDpi(&rect,style,FALSE,0,ui.scale);
    HWND hwnd=CreateWindowW(wc.lpszClassName,L"Gamepad Overlay  |  Gaming PC",style,CW_USEDEFAULT,CW_USEDEFAULT,
        rect.right-rect.left,rect.bottom-rect.top,nullptr,nullptr,instance,nullptr);
    if(!hwnd)return 2;
    pads110::stopping=false;
    try{pads110::reader=std::thread(pads110::run);}catch(...){}
    ShowWindow(hwnd,show);
    MSG msg{};
    while(GetMessageW(&msg,nullptr,0,0)>0){
        if(!IsDialogMessageW(hwnd,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
    }
    ui.sender.close();pads110::stop();return 0;
}

