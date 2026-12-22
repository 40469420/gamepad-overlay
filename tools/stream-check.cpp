// Offline EventSub fixtures and synthetic controller inputs only.
#include <obs-module.h>
#include <string>
#include <cstdio>
#undef obs_module_file
#define obs_module_file(x) bstrdup((std::string("data/obs-plugins/gamepad-overlay/")+(x)).c_str())
#include "../src/plugin.cpp"
void start_update_check(){}
void stop_update_check(){}
bool has_overlay_update(){return false;}
void open_overlay_release(){}
namespace twitch {bool testEvents();}
namespace {
void check(bool ok,const char *what){if(!ok){fprintf(stderr,"FAIL %s\n",what);exit(1);}}
void reactions(){
    check(twitch::testEvents(),"EventSub request conditions");
    auto snapshot=twitch::read();
    check(snapshot.recent.size()==4 && snapshot.subscriber==L"Alice" &&
        snapshot.totals==std::array<uint64_t,4>{1,1,500,1},"four EventSub payloads");
    StreamOptions opt;
    opt.enabled=opt.points=opt.chat=true;opt.duration=5;opt.rewardCooldown=10;
    opt.reward=L"Controller glow";opt.minBits=500;opt.minRaid=42;
    for(int i=0;i<4;++i)opt.reactions[i]=i+1;
    for(int i=0;i<4;++i){
        StreamView view;twitch::Snapshot d;
        auto trigger=snapshot.recent[i];
        trigger.time=50000;
        d.recent={trigger};
        streamReactions(view,opt,d,50000);
        check(view.effect==i+1 && view.origin==i,"event mapping");
        d.chatAt=50100;d.command=L"!ice";
        streamReactions(view,opt,d,50100);
        check(view.effect==i+1,"preserve paid reaction");
        streamReactions(view,opt,d,55000);
        check(!view.effect,"expiry and no replay");
        view.serial=0;streamReactions(view,opt,d,55001);
        check(!view.effect,"stale event");
    }
    {
        StreamView takeover;
        auto options=opt;options.reactions[3]=5;
        twitch::Snapshot event;event.recent={snapshot.recent.back()};
        event.recent.front().time=51000;
        streamReactions(takeover,options,event,51000);
        check(takeover.effect==5 && takeover.takeover.GetValue()==0xff1de0b2,"viewer color from EventSub");
        check(rewardColor(L"#12345Z",Color(255,1,2,3)).GetValue()==0xff010203,"invalid color fallback");
        streamReactions(takeover,options,event,56000);
        check(!takeover.effect,"restore base after takeover");
    }
    auto filtered=snapshot;
    filtered.recent.erase(filtered.recent.begin());
    for(auto &item:filtered.recent){item.time=60000;--item.amount;item.reward=L"Other";}
    StreamView v;streamReactions(v,opt,filtered,60000);check(!v.effect,"thresholds and exact title");
    auto reward=snapshot.recent.back();reward.serial=6;reward.time=70000;
    filtered.recent={reward};streamReactions(v,opt,filtered,70000);
    check(v.effect==4,"matching reward");
    filtered.recent[0].serial++;filtered.recent[0].time=76000;
    streamReactions(v,opt,filtered,76000);check(!v.effect,"reward cooldown");
    StreamView burst;
    auto batch=snapshot;
    for(auto &item:batch.recent)item.time=80000;
    auto bits=batch.recent[2];
    for(int i=5;i<=15;++i){bits.serial=i;batch.recent.push_back(bits);}
    streamReactions(burst,opt,batch,80000);
    check(burst.effect==1 && burst.waiting.size()==3,"burst coalescing");
    streamReactions(burst,opt,batch,80125);
    check(burst.effect==1 && burst.waiting.size()==3,"duplicate delivery");
    streamReactions(burst,opt,batch,85000);
    check(burst.effect==2 && burst.waiting.size()==2,"queued raid");
    streamReactions(burst,opt,batch,90000);
    check(burst.effect==3 && burst.waiting.size()==1,"queued Bits");
    streamReactions(burst,opt,batch,96000);
    check(!burst.effect && burst.waiting.empty(),"stale queue cleared");
    StreamView busy;
    opt.priority[twitch::Raid]=2;
    auto sub=snapshot.recent[0],raid=snapshot.recent[1];
    sub.time=100000;sub.serial=1;batch.recent={sub};
    streamReactions(busy,opt,batch,100000);
    for(int i=2;i<=10;++i){sub.serial=i;batch.recent.push_back(sub);}
    raid.serial=11;raid.time=100100;batch.recent.push_back(raid);
    streamReactions(busy,opt,batch,100100);
    check(busy.origin==twitch::Subscription && busy.waiting.size()==8,"priority never interrupts active effect");
    check(busy.waiting[6].serial==8 && busy.waiting[7].serial==11,"full queue keeps older ties");
    streamReactions(busy,opt,batch,105000);
    check(busy.origin==twitch::Raid && busy.waiting.front().serial==2,"priority raid next");
    streamReactions(busy,opt,batch,110000);
    check(busy.origin==twitch::Subscription && busy.waiting.front().serial==3,"FIFO resumes");
    StreamView delayed;
    batch.recent={raid};batch.chatAt=0;
    streamReactions(delayed,opt,batch,raid.time-1);
    check(!delayed.serial && !delayed.effect,"future event deferred");
    streamReactions(delayed,opt,batch,raid.time+125);
    check(delayed.effect==2 && delayed.serial==raid.serial,"event on poll boundary played");
    batch.recent.clear();batch.chatAt=200001;batch.command=L"!ice";
    streamReactions(delayed,opt,batch,200000);
    streamReactions(delayed,opt,batch,200125);
    check(delayed.effect==3 && delayed.origin==-1,"chat on poll boundary played");
}
void widgets(bool ps){
    auto instance=std::make_unique<Overlay>();auto &o=*instance;
    o.previewOnly=true;
    auto &dev=pads110::devices[0];dev.ps=ps;dev.pad={};
    auto draft=customizer::copy();auto *s=draft.get();
    auto flag=[&](auto key,bool value){obs_data_set_bool(s,key,value);};
    auto num=[&](auto key,int value){obs_data_set_int(s,key,value);};
    num("slot",-1);num("layout",ps);num("lcd_mode",history_mode);
    flag("panel_boot",false);flag("lcd_enabled",true);num("panel_saver",0);num("lcd_transition",0);
    flag("tw_counter",true);num("tw_counter_source",2);num("tw_counter_start",7);
    obs_data_set_string(s,"tw_counter_label","PRESSES");
    update(&o,s);
    check(!o.settings.stream.enabled && !o.settings.stream.reacts() &&
          o.settings.stream.reactions[3]==4,"legacy defaults");
    auto step=[&](WORD buttons){dev.pad.wButtons=buttons;o.stream.next=0;advance_overlay(o,.02f);};
    step(0);step(XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_A);step(XINPUT_GAMEPAD_X);step(0);
    check(o.stream.value==L"9" && o.stream.title==L"PRESSES","simultaneous edges and held buttons");
    o.counterAdds=2;step(0);check(o.stream.value==L"11","hotkey increments");
    o.resetCount=true;step(0);check(o.stream.value==L"7","reset to start");
    paint_frame(o);auto image=o.pixels;
    flag("tw_clock",true);flag("tw_counter",false);num("tw_clock_style",3);update(&o,s);step(0);
    check(o.stream.card==5 && o.stream.value.size()==11,"offline clock");
    paint_frame(o);check(image!=o.pixels,"different LCD pixels");
    flag("tw_custom",true);flag("tw_clock",false);update(&o,s);step(0);
    check(o.stream.card==4 && o.stream.value==L"Thanks for watching","message without login");
    flag("tw_clock",true);update(&o,s);
    advanceStream(o,80001,{});int first=o.stream.card;
    o.skipCards=1;advanceStream(o,80125,{});
    check(o.stream.card!=first,"skip LCD card");
    flag("tw_clock",false);o.counterAdds=55;
    auto shared=customizer::shareablePreset(s);
    check(!obs_data_has_user_value(shared.get(),"tw_counter_label") &&
        !obs_data_has_user_value(shared.get(),"tw_counter_start"),"shareable settings");
    flag("tw_on",true);flag("tw_custom",false);flag("tw_counter",true);flag("tw_alerts",false);
    num("tw_counter_source",5);num("tw_fx_bits",2);update(&o,s);
    auto events=twitch::read();
    for(auto &e:events.recent)e.time=100000;
    advanceStream(o,100000,events);check(o.stream.effect==2 && o.stream.value==L"507","Bits and counter");
    paint_frame(o);image=o.pixels;
    advanceStream(o,107000,events);paint_frame(o);
    check(!o.stream.effect && image!=o.pixels,"shell returns to original");
    o.muteReactions=true;
    for(auto &e:events.recent){e.serial+=100;e.time=108000;}
    advanceStream(o,108000,events);
    o.muteReactions=false;advanceStream(o,108125,events);
    check(!o.stream.effect && o.stream.waiting.empty(),"no replay of muted reactions");
    flag("tw_on",false);num("tw_counter_source",0);update(&o,s);step(0);
    check(o.stream.value==L"7","disabled counter commands discarded");
    o.counterAdds=1;step(0);check(o.stream.value==L"8","manual hotkey count");
    o.diagnosticState=3|(1<<3)|(6<<4)|(2<<8);
    auto report=sourceDiagnostics(o);
    check(report.find("3D Studio")!=std::string::npos && report.find("mix: 6")!=std::string::npos &&
          report.find("Desktop window")!=std::string::npos,"redacted diagnostic categories");
    check(customizer::category("twitch","tw_clock_style")==customizer::Display,"LCD menu");
    check(customizer::category("twitch","tw_fx_bits")==customizer::Twitch,"Twitch menu");
}
void preview(){
    auto instance=std::make_unique<Overlay>();auto &o=*instance;o.previewOnly=true;
    auto &dev=pads110::devices[0];dev.ps=true;dev.pad={};
    auto draft=customizer::copy();auto *s=draft.get();
    obs_data_set_int(s,"layout",1);obs_data_set_int(s,"slot",-1);
    obs_data_set_int(s,"finish",1);obs_data_set_int(s,"lcd_mode",history_mode);
    obs_data_set_bool(s,"lcd_enabled",true);obs_data_set_bool(s,"panel_boot",false);
    obs_data_set_int(s,"panel_saver",0);obs_data_set_int(s,"lcd_transition",0);
    obs_data_set_bool(s,"tw_on",true);obs_data_set_bool(s,"tw_alerts",false);
    obs_data_set_int(s,"tw_fx_sub",3);obs_data_set_int(s,"tw_fx_raid",2);obs_data_set_int(s,"tw_fx_bits",4);
    obs_data_set_int(s,"tw_color",RGB(253,90,162));obs_data_set_int(s,"tw_clock_style",1);
    obs_data_set_int(s,"tw_counter_source",5);
    obs_data_set_string(s,"tw_counter_label","BITS RECEIVED");
    obs_data_set_string(s,"tw_caption","Welcome, Alice!");
    Bitmap sheet(1536,412,PixelFormat32bppARGB);
    {
        Graphics g(&sheet);
        g.Clear(Color(255,18,20,31));
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        const wchar_t *names[]={L"Subscription   /   Ice",L"Raid   /   Rainbow",L"Bits   /   Custom glow"};
        const wchar_t *widgets[]={L"Custom message",L"Local clock",L"Session counter"};
        for(int i=0;i<3;++i){
            for(int k=0;k<3;++k)obs_data_set_bool(s,widgetKeys[4+k],i==k);
            update(&o,s);advance_overlay(o,.033f);
            auto events=twitch::read();auto e=events.recent[i];
            e.time=100000+i*10000;e.serial=100+i;
            // Show each card independently of the earlier live-parser fixtures.
            o.stream=StreamView{};
            events.recent={e};advanceStream(o,e.time,events);paint_frame(o);
            check(o.stream.card==4+i && o.stream.origin==i && o.stream.effect!=0,"widget with reaction");
            Bitmap pad(width,height,width*4,PixelFormat32bppARGB,o.pixels.data());
            g.DrawImage(&pad,Rect(i*512,28,512,333));
            panel_text(g,names[i],{i*512.f,8,512,36},20,Color(255,206,199,255));
            panel_text(g,widgets[i],{i*512.f,357,512,36},18,Color(255,194,201,221));
        }
    }
    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    check(sheet.Save(L"stream-preview.png",&png)==Ok,"save preview");
}
}
int main(){
    GdiplusStartupInput init;GdiplusStartup(&gdiplus_token,&init,nullptr);
    pads110::devices.resize(1);auto &dev=pads110::devices[0];dev.instance=77;dev.key=1077;
    reactions();widgets(false);widgets(true);preview();
    GdiplusShutdown(gdiplus_token);
    puts("Stream checks passed");
    return 0;
}
