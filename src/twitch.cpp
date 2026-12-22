#include "twitch.hpp"
#include <windows.h>
#include <wincred.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Headers.h>
#include <winrt/Windows.Web.Http.Filters.h>
#include <winrt/Windows.Networking.Sockets.h>
#include <winrt/Windows.Storage.Streams.h>
#include <thread>
#include <memory>
#include <deque>
#include <map>
#include <condition_variable>
#include <mutex>
#include <atomic>
#include <chrono>
#include <algorithm>
#include <ctime>
#include <cstdio>

namespace twitch {
namespace {
using namespace winrt;
using namespace Windows::Data::Json;
using namespace Windows::Web::Http;
using namespace Windows::Networking::Sockets;
using namespace std::chrono_literals;
using W=std::wstring;
std::mutex guard;
Snapshot state;
std::thread worker;
std::atomic<int> users{},generation{};
std::atomic<bool> closing{};
W requested;
constexpr wchar_t vault[]=L"GamepadOverlay/Twitch";
thread_local int runningGeneration{};
void status(W s){
    std::lock_guard lock(guard);
    if(runningGeneration!=generation)return;
    state.status=std::move(s);
    state.requesting=false;state.code.clear();state.activation.clear();state.expires=0;
}
bool current(int g){return !closing && generation==g;}
bool wait(int g,int seconds){
    for(int i=0;i<seconds*10 && current(g);++i)std::this_thread::sleep_for(100ms);
    return current(g);
}
W str(JsonObject const &obj,const wchar_t *key){return W(obj.GetNamedString(key,L""));}
W encode(W const &s){return W(Windows::Foundation::Uri::EscapeComponent(s));}
struct Response{int code; JsonObject body;};
template<class Op> auto finish(Op op){
    if(op.wait_for(6s)==Windows::Foundation::AsyncStatus::Started){op.Cancel();throw 1;}
    return op.GetResults();
}
Response request(W url,W body={},W id={},W token={}){
    Filters::HttpBaseProtocolFilter filter;
    filter.AllowAutoRedirect(false);
    filter.AllowUI(false);
    filter.CacheControl().ReadBehavior(Filters::HttpCacheReadBehavior::MostRecent);
    HttpClient http(filter);
    HttpRequestMessage msg(body.empty()?HttpMethod::Get():HttpMethod::Post(),Windows::Foundation::Uri(url));
    if(!token.empty()){
        msg.Headers().TryAppendWithoutValidation(L"Authorization",L"Bearer "+token);
        msg.Headers().TryAppendWithoutValidation(L"Client-Id",id);
    }
    if(!body.empty())msg.Content(HttpStringContent(body,Windows::Storage::Streams::UnicodeEncoding::Utf8,
        id.empty()?L"application/x-www-form-urlencoded":L"application/json"));
    auto result=finish(http.SendRequestAsync(msg));
    auto raw=finish(result.Content().ReadAsStringAsync());
    JsonObject obj;
    if(!raw.empty() && !JsonObject::TryParse(raw,obj))throw 1;
    return {int(result.StatusCode()),obj};
}
constexpr wchar_t readScopes[]=L"&scopes=moderator%3Aread%3Afollowers%20channel%3Aread%3Asubscriptions%20channel%3Aread%3Aredemptions%20user%3Aread%3Achat%20bits%3Aread";
struct Auth {
    W id,token,refresh,uid,login;
    bool bitsAllowed{};
    bool load(){
        PCREDENTIALW c=nullptr;
        if(!CredReadW(vault,CRED_TYPE_GENERIC,0,&c))return false;
        id=c->UserName;
        W saved(reinterpret_cast<wchar_t*>(c->CredentialBlob),c->CredentialBlobSize/2);
        CredFree(c);
        auto sep=saved.find(L'\n');
        if(sep==W::npos)return false;
        token=saved.substr(0,sep);refresh=saved.substr(sep+1);
        return true;
    }
    bool save(JsonObject obj){
        token=str(obj,L"access_token");refresh=str(obj,L"refresh_token");
        if(token.empty()||refresh.empty())return false;
        W blob=token+L"\n"+refresh;
        CREDENTIALW c{};c.Type=CRED_TYPE_GENERIC;c.TargetName=const_cast<wchar_t*>(vault);
        c.UserName=id.data();c.Persist=CRED_PERSIST_LOCAL_MACHINE;
        c.CredentialBlob=reinterpret_cast<BYTE*>(blob.data());c.CredentialBlobSize=DWORD(blob.size()*2);
        if(!CredWriteW(&c,0))throw 1;
        return true;
    }
    bool authorize(int g){
        if(!current(g))return false;
        auto r=request(L"https://id.twitch.tv/oauth2/device",L"client_id="+id+readScopes);
        if(r.code!=200){status(r.code==429?L"Too many attempts. Wait a minute.":L"Check the Client ID and Public app type.");return false;}
        auto code=str(r.body,L"device_code");
        int interval=std::max(5,int(r.body.GetNamedNumber(L"interval",5)));
        auto user=str(r.body,L"user_code");
        auto until=GetTickCount64()+uint64_t(r.body.GetNamedNumber(L"expires_in",600))*1000;
        if(code.empty() || user.empty() || user.size()>20 || user.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-")!=W::npos)throw 1;
        {
            std::lock_guard lock(guard);
            if(!current(g))return false;
            state.code=user;state.expires=until;state.requesting=false;
            state.status=L"Waiting for Twitch";
            state.activation=L"https://www.twitch.tv/activate?public=true&device-code="+user;
        }
        while(current(g)&&GetTickCount64()<until && wait(g,interval)){
            if(GetTickCount64()>=until)break;
            auto t=request(L"https://id.twitch.tv/oauth2/token",L"client_id="+id+L"&device_code="+encode(code)+
                readScopes+L"&grant_type=urn:ietf:params:oauth:grant-type:device_code");
            if(t.code==200){
                std::lock_guard lock(guard);
                if(!current(g))return false;
                if(!save(t.body))throw 1;
                state={};state.requesting=true;state.status=L"Checking account...";
                return true;
            }
            auto why=str(t.body,L"message");
            if(why==L"access_denied"){status(L"Access declined. Try again when ready.");return false;}
            if(why==L"slow_down")interval+=5;
            else if(why!=L"authorization_pending")break;
        }
        status(L"Code expired or declined. Connect again.");return false;
    }
    bool validate(){
        auto r=request(L"https://id.twitch.tv/oauth2/validate",{},id,token);
        if(r.code==401 || (r.code==200 && r.body.GetNamedNumber(L"expires_in",7200)<180)){
            auto t=request(L"https://id.twitch.tv/oauth2/token",L"grant_type=refresh_token&client_id="+id+L"&refresh_token="+encode(refresh));
            if(t.code==400||t.code==401)return false;
            if(t.code!=200 || !save(t.body))throw 1;
            r=request(L"https://id.twitch.tv/oauth2/validate",{},id,token);
        }
        if(r.code==401)return false;
        if(r.code!=200)throw 1;
        uid=str(r.body,L"user_id");login=str(r.body,L"login");
        bitsAllowed=false;
        if(r.body.HasKey(L"scopes") && r.body.GetNamedValue(L"scopes").ValueType()==JsonValueType::Array)
            for(auto scope:r.body.GetNamedArray(L"scopes"))bitsAllowed|=scope.GetString()==L"bits:read";
        return !uid.empty() && str(r.body,L"client_id")==id;
    }
};
void stream(Auth const &a){
    auto r=request(L"https://api.twitch.tv/helix/streams?user_id="+a.uid,{},a.id,a.token);
    if(r.code!=200)throw 1;
    auto data=r.body.GetNamedArray(L"data");
    int viewers=-1;uint64_t started=0;
    if(data.Size()){
        auto row=data.GetObjectAt(0);
        viewers=int(row.GetNamedNumber(L"viewer_count"));
        std::tm t{};
        if(swscanf_s(str(row,L"started_at").c_str(),L"%d-%d-%dT%d:%d:%d",&t.tm_year,&t.tm_mon,&t.tm_mday,&t.tm_hour,&t.tm_min,&t.tm_sec)==6){
            t.tm_year-=1900;--t.tm_mon;started=_mkgmtime(&t);
        }
    }
    std::lock_guard lock(guard);state.viewers=viewers;state.started=started;state.poll=GetTickCount64();
}
#include "emotes.inl"
// Multiple sources consume the same bounded history independently. Session
// totals include bursts even if several events arrive between video ticks.
void record(Reaction kind,uint64_t now,unsigned amount=1,W reward={},W input={}){
    static uint64_t serial=0;
    if(state.recent.size()==32)state.recent.erase(state.recent.begin());
    state.recent.push_back({++serial,now,kind,amount,std::move(reward),std::move(input)});
    state.totals[kind]+=kind==Bits?amount:1;
}
void event(JsonObject payload){
    auto kind=str(payload.GetNamedObject(L"subscription"),L"type");
    auto e=payload.GetNamedObject(L"event");
    auto now=GetTickCount64();
    std::lock_guard lock(guard);
    if(kind==L"channel.follow"){state.follower=str(e,L"user_name");state.followAt=now;}
    if(kind==L"channel.subscribe"){
        state.subscriber=str(e,L"user_name");state.subAt=now;record(Subscription,now);
    }
    if(kind==L"channel.raid" || kind==L"channel.bits.use"){
        const bool raid=kind==L"channel.raid";
        const double amount=e.GetNamedNumber(raid?L"viewers":L"bits",0);
        if(amount>=1 && amount<=4294967295.)record(raid?Raid:Bits,now,unsigned(amount));
    }
    if(kind==L"channel.channel_points_custom_reward_redemption.add"){
        record(Redemption,now,1,str(e.GetNamedObject(L"reward"),L"title"),str(e,L"user_input").substr(0,8));
    }
    if(kind==L"channel.chat.clear")state.chat.clear();
    if(kind==L"channel.chat.message_delete" || kind==L"channel.chat.clear_user_messages"){
        bool single=kind==L"channel.chat.message_delete";
        auto target=str(e,single?L"message_id":L"target_user_id");
        state.chat.erase(std::remove_if(state.chat.begin(),state.chat.end(),
            [&](const auto &m){return (single?m->id:m->uid)==target;}),state.chat.end());
    }
    if(kind==L"channel.chat.message"){
        auto body=e.GetNamedObject(L"message");
        auto cmd=str(body,L"text");
        auto m=std::make_shared<Message>();
        m->time=now;m->id=str(e,L"message_id");m->uid=str(e,L"chatter_user_id");
        m->name=str(e,L"chatter_user_name");m->login=str(e,L"chatter_user_login");
        m->text=cmd;m->color=str(e,L"color");
        if(body.HasKey(L"fragments")){
            auto fragments=body.GetNamedArray(L"fragments");
            for(unsigned i=0;i<fragments.Size();++i){
                auto f=fragments.GetObjectAt(i);
                W id;
                if(str(f,L"type")==L"emote" && f.GetNamedValue(L"emote").ValueType()==JsonValueType::Object)
                    id=str(f.GetNamedObject(L"emote"),L"id");
                m->parts.push_back({str(f,L"text"),id});
            }
        }
        if(m->parts.empty())m->parts.push_back({cmd,{}});
        if(!cmd.empty() && !m->name.empty()){
            if(state.chat.size()>=32)state.chat.erase(state.chat.begin());
            state.chat.push_back(m);
        }
        if(cmd==L"!pulse"||cmd==L"!rainbow"||cmd==L"!ice"){state.command=cmd;state.chatAt=now;}
    }
}

struct Inbox{
    std::mutex mutex;
    bool closed{};
    std::deque<hstring> messages;
};
struct Link{
    MessageWebSocket socket;
    std::shared_ptr<Inbox> inbox=std::make_shared<Inbox>();
    explicit Link(W url){
        socket.MessageReceived([q=inbox](auto const&,MessageWebSocketMessageReceivedEventArgs const& args){
            try{
                auto r=args.GetDataReader();auto n=r.UnconsumedBufferLength();
                if(n>131072)return;
                auto msg=r.ReadString(n);
                std::lock_guard lock(q->mutex);
                if(q->messages.size()<512)q->messages.push_back(msg);
            }catch(...){}
        });
        socket.Closed([q=inbox](auto const&,auto const&){std::lock_guard lock(q->mutex);q->closed=true;});
        finish(socket.ConnectAsync(Windows::Foundation::Uri(url)));
    }
    ~Link(){try{socket.Close();}catch(...){}}
    hstring next(){
        std::lock_guard lock(inbox->mutex);
        if(inbox->messages.empty()){if(inbox->closed)throw 1;return {};}
        auto s=inbox->messages.front();inbox->messages.pop_front();return s;
    }
};
W subscriptionBody(const W &kind,const W &uid,const W &sid){
    W field=kind==L"channel.raid"?L"to_broadcaster_user_id":L"broadcaster_user_id";
    W extra;
    if(kind==L"channel.follow")extra=L",\"moderator_user_id\":\""+uid+L"\"";
    if(kind.rfind(L"channel.chat.",0)==0)extra=L",\"user_id\":\""+uid+L"\"";
    return L"{\"type\":\""+kind+L"\",\"version\":\""+(kind==L"channel.follow"?L"2":L"1")+
        L"\",\"condition\":{\""+field+L"\":\""+uid+L"\""+extra+
        L"},\"transport\":{\"method\":\"websocket\",\"session_id\":\""+sid+L"\"}}";
}
void listen(int g,Auth &a){
    status(L"Connecting to Twitch...");
    auto ws=std::make_unique<Link>(L"wss://eventsub.wss.twitch.tv/ws");
    std::unique_ptr<Link> old;
    auto deadline=GetTickCount64()+20000,check=GetTickCount64()+3300000,nextPoll=0ULL;
    int missing=0;
    std::deque<W> seen;
    while(current(g)&&users>0){
        auto now=GetTickCount64();
        if(now>deadline)throw 1;
        if(now>=check){
            auto prior=a.token;
            if(!a.validate()||prior!=a.token)return;
            check=now+3300000;
        }
        if(nextPoll && now>=nextPoll){stream(a);nextPoll=now+30000;}
        auto raw=ws->next();
        if(raw.empty()){std::this_thread::sleep_for(75ms);continue;}
        auto obj=JsonObject::Parse(raw);
        auto meta=obj.GetNamedObject(L"metadata"),payload=obj.GetNamedObject(L"payload");
        auto type=str(meta,L"message_type");
        deadline=GetTickCount64()+35000;
        if(type==L"session_welcome"){
            if(old){old.reset();continue;}
            W sid=str(payload.GetNamedObject(L"session"),L"id");
            for(W kind:{L"channel.follow",L"channel.subscribe",L"channel.raid",L"channel.bits.use",L"channel.channel_points_custom_reward_redemption.add",L"channel.chat.message",L"channel.chat.message_delete",L"channel.chat.clear",L"channel.chat.clear_user_messages"}){
                if(!current(g)||!users)return;
                if(kind==L"channel.bits.use" && !a.bitsAllowed)continue;
                auto body=subscriptionBody(kind,a.uid,sid);
                auto r=request(L"https://api.twitch.tv/helix/eventsub/subscriptions",body,a.id,a.token);
                if(r.code!=202)++missing;
            }
            W summary=missing?std::to_wstring(missing)+L" event types unavailable":L"Listening for events";
            if(!a.bitsAllowed)summary+=L" · Reconnect for Bits";
            status(summary);
            {std::lock_guard lock(guard);if(current(g))state.live=true;}
            nextPoll=1;
        }else if(type==L"session_reconnect"){
            W url=str(payload.GetNamedObject(L"session"),L"reconnect_url");
            auto uri=Windows::Foundation::Uri(url);
            if(uri.SchemeName()!=L"wss"||uri.Host()!=L"eventsub.wss.twitch.tv")throw 1;
            old=std::move(ws);ws=std::make_unique<Link>(url);
        }else if(type==L"notification"){
            auto id=str(meta,L"message_id");
            if(std::find(seen.begin(),seen.end(),id)!=seen.end())continue;
            seen.push_back(id);if(seen.size()>256)seen.pop_front();
            event(payload);
        }else if(type==L"revocation")status(L"Twitch access changed. Reconnect.");
    }
}

void run(){
    init_apartment();
    int previous=-1;
    while(!closing){
        const int g=generation;
        runningGeneration=g;
        Auth a;
        W input;
        {
            std::lock_guard lock(guard);
            if(!current(g))continue;
            if(previous!=g){previous=g;input=requested;}
        }
        if(input==L"-"){
            if(CredDeleteW(vault,CRED_TYPE_GENERIC,0)||GetLastError()==ERROR_NOT_FOUND)
                status(L"Disconnected");
            else status(L"Could not clear saved sign-in");
            while(current(g))wait(g,1);
            continue;
        }
        if(!input.empty()){
            a.id=input;
            try{
                if(!a.authorize(g)){while(current(g))wait(g,1);continue;}
            }catch(...){
                status(L"Sign-in failed. Check network and retry.");
                while(current(g))wait(g,1);
                continue;
            }
        }
        try{
            if(!current(g))continue;
            if(!a.load()){
                status(L"Disconnected");
                while(current(g))wait(g,1);
                continue;
            }
            if(!a.validate()){
                {std::lock_guard lock(guard);if(current(g))state={};}
                status(L"Session expired. Connect again.");
                while(current(g))wait(g,1);
                continue;
            }
            {
                std::lock_guard lock(guard);
                if(!current(g))continue;
                state.login=a.login;state.requesting=false;state.live=false;
                state.status=L"Signed in";
            }
            if(!users){
                for(int i=0;i<3300 && !users && current(g);++i)wait(g,1);
                continue;
            }
            listen(g,a);
        }catch(...){
            {std::lock_guard lock(guard);if(current(g))state.live=false;}
            status(L"Twitch unavailable. Retrying in 12s.");
            wait(g,12);
        }
    }
    uninit_apartment();
}
void ensure(){if(!worker.joinable())worker=std::thread([]{try{run();}catch(...){status(L"Twitch unavailable");}});}
}
Snapshot read(){std::lock_guard lock(guard);return state;}
#ifdef GAMEPAD_STREAM_TEST
// Test the production parser and WebSocket subscription conditions offline.
bool testEvents(){
    init_apartment();
    auto raid=JsonObject::Parse(subscriptionBody(L"channel.raid",L"123",L"demo")).GetNamedObject(L"condition");
    auto bits=JsonObject::Parse(subscriptionBody(L"channel.bits.use",L"123",L"demo")).GetNamedObject(L"condition");
    if(raid.HasKey(L"broadcaster_user_id") || str(raid,L"to_broadcaster_user_id")!=L"123" ||
       str(bits,L"broadcaster_user_id")!=L"123")return false;
    for(auto payload:{
        LR"({"subscription":{"type":"channel.subscribe"},"event":{"user_name":"Alice"}})",
        LR"({"subscription":{"type":"channel.raid"},"event":{"viewers":42}})",
        LR"({"subscription":{"type":"channel.bits.use"},"event":{"bits":500}})",
        LR"({"subscription":{"type":"channel.channel_points_custom_reward_redemption.add"},"event":{"user_input":"#1de0B2","reward":{"title":"Controller glow"}}})"
    })event(JsonObject::Parse(payload));
    return true;
}
#endif
ImageBytes emote(const std::wstring &id){return fetchEmote(id);}
unsigned imageRevision(){return revision.load();}
void restore(){std::lock_guard lock(guard);ensure();}
void connect(std::string id){
    std::lock_guard lock(guard);
    if(id.size()<8 || id.size()>64 || id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos){
        state.status=L"Copy the public Client ID and retry.";return;
    }
    requested=W(id.begin(),id.end());++generation;state={};state.requesting=true;
    state.status=L"Requesting code...";ensure();
}
void cancel(){
    std::lock_guard lock(guard);
    requested.clear();++generation;state={};
}
void disconnect(){
    std::lock_guard lock(guard);requested=L"-";++generation;state={};state.status=L"Disconnecting...";ensure();
}
void watch(bool active){if(active){++users;restore();}else --users;}
void stop(){closing=true;imageWake.notify_all();if(worker.joinable())worker.join();
    if(imageWorker.joinable())imageWorker.join();}
}
