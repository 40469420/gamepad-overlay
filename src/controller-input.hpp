#pragma once
#include <SDL3/SDL.h>
#include "pad-link.hpp"
#include <map>
#include <condition_variable>


// One private SDL instance for the entire module. Only the reader thread owns handles.
// Sources consume the latest snapshot and never combine two backends.
namespace pads110 {
constexpr int automatic=-1;
struct Sample {
    int key=automatic,battery=-1;
    bool ps=false;
    unsigned instance=0;
    XINPUT_GAMEPAD pad{};
    std::string name;
};
struct Handle {
    SDL_Gamepad *game=nullptr;
    SDL_Joystick *joy=nullptr;
    Sample value;
    ~Handle(){if(game)SDL_CloseGamepad(game);else if(joy)SDL_CloseJoystick(joy);}
};
inline std::mutex gate;
inline std::vector<Sample> devices;
// Preserve the path between video ticks. Each overlay has its own read cursor,
// so preview and program cannot consume one another's motion samples.
using Clock=std::chrono::steady_clock;
struct Motion {Clock::time_point stamp; XINPUT_GAMEPAD pad;};
struct MotionBatch {
    Clock::time_point since{};
    std::array<Motion,65> frames; // 64 history entries plus the current frame read
    size_t count{};
};
struct History {
    unsigned instance{};
    std::array<Motion,64> frames{};
    size_t next{},count{};
    void append(const Sample &s,Clock::time_point now){
        if(s.instance!=instance){instance=s.instance;count=next=0;}
        frames[next]={now,s.pad};
        next=(next+1)%frames.size();
        count=std::min(count+1,frames.size());
    }
    void read(MotionBatch &batch) const {
        batch.count=0;
        // Usually only a few readings were produced since the last frame.
        size_t n=0;
        while(n<count && frames[(next+frames.size()-1-n)%frames.size()].stamp>batch.since)++n;
        for(;n;--n)batch.frames[batch.count++]=frames[(next+frames.size()-n)%frames.size()];
    }
};
#include "xinput-history.inl"
inline std::vector<History> motion;
inline Clock::time_point sdlActiveUntil{}; // protected by gate
inline std::atomic<unsigned> revision{1};
inline std::atomic<bool> stopping{false};
inline std::thread reader;
inline std::map<SDL_JoystickID,Handle> opened;
// An SDL instance ID lasts until unplug. Avoid opening the same unsuitable
// generic HID on every discovery pass. Retry transient open failures later.
inline std::map<SDL_JoystickID,Clock::time_point> skipped;
inline std::vector<Handle*> order;
inline int xslot(SDL_Joystick *joy){
    const char *path=SDL_GetJoystickPath(joy);
    if(path && !strncmp(path,"XInput#",7) && path[7]>='0' && path[7]<='3' && !path[8])
        return path[7]-'0';
    return -1;
}
inline int keyFor(SDL_JoystickID id){
    auto guid=SDL_GetJoystickGUIDForID(id);
    unsigned hash=2166136261u;
    for(auto c:guid.data)hash=(hash^c)*16777619u;
    return 100+int(hash%1900000000u);
}
inline void discover(){
    for(auto it=opened.begin();it!=opened.end();){
        if(!SDL_JoystickConnected(it->second.joy))it=opened.erase(it);else ++it;
    }
    int count=0;
    SDL_JoystickID *ids=SDL_GetJoysticks(&count);
    for(auto it=skipped.begin();it!=skipped.end();){
        if(!ids || std::find(ids,ids+count,it->first)==ids+count)it=skipped.erase(it);
        else ++it;
    }
    const auto now=Clock::now();
    for(int i=0;i<count;i++){
        auto id=ids[i];if(opened.count(id))continue;
        auto skip=skipped.find(id);
        if(skip!=skipped.end()){
            if(skip->second>now && (skip->second!=Clock::time_point::max() || !SDL_IsGamepad(id)))continue;
            skipped.erase(skip);
        }
        auto type=SDL_GetJoystickTypeForID(id);
        bool mapped=SDL_IsGamepad(id);
        if(!mapped && type!=SDL_JOYSTICK_TYPE_GAMEPAD && type!=SDL_JOYSTICK_TYPE_UNKNOWN)continue;
        Handle &h=opened[id];
        if(mapped)h.game=SDL_OpenGamepad(id);
        h.joy=h.game?SDL_GetGamepadJoystick(h.game):SDL_OpenJoystick(id);
        if(!h.joy || (!h.game && (SDL_GetNumJoystickAxes(h.joy)<2 || SDL_GetNumJoystickButtons(h.joy)<4))){
            skipped[id]=h.joy?Clock::time_point::max():now+std::chrono::seconds(5);
            opened.erase(id);continue;
        }
        auto &v=h.value;
        const char *name=h.game?SDL_GetGamepadName(h.game):SDL_GetJoystickName(h.joy);
        v.name=name && *name?name:"Gamepad";
        v.instance=id;
        auto family=h.game?SDL_GetGamepadType(h.game):SDL_GAMEPAD_TYPE_UNKNOWN;
        v.ps=SDL_GetJoystickVendor(h.joy)==0x054c || family==SDL_GAMEPAD_TYPE_PS3 ||
            family==SDL_GAMEPAD_TYPE_PS4 || family==SDL_GAMEPAD_TYPE_PS5;
        int slot=xslot(h.joy);
        if(slot>=0){v.key=slot;continue;}
        int first=keyFor(id),key=first;
        for(;;++key){
            bool used=false;
            for(auto &pair:opened)if(pair.second.value.key==key){used=true;break;}
            if(!used)break;
        }
        v.key=key;
        if(key!=first)v.name+=" #"+std::to_string(1+key-first);
        if(!h.game)v.name+=" (generic)";
    }
    SDL_free(ids);
    order.clear();
    for(auto &pair:opened)order.push_back(&pair.second);
    std::stable_sort(order.begin(),order.end(),[](Handle *a,Handle *b){
        return std::min(a->value.key,4)<std::min(b->value.key,4);
    });
}
inline void sample(Handle &h,bool battery){
    auto &v=h.value;auto &p=v.pad;p={};
    auto axis=[&](int i)->int{
        return h.game?SDL_GetGamepadAxis(h.game,SDL_GamepadAxis(i)):
            (i<SDL_GetNumJoystickAxes(h.joy)?SDL_GetJoystickAxis(h.joy,i):0);
    };
    auto invert=[](int n){return SHORT(std::clamp(-n,-32768,32767));};
    p.sThumbLX=SHORT(axis(0));p.sThumbLY=invert(axis(1));
    p.sThumbRX=SHORT(axis(2));p.sThumbRY=invert(axis(3));
    auto trigger=[](int n){return BYTE((std::max(n,0)*255+16383)/32767);};
    p.bLeftTrigger=trigger(axis(4));p.bRightTrigger=trigger(axis(5));
    constexpr WORD bits[]={XINPUT_GAMEPAD_A,XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_X,XINPUT_GAMEPAD_Y,
        XINPUT_GAMEPAD_BACK,0,XINPUT_GAMEPAD_START,XINPUT_GAMEPAD_LEFT_THUMB,XINPUT_GAMEPAD_RIGHT_THUMB,
        XINPUT_GAMEPAD_LEFT_SHOULDER,XINPUT_GAMEPAD_RIGHT_SHOULDER,XINPUT_GAMEPAD_DPAD_UP,
        XINPUT_GAMEPAD_DPAD_DOWN,XINPUT_GAMEPAD_DPAD_LEFT,XINPUT_GAMEPAD_DPAD_RIGHT};
    constexpr int raw[]={0,1,2,3,9,10,4,6,7,8,11,12,13,14};
    if(h.game){
        for(int i=0;i<int(std::size(bits));i++)if(bits[i] && SDL_GetGamepadButton(h.game,SDL_GamepadButton(i)))p.wButtons|=bits[i];
    }else{
        for(int i=0;i<std::min(14,SDL_GetNumJoystickButtons(h.joy));i++)
            if(SDL_GetJoystickButton(h.joy,i))p.wButtons|=bits[raw[i]];
        const int hat=SDL_GetNumJoystickHats(h.joy)?SDL_GetJoystickHat(h.joy,0):0;
        if(hat&SDL_HAT_UP)p.wButtons|=XINPUT_GAMEPAD_DPAD_UP;
        if(hat&SDL_HAT_DOWN)p.wButtons|=XINPUT_GAMEPAD_DPAD_DOWN;
        if(hat&SDL_HAT_LEFT)p.wButtons|=XINPUT_GAMEPAD_DPAD_LEFT;
        if(hat&SDL_HAT_RIGHT)p.wButtons|=XINPUT_GAMEPAD_DPAD_RIGHT;
    }
    if(battery){
        int level=-1;auto power=SDL_GetJoystickPowerInfo(h.joy,&level);
        v.battery=power==SDL_POWERSTATE_NO_BATTERY?4:level<0?-1:level<5?0:level<25?1:level<70?2:3;
    }
}
inline void collect(bool scan,bool battery){
    SDL_UpdateJoysticks();
    if(scan)discover();
    for(auto &entry:opened)sample(entry.second,battery||scan);
    std::lock_guard lock(gate);
    bool changed=devices.size()!=opened.size();
    devices.resize(opened.size());
    motion.resize(opened.size());
    const auto now=Clock::now();
    size_t i=0;
    for(auto *entry:order){
        auto &src=entry->value;
        motion[i].append(src,now);
        auto &dest=devices[i++];
        if(dest.instance!=src.instance){dest=src;changed=true;}
        else {dest.pad=src.pad;dest.battery=src.battery;}
    }
    if(changed)++revision;
}
inline void configurePolling(){
    // We poll a private, statically linked SDL instance. SDL 3.2's group
    // switches omit completion events, which otherwise fill the unread queue.
    SDL_SetGamepadEventsEnabled(false);
    SDL_SetJoystickEventsEnabled(false);
    SDL_SetEventEnabled(SDL_EVENT_GAMEPAD_UPDATE_COMPLETE,false);
    SDL_SetEventEnabled(SDL_EVENT_JOYSTICK_UPDATE_COMPLETE,false);
    SDL_SetEventEnabled(SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED,false);
}
inline void run(){
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    SDL_SetHint(SDL_HINT_JOYSTICK_ENHANCED_REPORTS,"0");
    if(!SDL_InitSubSystem(SDL_INIT_GAMEPAD)){blog(LOG_WARNING,"[Gamepad Overlay] Using XInput fallback");return;}
    configurePolling();
    try{
        auto scanAt=Clock::now();
        std::unique_ptr<void,decltype(&CloseHandle)> timer(
            CreateWaitableTimerExW(nullptr,nullptr,0x00000002,TIMER_ALL_ACCESS),CloseHandle);
        while(!stopping){
            auto now=Clock::now();
            const bool scan=now>=scanAt;
            collect(scan,false);
            if(scan)scanAt=now+std::chrono::milliseconds(240);
            bool active;
            {std::lock_guard lock(gate);active=now<sdlActiveUntil;}
            // Native slots already have a sampler. Only poll SDL at high
            // resolution when an SDL-only device is on a visible overlay.
            if(!active || opened.empty()){
                std::this_thread::sleep_for(std::chrono::milliseconds(opened.empty()?200:8));
                if(opened.empty())scanAt=now;
                continue;
            }
            LARGE_INTEGER due{};due.QuadPart=-40000;
            if(timer && SetWaitableTimer(timer.get(),&due,0,nullptr,nullptr,FALSE))
                WaitForSingleObject(timer.get(),16);
            else std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    }catch(...){blog(LOG_WARNING,"[Gamepad Overlay] Controller reader stopped");}
    order.clear();opened.clear();skipped.clear();
    {std::lock_guard lock(gate);devices.clear();motion.clear();++revision;}
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}
inline void start(){native::start();stopping=false;try{reader=std::thread(run);}catch(...){blog(LOG_WARNING,"[Gamepad Overlay] Using XInput fallback");}}
inline void stop(){stopping=true;native::stop();if(reader.joinable())reader.join();}
#ifndef GAMEPAD_SENDER
#include "lan-receiver.inl"
#endif
inline Sample resolve(int key,MotionBatch *batch=nullptr){
#ifndef GAMEPAD_SENDER
    if(key==padlink::remote)return remoteInput::resolveRemote(batch);
#endif
    Sample result;
    if(key>=0 && key<4){result.key=key;return result;}
    std::lock_guard lock(gate);
    for(const auto &d:devices)if(key==automatic || key==d.key){
        result.key=d.key;result.instance=d.instance;result.ps=d.ps;
        result.pad=d.pad;result.battery=d.battery;
        if(batch && d.key>=XUSER_MAX_COUNT && motion.size()==devices.size()){
            sdlActiveUntil=Clock::now()+std::chrono::milliseconds(250);
            motion[&d-devices.data()].read(*batch);
        }
        return result;
    }
    result.key=key;
    return result;
}
#ifndef GAMEPAD_SENDER
inline bool isPS(obs_data_t *v){
    auto layout=obs_data_get_int(v,"layout");
    return layout==1 || (layout==2 && resolve(int(obs_data_get_int(v,"slot"))).ps);
}
inline void populate(obs_property_t *p,int selected){
    obs_property_list_clear(p);
    auto add=[&](std::string s,int key){obs_property_list_add_int(p,s.c_str(),key);};
    bool found=false;
    bool listed[4]{};
    {
        std::lock_guard lock(gate);
        add(devices.empty()?"Auto detect":"Auto: "+devices.front().name,automatic);
        for(auto &d:devices){add(d.name,d.key);found|=d.key==selected;if(d.key>=0&&d.key<4)listed[d.key]=true;}
    }
    add("Gaming PC over LAN",padlink::remote);
    if(selected>=100 && !found)add("Selected controller (offline)",selected);
    for(int i=0;i<4;i++)if(!listed[i])add("XInput slot "+std::to_string(i)+" (fallback)",i);
}
#endif
}

