#pragma once
#include "pad-link.hpp"
#include <memory>

namespace padlink {
struct Sender {
    std::thread thread;
    std::atomic<bool> stop{};
    std::atomic<int> state{}; // -1 error, 0 searching, 1 connected, 2 no controller
    std::atomic<unsigned> rtt{};
    ~Sender(){close();}
    void close(){
        stop=true;if(thread.joinable())thread.join();
        state=0;rtt=0;
    }
    template<class Reader> bool start(Key key,sockaddr_in target,Reader read){
        close();stop=false;
        try{
            thread=std::thread([this,key,target,read]() mutable {
                Socket socket;
                const uint64_t id=nonce();
                if(!id || !socket.open(key,false)){state=-1;return;}
                sockaddr_in endpoint{};
                uint64_t helloAt=0,challenge=0,proof=0,lastAck=0,peer=0,seq=0,ping=0;
                std::unique_ptr<void,decltype(&CloseHandle)> timer(
                    CreateWaitableTimerExW(nullptr,nullptr,0x00000002,TIMER_ALL_ACCESS),CloseHandle);
                auto next=Clock::now();
                while(!stop){
                    auto now=nowMs();
                    if(peer && now-lastAck>1500){peer=0;state=0;helloAt=0;}
                    if(now>=helloAt){
                        proof=nonce();
                        Message m{};m.kind=Hello;m.sender=id;m.sequence=proof;
                        if(!proof || !socket.sendTo(peer?endpoint:target,m))state=-1;
                        else if(!peer)state=0;
                        challenge=now;helloAt=now+500;
                    }
                    for(int i=0;i<8;++i){
                        Message m{};sockaddr_in from{};
                        if(!socket.receive(m,from))break;
                        if(m.kind!=Challenge || m.sender!=id || !m.receiver || !proof ||
                           m.sequence!=proof || from.sin_port!=target.sin_port)continue;
                        if(peer && !same(endpoint,from))continue;
                        if(target.sin_addr.s_addr!=INADDR_BROADCAST && !same(target,from))continue;
                        endpoint=from;peer=m.receiver;lastAck=now;ping=m.ping;proof=0;
                        rtt=unsigned(now-challenge);
                    }
                    if(peer){
                        Message msg{};read(msg);
                        msg.kind=State;msg.sender=id;msg.receiver=peer;msg.sequence=++seq;msg.ping=ping;
                        if(!socket.sendTo(endpoint,msg))state=-1;
                        else state=msg.device?1:2;
                    }
                    // 250 Hz while linked. Keep input and socket work off both UI threads.
                    next+=std::chrono::milliseconds(peer?4:10);
                    auto at=Clock::now();
                    if(next<at)next=at+std::chrono::milliseconds(1);
                    LARGE_INTEGER due{};due.QuadPart=-std::max<int64_t>(1,std::chrono::duration_cast<std::chrono::nanoseconds>(next-at).count()/100);
                    if(timer && SetWaitableTimer(timer.get(),&due,0,nullptr,nullptr,FALSE))
                        WaitForSingleObject(timer.get(),25);
                    else std::this_thread::sleep_until(next);
                }
            });
            return true;
        }catch(...){state=-1;return false;}
    }
};
}

