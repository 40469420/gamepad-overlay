// Editor-only state. Never serialize activation codes or setup input into presets.
Str lastTwitch,twNotice,openedCode;
std::string publicId;
bool setupOpen{},awaitingLogin{};
uint64_t noticeUntil{};
void notice(Str msg){
    twNotice=std::move(msg);noticeUntil=GetTickCount64()+3500;panelRefresh();
}
void openTwitch(const Str &url){
    if(url.empty())return;
    if(INT_PTR(ShellExecuteW(hwnd,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL))<=32)
        notice(L"Browser unavailable. Open the link manually.");
}
void copyCode(const Str &code){
    if(code.empty() || !OpenClipboard(hwnd)){notice(L"Could not copy. Enter the code manually.");return;}
    size_t bytes=(code.size()+1)*sizeof(wchar_t);
    HGLOBAL mem=GlobalAlloc(GMEM_MOVEABLE,bytes);
    void *p=mem?GlobalLock(mem):nullptr;
    bool ok=false;
    if(p){
        std::memcpy(p,code.c_str(),bytes);GlobalUnlock(mem);
        ok=EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,mem);
    }
    if(!ok && mem)GlobalFree(mem);
    CloseClipboard();notice(ok?L"Code copied":L"Enter the code manually.");
}
void requestCode(){
    scroll=0;twNotice.clear();openedCode.clear();awaitingLogin=true;
    twitch::connect(publicId);panelRefresh();
}
void pasteClient(){
    Str id;
    if(OpenClipboard(hwnd)){
        HANDLE h=GetClipboardData(CF_UNICODETEXT);
        auto p=h?static_cast<const wchar_t*>(GlobalLock(h)):nullptr;
        if(p){
            size_t n=wcsnlen_s(p,std::min<size_t>(GlobalSize(h)/sizeof(wchar_t),80));
            id.assign(p,n);GlobalUnlock(h);
        }
        CloseClipboard();
    }
    const auto start=id.find_first_not_of(L" \r\n\t");
    if(start!=Str::npos)id=id.substr(start,id.find_last_not_of(L" \r\n\t")-start+1);
    if(id.size()<8 || id.size()>64 || id.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=Str::npos){
        notice(L"Copy the public Client ID first.");return;
    }
    publicId=utf8(id);requestCode();
}
static unsigned secondsLeft(const twitch::Snapshot &s){
    auto now=GetTickCount64();return s.expires>now?unsigned((s.expires-now+999)/1000):0;
}
void twitchTick(){
    auto s=twitch::read();
    if(awaitingLogin && !s.login.empty()){
        awaitingLogin=setupOpen=false;
        scroll=0;
        if(!obs_data_get_bool(data(),"tw_on")){
            snapshot();obs_data_set_bool(data(),"tw_on",true);changed();
        }
    }
    if(page!=Twitch || !query.empty())return;
    if(awaitingLogin && secondsLeft(s) && !s.code.empty() && openedCode!=s.code){
        openedCode=s.code;openTwitch(s.activation);
    }
    if(!twNotice.empty() && GetTickCount64()>=noticeUntil)twNotice.clear();
    Str key=s.status+s.login+s.code+std::to_wstring(secondsLeft(s))+twNotice;
    if(lastTwitch!=key){lastTwitch=key;panelRefresh();}
}
void drawTwitch(Graphics &g,const twitch::Snapshot &s,float x,float &y,float span){
    const float cell=(span-8)/2;
    auto line=[&](Str str,bool title=false){
        text(g,str,{x,y,span,23},title?15:13,title?fg:muted,title);y+=title?28:22;
    };
    auto row=[&](Str a,Action act,Str b,Action alt){
        button(g,{x,y,cell,34},a,act,0,true);button(g,{x+cell+8,y,cell,34},b,alt);y+=42;
    };
    auto full=[&](Str title,Action act,bool primary=false){
        button(g,{x,y,span,34},title,act,0,primary);y+=42;
    };
    if(!s.login.empty()){
        box(g,{x,y+8,9,9},0xff65cb86,4);
        text(g,L"@"+s.login,{x+17,y,span-17,26},16,fg,true);y+=28;
        line(s.status);
        line(L"One account for all Gamepad Overlay sources.");
        line(L"Click Apply to save settings for this source.");y+=6;
        row(L"Preview 30s",TwTest,L"Disconnect",TwForget);
    }else if(s.requesting){
        line(s.status,true);full(L"Cancel",TwCancel);
    }else if(!s.code.empty() && secondsLeft(s)){
        line(L"Authorize your account",true);
        line(L"Approve access in your browser. If prompted,");
        line(L"enter this code at twitch.tv/activate.");
        y+=6;box(g,{x,y,span,64},dark,8);
        text(g,s.code,{x,y,span,64},27,fg,true,true);y+=70;
        unsigned left=secondsLeft(s);
        line(L"Waiting for Twitch  \u00b7  "+std::to_wstring(left/60)+L":"+(left%60<10?L"0":L"")+std::to_wstring(left%60)+L" remaining");
        y+=6;row(L"Copy code",TwCopy,L"Open browser",TwActivate);
        row(L"New code",TwRenew,L"Cancel",TwCancel);
    }else if(setupOpen){
        line(L"1   Register a Twitch app once",true);
        line(L"Sign in with two-factor authentication.");
        line(L"Choose a unique name, e.g. your channel");
        line(L"name followed by Gamepad Overlay.");
        line(L"Redirect URL   http://localhost  (click Add)");
        line(L"Category   Broadcasting Suite");
        line(L"Client type   Public");y+=6;
        full(L"Open Twitch registration",TwRegister);
        line(L"2   Copy your public Client ID",true);
        line(L"After Create, open Manage and copy Client ID.");
        line(L"Keep your client secret private.");y+=6;
        if(s.status!=L"Disconnected")line(s.status);
        if(!twNotice.empty())line(twNotice);
        row(L"Paste ID & connect",TwPaste,L"Back",TwCancel);
        if(!publicId.empty())full(L"Request new code",TwRenew);
    }else{
        line(L"Connect your Twitch channel",true);
        line(L"Allow read access to chat, follows, subscriptions");
        line(L"and channel point redemptions for live effects.");
        line(L"The overlay cannot post messages.");
        y+=6;
        if(s.status!=L"Disconnected")line(s.status);
        full(L"Connect to Twitch",TwConnect,true);
        line(L"First time? Setup takes you through registration.");
    }
    if(!s.login.empty())return;
    if(!twNotice.empty() && (!setupOpen || !s.code.empty()))line(twNotice);
    y+=10;full(L"Preview 30s without signing in",TwTest);
    line(L"Preview uses sample events on the main LCD.");
    y+=8;
}
