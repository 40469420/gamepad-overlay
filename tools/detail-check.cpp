// Run from the staged folder. No Spotify session, microphone or controller.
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
void check(bool value,const char *what){
    if(!value){fprintf(stderr,"FAIL %s\n",what);exit(1);}
}
const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
Track sampleTrack(bool dusk){
    Track t;
    t.playing=true;t.duration=100;t.progress=dusk?.71:.26;
    t.title=dusk?L"Afterglow":L"Blue Hour";t.artist=L"Studio test";
    Bitmap art(256,256,PixelFormat32bppARGB);
    {
        Graphics g(&art);g.SetSmoothingMode(SmoothingModeAntiAlias);
        LinearGradientBrush sky(Gdiplus::Point(0,0),Gdiplus::Point(0,257),
            dusk?Color(255,255,68,114):Color(255,12,55,227),
            dusk?Color(255,255,182,44):Color(255,20,253,194));
        g.FillRectangle(&sky,0,0,256,256);
        SolidBrush sun(dusk?Color(255,255,228,120):Color(255,148,255,243));
        g.FillEllipse(&sun,dusk?117:62,78,76,76);
        for(int i=0;i<6;++i){
            SolidBrush ridge(Color(BYTE(86+i*25),14,18,64));
            PointF pts[131];
            for(int j=0;j<129;++j)pts[j]={j*2.f,143.f+12*i+20*std::sin(j*.057f+i)+9*std::cos(j*.129f+i*2)};
            pts[129]={256,256};pts[130]={0,256};g.FillPolygon(&ridge,pts,131);
        }
    }
    IStream *stream=nullptr;
    check(SUCCEEDED(CreateStreamOnHGlobal(nullptr,TRUE,&stream)),"album stream");
    check(art.Save(stream,&png)==Ok,"encode cover");
    STATSTG stat{};stream->Stat(&stat,STATFLAG_NONAME);t.cover.resize(stat.cbSize.LowPart);
    stream->Seek({},STREAM_SEEK_SET,nullptr);
    stream->Read(t.cover.data(),ULONG(t.cover.size()),nullptr);stream->Release();
    return t;
}
void stickLineCheck(){
    auto data=customizer::copy();
    auto v=data.get();
    auto obj=std::make_unique<Overlay>();
    auto &o=*obj;
    o.previewOnly=o.thumbnailOnly=true;
    obs_data_set_bool(v,"lcd_enabled",false);
    obs_data_set_int(v,"left_void",0);
    obs_data_set_int(v,"right_void",0);
    obs_data_set_int(v,"accent",RGB(255,255,255));
    update(&o,v);
    check(o.settings.stickLineScale==1.f,"existing stick line thickness");
    check(customizer::category("sticks","well_line_width")==customizer::Wells,"line slider location");
    auto setWidth=[&](int percent){
        obs_data_set_int(v,"well_line_width",percent);
        update(&o,v);
    };
    setWidth(-1);
    check(o.settings.stickLineScale==.25f,"minimum line thickness");
    setWidth(999);
    check(o.settings.stickLineScale==6.f,"maximum line thickness");
    setWidth(300);
    customizer::Data saved(obs_data_create_from_json(obs_data_get_json(v)),obs_data_release);
    auto restored=customizer::copy(saved.get());
    update(&o,restored.get());
    check(o.settings.stickLineScale==3.f,"preset line thickness");
    // Compare stroke coverage away from the marker and rim, on both plain wells.
    auto coverage=[&](int side,int layer,int percent){
        setWidth(percent);
        o.pad.sThumbLX=o.pad.sThumbRX=32767;
        o.settings.layers[side].fill(false);
        o.settings.layers[side][layer]=true;
        o.trails[side]={{{0,0},o.time-.01},{{1,0},o.time}};
        o.trail_visible_until[side]=o.time+1;
        Bitmap image(128,128,PixelFormat32bppARGB);
        {
            Graphics g(&image);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            stick(g,o,side,{64,64},56);
        }
        int sum=0;
        for(int y=48;y<80;++y)for(int x=74;x<102;++x){
            Color pixel;
            image.GetPixel(x,y,&pixel);
            sum+=pixel.GetR();
        }
        return sum;
    };
    for(int side=0;side<2;++side)for(auto layer:{trail_layer,tension,elastic}){
        int normal=coverage(side,layer,100),bold=coverage(side,layer,400);
        check(normal>0 && bold>normal*2,"thicker stick lines on both sticks");
    }
}
void lensCheck(){
    LcdOptions settings;
    settings.density=80;settings.bleed=.3f;settings.curvature=.7f;
    LcdLens cache;
    Bitmap canvas(240,130,PixelFormat32bppARGB);Graphics g(&canvas);
    auto draw=[](Graphics &out){
        LinearGradientBrush gradient(PointF(0,0),PointF(200,100),Color(255,37,20,42),Color(255,174,228,99));
        out.FillRectangle(&gradient,0,0,240,130);
    };
    for(int i=0;i<5;i++){
        if(i==1)settings.curvature=.1f;
        if(i==2)settings.bleed=.9f;
        if(i==3)settings.density=40;
        RectF screen(0,0,i==4?150.f:220.f,110);
        LcdLens fresh;
        curvedGlass(g,screen,settings,fresh,draw);
        curvedGlass(g,screen,settings,cache,draw);
        check(cache.dest==fresh.dest,"lens matches fresh render after setting changes");
    }
    using Timer=std::chrono::steady_clock;
    for(bool rebuild:{true,false}){
        auto start=Timer::now();
        for(int i=0;i<160;i++){
            if(rebuild)cache.w=0;
            curvedGlass(g,{0,0,220,110},settings,cache,draw);
        }
        printf("LCD %s %.3f ms per draw\n",rebuild?"recomputed":"cached",
            std::chrono::duration<double,std::milli>(Timer::now()-start).count()/160);
    }
}
void sampledEdges(){
    auto overlay=std::make_unique<Overlay>();auto &o=*overlay;
    o.settings.lcd_mode=history_mode;o.settings.lcd_enabled=true;o.connected=true;
    o.forceFrame=false;o.time=5;
    pads110::MotionBatch batch{};
    auto stamp=pads110::Clock::now();
    auto add=[&](int age,WORD bits,BYTE trigger=0){
        auto &f=batch.frames[batch.count++];f.stamp=stamp-std::chrono::milliseconds(age);
        f.pad.wButtons=bits;f.pad.bLeftTrigger=trigger;
    };
    add(400,XINPUT_GAMEPAD_X);add(14,XINPUT_GAMEPAD_A,180);add(10,XINPUT_GAMEPAD_A,180);
    add(7,0);add(4,XINPUT_GAMEPAD_A);add(0,0);
    panel_tick(o,{},true,.016f,&batch);
    check(o.forceFrame && o.presses.size()==3 && o.presses[0].key==12 && o.presses[1].key==16 &&
        o.presses[2].key==12 && o.presses[0].group==o.presses[1].group &&
        o.presses[2].group!=o.presses[1].group,"two quick taps and trigger without stale or duplicate edges");
    check(std::abs(o.presses[0].end-o.presses[0].start-.007)<1e-5 && o.presses[2].end>0,"sub-frame duration");
    unsigned count=0;
    buttonEdges(o,{},&batch,.016f,[&](unsigned,unsigned pressed,double){count+=bool(pressed&XINPUT_GAMEPAD_A);});
    check(count==2 && !o.pad.wButtons,"tap counter does not alter final pad");
    o.connected=false;panel_tick(o,{},true,.016f,&batch);
    check(o.presses.empty(),"no stale samples on reconnect");
}
void idleEmbers(){
    auto instance=std::make_unique<Overlay>();
    auto &o=*instance;auto &dev=pads110::devices[0];
    o.previewOnly=o.thumbnailOnly=true;
    auto draft=customizer::copy();auto *v=draft.get();
    obs_data_set_int(v,"slot",dev.key);
    obs_data_set_int(v,"left_void",6);obs_data_set_int(v,"right_void",0);
    obs_data_set_bool(v,"lcd_enabled",false);
    for(int i=0;i<layer_count;i++)obs_data_set_bool(v,layer_keys[i],false);
    update(&o,v);
    auto tick=[&]{o.frame_dirty=false;advance_overlay(o,1.f/30);};
    for(int i=0;i<90;i++)tick();
    check(o.connected && !o.frame_dirty,"idle embers skip repaints");
    dev.pad.sThumbLX=28000;tick();
    check(o.void_animation[0].liveEmbers && o.frame_dirty,"motion wakes embers");
    dev.pad={};
    for(int i=0;i<90 && o.void_animation[0].liveEmbers;i++){
        tick();check(o.frame_dirty,"paint until last ember clears");
    }
    tick();check(!o.void_animation[0].liveEmbers && !o.frame_dirty,"embers settle");
    o.sleep_mix=1;o.starting=true;
    dev.instance=0;tick();
    check(!o.connected && !o.starting && !o.sleep_mix,"disconnect clears LCD sleep and startup");
    dev.instance=77;tick();check(o.connected,"reconnect after idle");
}
void logic(){
    auto overlay=std::make_unique<Overlay>();auto &o=*overlay;
    o.settings.lcd_mode=history_mode;o.settings.lcd_enabled=true;
    o.settings.panel.directions=3;o.settings.panel.holds=true;
    XINPUT_GAMEPAD pad{};
    auto tick=[&](float dt){panel_tick(o,pad,true,dt);o.pad=pad;o.time+=dt;o.connected=true;};
    pad.wButtons=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_B;pad.bRightTrigger=255;
    tick(.02f);pad.sThumbLX=29000;pad.sThumbRY=30000;tick(.02f);
    check(o.presses.size()==5 && o.presses[0].group==o.presses[1].group,"simultaneous buttons");
    check(o.presses[2].end<0 && o.presses[3].key==18 && o.presses[4].key==32,"stick arrows");
    pad.sThumbLX=17600;tick(.40f);
    check(o.presses.size()==5,"hysteresis");
    pad={};tick(.18f);
    check(std::abs(o.presses[0].end-o.presses[0].start-.60)<.001,"held duration");
    pad.wButtons=XINPUT_GAMEPAD_A;pad.bLeftTrigger=255;tick(.02f);
    pad={};panel_tick(o,pad,false,.02f);o.pad=pad;o.connected=false;o.time+=.02;
    check(o.presses.empty(),"disconnect clears button and trigger history");
    tick(.02f);check(o.presses.empty(),"neutral reconnect");
    pad.wButtons=XINPUT_GAMEPAD_B;tick(.02f);pad={};tick(.02f);
    check(o.presses.size()==1 && o.presses.front().end>=0,"release after reconnect");
    o.settings.panel.albumColors=true;o.settings.panel.artFade=.4f;
    acceptSong(o,sampleTrack(false));
    check(albumActive(o),"cover decode");
    auto color=albumColor(o,0);
    advanceSong(o,.5f);
    check(std::abs(o.track.progress-.265)<.0001,"playing progress");
    auto paused=sampleTrack(false);paused.playing=false;paused.progress=.88;
    acceptSong(o,std::move(paused));advanceSong(o,.3f);
    check(o.track.progress==.88,"pause and seek");
    acceptSong(o,sampleTrack(true));
    check(artBlend(o)==0 && albumColor(o,0).GetValue()==color.GetValue(),"start of crossfade");
    o.time+=.2;check(std::abs(artBlend(o)-.5f)<.001f,"crossfade midpoint");
    o.time+=.3;advanceSong(o,.1f);
    check(!o.previousCover && albumColor(o,0).GetValue()!=color.GetValue(),"color transition");
    auto a=sampleTrack(false),b=sampleTrack(true);
    for(int i=0;i<16;++i){
        acceptSong(o,i%2?b:a);o.time+=.02;advanceSong(o,.02f);
        check(o.cover && o.track.title==(i%2?b.title:a.title),"rapid track changes");
    }
    a.cover.clear();acceptSong(o,a);
    check(!o.cover && !o.previousCover && !albumActive(o) && o.track.title==a.title,"missing artwork");
    acceptSong(o,Track{});advanceSong(o,.3f);
    check(o.track.title.empty() && !o.track.progress && !o.cover,"metadata loss");
    acceptSong(o,b);advanceSong(o,10.f);
    check(albumActive(o) && o.track.progress<=b.progress+.01501,"recovery and bounded extrapolation");
    WellScene scene;steerKoi(scene,{0,0},.02f,3);
    auto cursor=scene.fish[0].pos;cursor.x-=.10f;
    for(int j=0;j<6;++j)steerKoi(scene,cursor,.03f,3);
    check(scene.fish[0].pos.x>cursor.x+.13f,"fish steer away");
    steerKoi(scene,{0,0},.01f,1);
    auto original=scene.fish[0].pos;
    steerKoi(scene,{0,0},0,5);
    check(scene.fish[0].pos.x==original.x && scene.fish[0].pos.y==original.y,"density keeps swimming fish");
    for(int i=1;i<5;++i)for(int j=0;j<i;++j){
        auto a=scene.fish[i].pos,b=scene.fish[j].pos;
        check(std::hypot(a.x-b.x,a.y-b.y)>.25f,"new koi occupy open water");
    }
    o.settings.well_style[1]=pond;
    auto &rim=o.scenes[1];
    advanceScene(o,1,{1,0},.01f);
    check(!rim.rimArmed && rim.splashAge==0,"rim hit");
    for(int i=0;i<80;++i)advanceScene(o,1,{i%2?1.f:.98f,0},.01f);
    check(rim.splashAge>.62f,"held rim jitter does not repeat splash");
    advanceScene(o,1,{.7f,0},.01f);
    advanceScene(o,1,{1,0},.01f);
    check(rim.splashAge==0,"fresh strike splashes");
    o.settings.well_style[1]=0;
    rim={};
    o.useStudio=true;o.settings.studio.profile=0;
    check(backgroundRate(o,pond)==15 && backgroundRate(o,16)==30,"Performance pond cadence");
    o.settings.studio.profile=1;
    check(backgroundRate(o,pond)==30,"Balanced pond cadence");
    o.settings.well_style[0]=pond;
    o.settings.floating=false;
    const Point center{279.35f,298.36f};
    for(float r:{41.f,52.4f,70.4f}){
        std::fill(o.pixels.begin(),o.pixels.end(),0);
        Bitmap canvas(width,height,width*4,PixelFormat32bppARGB,o.pixels.data());
        Graphics g(&canvas);
        composeWell(g,o,0,layer_count,center,r,[](Graphics &){});
        for(int y=0;y<height;y++)for(int x=0;x<width;x++){
            const auto a=o.pixels[(y*width+x)*4+3];
            const auto distance=std::hypot(x+.5f-center.x,y+.5f-center.y);
            if(distance<r-.01f)check(a==255,"opaque pond interior");
            if(distance>r+.01f)check(a==0,"no spill past pond edge");
        }
    }
    InkFluid ink;
    for(int j=0;j<80;++j)update_ink(ink,{.74f*std::sin(j*.16f),.6f*std::cos(j*.16f)},1.f/60,true);
    check(*std::max_element(ink.dye.begin(),ink.dye.end())>.08f &&
          *std::max_element(ink.veil.begin(),ink.veil.end())>.08f,"two moving pigments");
    for(float hz:{30.f,60.f,144.f}){
        float speed=0,v=0;
        for(int i=0;i<2*hz;++i){
            v=buttonSpring(v,speed,i<hz?1.f:0.f,68.f,.75f,1/hz);
            check(std::isfinite(v) && v>=-.06f && v<=1.06f,"spring limits");
        }
        check(v==0 && speed==0,"spring settles");
    }
}
void renderDetails(bool movie){
    customizer::StudioPreview view;
    check(view.ready(),"offscreen renderer");
    auto *game=gs_texture_create(256,144,GS_BGRA,1,nullptr,GS_DYNAMIC);
    check(game!=nullptr,"reflection texture");
    FILE *out=movie?fopen("details.raw","wb"):nullptr;
    check(!movie || out,"preview output");
    std::vector<BYTE> scene(960*640*4),feed(256*144*4);
    auto &dev=pads110::devices[0];dev.ps=true;
    const wchar_t *titles[]={L"Reflections   /   Simulated game source",L"Koi Pond   /   Ink in Water",L"Album lighting   /   Curved LCD glass"};
    for(int section=0;section<3;++section){
        auto overlay=std::make_unique<Overlay>();auto &o=*overlay;
        o.previewOnly=true;o.studioPreview=true;
        auto data=customizer::copy();auto v=data.get();
        auto num=[&](const char *k,int n){obs_data_set_int(v,k,n);};
        auto flag=[&](const char *k,bool b){obs_data_set_bool(v,k,b);};
        num("layout",1);num("slot",-1);num("studio_mode",2);num("studio_profile",2);
        num("studio_yaw",section==0?-22:-8);num("studio_pitch",-9);
        num("studio_prints",55);num("studio_flakes",35);num("studio_rubber",65);num("studio_scratches",38);
        num("studio_spill",84);num("studio_live",100);num("studio_rough",28);
        num("finish",1);num("material",0);num("press_rebound",65);flag("press_travel",true);
        flag("lcd_enabled",section!=0);num("lcd_mode",stack_mode);flag("panel_boot",false);
        for(int i=0;i<lcd_count;++i)flag(lcd_key(i,"on").c_str(),lcd_ids[i]==history_mode);
        flag("album_colors",section==2);flag("glass_on",true);num("glass_curve",60);
        num("input_count",6);num("input_arrows",1);flag("input_time",true);
        num("left_void",section==1?15:0);num("right_void",section==1?4:0);
        flag("well_mix",true);num("well_spread",88);
        update(&o,v);o.studioReady=true;
        if(section==2){o.settings.lcd_mode=album_mode;acceptSong(o,sampleTrack(false));}
        std::vector<BYTE> previous;
        for(int j=0;j<(movie?120:75);++j){
            float t=j/30.f;
            dev.pad={};
            if(section==0){
                for(int x=0;x<256;++x){
                    float u=x/256.f,light=.5f+.5f*std::sin(6.283185f*(u-t*.31f));
                    for(int y=0;y<144;++y){
                        float h=.18f+.82f*std::exp(-std::abs(y-68.f)*.021f);
                        auto *p=feed.data()+(y*256+x)*4;
                        p[0]=BYTE(245*h*light);p[1]=BYTE(144*h*(.2f+light));p[2]=BYTE(250*h*(1-light));p[3]=255;
                    }
                }
                {
                    Bitmap road(256,144,1024,PixelFormat32bppARGB,feed.data());
                    Graphics g(&road);g.SetSmoothingMode(SmoothingModeAntiAlias);
                    float center=128+31*std::sin(2*t);
                    SolidBrush track(Color(255,15,13,41)),sun(Color(255,255,203,122));
                    g.FillEllipse(&sun,center-19,24.f,38.f,38.f);
                    for(int i=0;i<27;++i){
                        float h=5+speck(i+7)*29;
                        g.FillRectangle(&track,i*10.f,65-h,10.f,h);
                    }
                    PointF polygon[]={{center-5,63},{center+5,63},{279,144},{-23,144}};
                    g.FillPolygon(&track,polygon,4);
                    Pen dash(Color(255,242,235,187),2.f);
                    for(float s:{-1.f,1.f}){
                        Pen neon(s<0?Color(255,255,65,149):Color(255,94,243,255),4.f);
                        g.DrawLine(&neon,center+6*s,65.f,128+150*s,144.f);
                        for(int n=0;n<9;++n){
                            float q=std::pow(std::fmod(t*2.1f+n,9.f)/9,2.f);
                            float x=center+(128-center+s*150)*q+6*s;
                            g.DrawLine(&neon,x,64+80*q,x,61+25*q);
                            g.DrawLine(&dash,center+(128-center+44*s)*q,65+80*q,
                                center+(128-center+44*s)*q*1.11f,65+89*q);
                        }
                    }
                }
                gs_texture_set_image(game,feed.data(),256*4,false);
                dev.pad.bRightTrigger=BYTE(255*std::pow(std::sin(t*3.141593f),2.f));
                if(j%30<12)dev.pad.wButtons=XINPUT_GAMEPAD_X;
            }else if(section==1){
                float a=t*3.8f,rad=.66f+.34f*std::sin(t*8);
                dev.pad.sThumbLX=SHORT(32000*rad*std::cos(a));dev.pad.sThumbLY=SHORT(32000*rad*std::sin(a));
                dev.pad.sThumbRX=SHORT(30200*std::sin(t*5));dev.pad.sThumbRY=SHORT(27900*std::cos(t*6.5f));
                if(j%42<14)dev.pad.wButtons=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_B;
            }else if(j==53)acceptSong(o,sampleTrack(true));
            advance_overlay(o,1.f/30);paint_frame(o);
            check(view.draw(o,true,section==0?game:nullptr),"draw frame");
            if(j==10)previous=view.image;
            if(j==70)check(view.image!=previous,"animated scene");
            if(j==34 && section==1){
                check(!o.fx.spill[0].empty() && !o.fx.spill[1].empty(),"shell spill coverage");
                check(o.scenes[0].stocked && gpuWell(o,1)==26,"pond and GPU pigments");
            }
            if(!movie && j!=48)continue;
            Bitmap frame(960,640,960*4,PixelFormat32bppARGB,scene.data());
            {
                Graphics g(&frame);g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
                LinearGradientBrush bg(Gdiplus::Point(0,0),Gdiplus::Point(0,641),Color(255,29,34,46),Color(255,8,11,17));
                g.FillRectangle(&bg,0,0,960,640);
                Bitmap pad(width,height,width*4,PixelFormat32bppPARGB,view.image.data());
                g.DrawImage(&pad,80,38);
                if(!section){
                    Bitmap road(256,144,1024,PixelFormat32bppARGB,feed.data());
                    g.DrawImage(&road,Rect(48,534,144,81));
                }
                panel_text(g,titles[section],{0,565,960,38},19,Color(255,197,211,230));
            }
            if(j==48)check(frame.Save((L"details-"+std::to_wstring(section)+L".png").c_str(),&png)==Ok,"save image");
            if(out)check(fwrite(scene.data(),1,scene.size(),out)==scene.size(),"write frame");
        }
    }
    if(out)fclose(out);
    gs_texture_destroy(game);
}
}
int main(int argc,char **argv){
    EffectBudget guard;
    for(int i=0;i<16;i++)guard.sample(20);
    check(guard.rate(30)==30,"budget off by default");
    guard.configure(8);
    for(int i=0;i<7;i++)guard.sample(10);
    check(guard.rate(30)==30,"ignore transient spikes");
    guard.sample(10);
    check(guard.rate(30)==15,"first background slowdown");
    for(int i=0;i<8;i++)guard.sample(10);
    check(guard.rate(15)==10,"second background slowdown");
    for(int i=0;i<60;i++)guard.sample(7);
    check(guard.rate(30)==10,"no oscillation near target");
    for(int i=0;i<60;i++)guard.sample(4);
    check(guard.rate(30)==15,"gradual recovery");
    for(int i=0;i<60;i++)guard.sample(4);
    check(guard.rate(30)==30,"full recovery");
    for(int i=0;i<16;i++)guard.sample(20);
    guard.configure(0);
    check(guard.rate(30)==30,"disable resets cadence");
    GdiplusStartupInput init;GdiplusStartup(&gdiplus_token,&init,nullptr);
    pads110::devices.resize(1);auto &dev=pads110::devices[0];dev.instance=77;dev.key=1077;
    stickLineCheck();sampledEdges();lensCheck();idleEmbers();logic();renderDetails(argc==2 && !strcmp(argv[1],"--movie"));
    GdiplusShutdown(gdiplus_token);
    puts("Detail checks passed");
    return 0;
}
