// Inside pads110. The editor and program have independent history cursors
// and share a single listener and one pairing per Windows user.
namespace remoteInput {
using namespace padlink;
struct Status {
    bool paired{},listening{},linked{},pad{},ps{},error{};
    unsigned rtt{},loss{};
};
inline std::mutex guard;
inline std::condition_variable wake;
inline std::thread worker;
inline bool done{},initialized{};
inline uint64_t until{},generation{};
inline Key secret{};
inline Status status;
inline Sample sample;
inline History history;
inline unsigned serial=0x40000000;
inline void clear(){
    if(sample.instance)++revision;
    sample={};history={};
    status={};status.paired=secret!=Key{};
}
inline void initialize(){
    if(!initialized){secret=load(L"Receiver");initialized=true;clear();}
}
inline Key pairing(bool create){
    std::lock_guard lock(guard);
    initialize();
    if(create && secret==Key{}){
        Key k{};
        if(generate(k) && save(L"Receiver",k)){secret=k;++generation;clear();wake.notify_one();}
    }
    return secret;
}
inline bool forget(){
    std::lock_guard lock(guard);
    auto result=RegDeleteKeyValueW(HKEY_CURRENT_USER,storePath,L"Receiver");
    if(result!=ERROR_SUCCESS && result!=ERROR_FILE_NOT_FOUND)return false;
    initialized=true;secret={};++generation;clear();wake.notify_one();return true;
}
inline Status readStatus(){
    std::lock_guard lock(guard);initialize();return status;
}
inline void listen(){
    std::unique_lock lock(guard);
    while(!done){
        wake.wait(lock,[]{return done || (secret!=Key{} && nowMs()<until);});
        if(done)break;
        const auto version=generation;
        auto key=secret;
        lock.unlock();
        Socket socket;
        bool ready=socket.open(key,true);
        lock.lock();
        if(version!=generation)continue;
        if(!ready){
            status.error=true;
            wake.wait_for(lock,std::chrono::seconds(2),[&]{return done || version!=generation;});
            continue;
        }
        status.error=false;status.listening=true;
        uint64_t session=nonce(),peer=0,last=0,seq=0,challenge=0,window=0,received=0,missing=0;
        unsigned device=0;
        sockaddr_in endpoint{};
        while(!done && version==generation && nowMs()<until){
            lock.unlock();
            socket.wait();
            lock.lock();
            if(done || version!=generation)break;
            auto now=nowMs();
            if(peer && now-last>320){
                clear();status.listening=true;
                session=nonce();peer=last=seq=challenge=window=received=missing=device=0;
            }
            if(!session){session=nonce();continue;}
            for(int i=0;i<64;i++){
                sockaddr_in from{};Message m{};
                lock.unlock();
                bool ok=socket.receive(m,from);
                lock.lock();
                if(!ok || done || version!=generation)break;
                now=nowMs();
                if(!m.sender || (peer && (peer!=m.sender || !same(from,endpoint))))continue;
                if(m.kind==Hello && m.sequence && now-challenge>=75){
                    Message reply{};reply.kind=Challenge;reply.sender=m.sender;reply.receiver=session;
                    reply.sequence=m.sequence;reply.ping=challenge=now;
                    lock.unlock();socket.sendTo(from,reply);lock.lock();
                    continue;
                }
                if(m.kind!=State || m.receiver!=session || m.sequence<=seq || m.ps>1 || m.battery>5)continue;
                if(!peer){
                    if(!challenge || m.ping!=challenge)continue;
                    peer=m.sender;endpoint=from;window=now;
                }
                if(seq)missing+=m.sequence-seq-1;
                ++received;seq=m.sequence;last=now;status.linked=true;
                if(m.ping && m.ping==challenge && now>=challenge){
                    status.rtt=unsigned(std::min<uint64_t>(now-challenge,9999));
                    challenge=0;
                }
                if(now-window>=1000){
                    status.loss=unsigned(1000.*missing/(received+missing)+.5);
                    received=missing=0;window=now;
                }
                if(device!=m.device || (device && status.ps!=bool(m.ps))){
                    sample={};history={};device=m.device;
                    if(device){sample.instance=++serial;sample.key=remote;sample.ps=m.ps!=0;}
                    ++revision;
                }
                status.pad=device!=0;status.ps=m.ps!=0;
                if(device){
                    sample.battery=int(m.battery)-1;sample.pad=m.pad;
                    history.append(sample,Clock::now());
                }
            }
        }
        clear();
    }
}
inline Sample resolveRemote(MotionBatch *batch){
    std::lock_guard lock(guard);
    if(batch){
        initialize();
        if(secret!=Key{} && !done){
            bool sleeping=until<=nowMs();
            until=nowMs()+1250;
            if(!worker.joinable()){
                try{worker=std::thread(listen);}
                catch(...){status.error=true;return {};}
            }
            if(sleeping)wake.notify_one();
            if(sample.instance)history.read(*batch);
        }
    }
    return sample;
}
inline void shutdown(){
    {std::lock_guard lock(guard);done=true;}
    wake.notify_one();if(worker.joinable())worker.join();
    std::lock_guard lock(guard);
    secret={};initialized=false;done=false;until=0;clear();
}
}

