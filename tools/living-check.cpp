// Isolated simulation. No capture module, audio, network or hardware input.
#include <obs-module.h>
#include <string>
#undef obs_module_file
#define obs_module_file(x) bstrdup((std::string("data/obs-plugins/gamepad-overlay/")+(x)).c_str())
#include "../src/plugin.cpp"
void start_update_check(){}
void stop_update_check(){}
bool has_overlay_update(){return false;}
void open_overlay_release(){}
namespace {
void require(bool valid,const char *test){
    if(!valid){fprintf(stderr,"FAIL %s\n",test);std::exit(1);}
}
const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
void logic(){
    auto data=customizer::copy();auto *v=data.get();
    require(!livingSettings(v).active(),"existing presets default off");
    for(int i=8;i<customizer::studioLookStart;++i){
        auto preset=customizer::makeLook(v,i);
        auto saved=customizer::shareablePreset(preset.get());
        require(livingSettings(saved.get()).active(),"environment survives export");
        auto reset=customizer::makeLook(saved.get(),0);
        require(!livingSettings(reset.get()).active(),"Factory clears environment");
    }
    obs_data_set_int(v,"living_water",40);obs_data_set_int(v,"living_level",-9);
    require(livingSettings(v).water==2 && livingSettings(v).level==10,"clamp imported settings");
    obs_data_set_bool(v,"float_layout",true);
    require(!livingSettings(v).active(),"no shell in floating layout");
    auto instance=std::make_unique<Overlay>();auto &o=*instance;
    auto &cfg=o.settings.living;auto &s=o.living;
    cfg.links=true;cfg.water=2;
    XINPUT_GAMEPAD old{};
    o.pad.wButtons=XINPUT_GAMEPAD_A;
    o.pad.sThumbLX=32100;
    advanceLiving(o,old,.016f);
    require(s.playing && s.next==1 && s.slope>0,"first edge and slosh");
    old=o.pad;o.time=.1;advanceLiving(o,old,.1f);
    require(s.next==1,"held buttons do not retrigger");
    o.pad.wButtons=XINPUT_GAMEPAD_DPAD_UP;advanceLiving(o,old,.016f);
    require(s.next==2 && s.pulses[1].from.x==s.pulses[0].to.x,"connect successive taps");
    o.pad={};o.time=1;
    for(int j=0;j<100;++j){o.time+=.1;advanceLiving(o,{},.1f);}
    require(!s.playing && std::abs(s.slope)<.05f,"settled and expired");
    for(float h:s.surface)require(std::isfinite(h) && std::abs(h)<.05f,"wave damping");
    cfg.water=1;swimShell(o,.03f);
    auto saved=s;
    for(int j=0;j<10;++j)swimShell(o,.03f);
    auto resting=s.fish[1].pos;
    s=saved;o.scenes[0].last={-.6f,.7f};o.scenes[0].energy=1;
    for(int j=0;j<10;++j)swimShell(o,.03f);
    require(std::hypot(resting.x-s.fish[1].pos.x,resting.y-s.fish[1].pos.y)>1,"fish respond to stick");
}

void renderSamples(bool movie){
    customizer::StudioPreview view;
    require(view.ready(),"D3D11");
    auto &dev=pads110::devices[0];
    auto *out=movie?fopen("living.raw","wb"):nullptr;
    require(!movie || out,"movie output");
    const wchar_t *titles[]={L"Koi aquarium",L"Liquid shell",L"Rain",L"Snow",L"Well lighting + button trails"};
    for(int scene=0;scene<5;scene++){
        bool ps=scene%2==0;dev.ps=ps;dev.pad={};
        auto instance=std::make_unique<Overlay>();auto &o=*instance;
        o.previewOnly=o.studioPreview=true;
        auto data=customizer::copy();auto *v=data.get();
        auto num=[&](const char *key,int x){obs_data_set_int(v,key,x);};
        auto flag=[&](const char *key,bool x){obs_data_set_bool(v,key,x);};
        num("layout",ps);num("slot",-1);num("studio_mode",2);num("studio_profile",movie?1:0);
        num("studio_yaw",ps?-7:7);num("studio_pitch",-5);num("studio_zoom",104);
        num("studio_rough",34);num("studio_reflect",26);num("material",scene<2?5:0);
        num("finish",0);num("shell",0x35251e);num("shell_clarity",69);
        flag("lcd_enabled",true);num("lcd_mode",history_mode);flag("panel_boot",false);
        flag("glass_on",true);flag("gyro_tilt",true);flag("press_travel",true);
        num("tilt_amount",28);num("living_water",scene==0?1:scene==1?2:0);
        num("living_level",60);num("living_weather",scene==2?1:scene==3?2:0);
        num("living_density",83);num("living_opacity",scene==0?94:78);
        num("living_tint",scene==1?0xff7639:0xcbd219);
        flag("living_links",scene==4);num("living_bounce",scene==4?100:0);
        num("left_void",scene==4?17:1);num("right_void",scene==4?4:1);flag("well_mix",true);
        update(&o,v);o.studioReady=true;
        std::vector<double> cpu;std::vector<BYTE> before;
        const int count=movie?120:85;
        for(int j=0;j<count;++j){
            float t=j/30.f;
            dev.pad={};
            float aim=std::sin(t*3.1f);
            dev.pad.sThumbLX=SHORT(28500*aim);dev.pad.sThumbLY=SHORT(24200*std::cos(t*3.1f));
            dev.pad.sThumbRX=SHORT(24000*aim);dev.pad.sThumbRY=SHORT(-21500*std::sin(t*4));
            constexpr WORD keys[]={XINPUT_GAMEPAD_A,XINPUT_GAMEPAD_DPAD_LEFT,XINPUT_GAMEPAD_Y,
                XINPUT_GAMEPAD_DPAD_DOWN,XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_X,XINPUT_GAMEPAD_LEFT_SHOULDER};
            if(j%14<6)dev.pad.wButtons=keys[(j/14)%7];
            auto begin=std::chrono::steady_clock::now();
            advance_overlay(o,1.f/30);
            paint_frame(o);
            if(j>5)cpu.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count());
            if(j==4)before=o.pixels;
            if(j==30){
                require(o.pixels!=before,"simulation advances");
                require(!o.fx.environment.empty(),"shell coverage");
                require(o.pixels[3]==0,"transparent exterior");
                if(scene==0)require(o.living.stocked,"stocked tank");
                if(scene==4)require(o.living.playing && !o.fx.spill[1].empty(),"well light and button pulses");
            }
            if(!movie && j!=49)continue;
            require(view.draw(o,true),"3D Studio display");
            Bitmap frame(960,640,PixelFormat32bppARGB);
            {
                Graphics g(&frame);
                g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                LinearGradientBrush bg(Gdiplus::Point(0,0),Gdiplus::Point(0,641),Color(255,24,37,53),Color(255,6,11,20));
                g.FillRectangle(&bg,0,0,960,640);
                Bitmap pad(width,height,width*4,PixelFormat32bppPARGB,view.image.data());
                g.DrawImage(&pad,80,32);
                panel_text(g,L"GAMEPAD OVERLAY",{0,18,960,30},14,Color(255,117,222,211));
                panel_text(g,titles[scene],{0,555,960,42},26,Color(255,231,241,251));
                SolidBrush active(Color(255,108,226,207)),muted(Color(255,51,72,89));
                for(int i=0;i<5;++i)g.FillRectangle(i==scene?&active:&muted,404+31*i,609,24,3);
            }
            if(j==49)require(frame.Save((L"living-"+std::to_wstring(scene)+L".png").c_str(),&png)==Ok,"preview image");
            if(out){
                BitmapData raw;Rect rect(0,0,960,640);
                require(frame.LockBits(&rect,ImageLockModeRead,PixelFormat32bppARGB,&raw)==Ok,"preview pixels");
                for(int y=0;y<640;y++)require(fwrite((BYTE*)raw.Scan0+raw.Stride*y,4,960,out)==960,"preview frame");
                frame.UnlockBits(&raw);
            }
        }
        std::sort(cpu.begin(),cpu.end());
        printf("scene %d median %.2f p95 %.2f ms\n",scene,cpu[cpu.size()/2],cpu[cpu.size()*95/100]);
        const auto on=o.pixels;
        o.settings.living={};paint_frame(o);
        require(on!=o.pixels,"visible layer");
        for(size_t j=3;j<on.size();j+=4)require(on[j]==o.pixels[j],"preserve source alpha");
    }
    if(out)fclose(out);
}
}
int main(int argc,char **argv){
    GdiplusStartupInput init;GdiplusStartup(&gdiplus_token,&init,nullptr);
    pads110::devices.resize(1);auto &d=pads110::devices[0];d.instance=77;d.key=1077;
    logic();renderSamples(argc==2 && !strcmp(argv[1],"--movie"));
    GdiplusShutdown(gdiplus_token);
    puts("Living environment checks passed");
}
