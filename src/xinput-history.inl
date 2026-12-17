// Read the chosen XInput slot independently of SDL enumeration and drawing.
// Keep samples only while a visible source or the preview is requesting them.
namespace native {
struct Slot {
    History history;
    Clock::time_point until{},retryAt{};
    bool connected{};
};
inline std::array<Slot,XUSER_MAX_COUNT> slots;
inline std::mutex mutex;
inline std::condition_variable wake;
inline std::thread worker;
inline bool done{},running{};

inline void run(){
    constexpr DWORD highResolution=0x00000002;
    HANDLE timer=CreateWaitableTimerExW(nullptr,nullptr,highResolution,TIMER_ALL_ACCESS);
    std::unique_lock lock(mutex);
    while(!done){
        unsigned active=0;
        auto now=Clock::now();
        for(unsigned i=0;i<slots.size();i++)if(slots[i].until>now)active|=1u<<i;
        if(!active){wake.wait(lock);continue;}
        lock.unlock();
        for(unsigned i=0;i<slots.size();i++)if(active & (1u<<i)){
            XINPUT_STATE state{};
            bool ok=XInputGetState(i,&state)==ERROR_SUCCESS;
            auto stamp=Clock::now();
            std::lock_guard guard(mutex);
            auto &s=slots[i];
            s.connected=ok;
            s.retryAt=ok?Clock::time_point{}:stamp+std::chrono::milliseconds(200);
            if(ok){
                Sample reading;
                reading.instance=0x80000000u+i;
                reading.pad=state.Gamepad;
                s.history.append(reading,stamp);
            }else{
                s.history={};
                s.until={};
            }
        }
        LARGE_INTEGER due{};
        due.QuadPart=-40000; // 4 ms, without changing Windows' global clock resolution
        if(timer && SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE))
            WaitForSingleObject(timer,16);
        else std::this_thread::sleep_for(std::chrono::milliseconds(4));
        lock.lock();
    }
    if(timer)CloseHandle(timer);
}
inline void start(){
    std::lock_guard lock(mutex);
    done=false;
    try{worker=std::thread(run);running=true;}
    catch(...){blog(LOG_WARNING,"[gamepad-overlay] Using per-frame XInput reads");}
}
inline void stop(){
    {std::lock_guard lock(mutex);done=true;running=false;}
    wake.notify_one();
    if(worker.joinable())worker.join();
    slots={};
}
inline bool latest(unsigned id,MotionBatch &out,XINPUT_STATE &state){
    if(id>=slots.size())return false;
    {
        std::lock_guard lock(mutex);
        auto &s=slots[id];
        if(running){
            auto now=Clock::now();
            if(now<s.retryAt)return false;
            bool asleep=s.until<=now;
            s.until=now+std::chrono::milliseconds(250);
            if(asleep)wake.notify_one();
            auto &h=s.history;
            if(s.connected && h.count){
                const auto &last=h.frames[(h.next+h.frames.size()-1)%h.frames.size()];
                if(now-last.stamp<std::chrono::milliseconds(12)){
                    h.read(out);
                    if(last.stamp>out.since && now-last.stamp<std::chrono::microseconds(500)){
                        state.Gamepad=last.pad;
                        return true;
                    }
                }
            }
        }
    }
    // Keep the trail's intermediate samples but place the cursor and
    // button state at the drawing worker's tick, independent of poll phase.
    if(XInputGetState(id,&state)!=ERROR_SUCCESS){out.count=0;return false;}
    out.frames[out.count++]={Clock::now(),state.Gamepad};
    return true;
}
} // namespace native
