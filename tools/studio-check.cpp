// Standalone libobs D3D11 check. Run from the staged directory with the OBS
// runtime on PATH. No physical device, settings file or account is needed.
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
using Clock=std::chrono::steady_clock;
void check(bool ok,const char *where){
    if(!ok){fprintf(stderr,"FAIL %s\n",where);exit(2);}
}
XINPUT_GAMEPAD sampleInput(int i){
        float a=i*.0015707963f;
        XINPUT_GAMEPAD pad{};
        pad.sThumbLX=SHORT(30500*std::sin(a));pad.sThumbLY=SHORT(23400*std::cos(a));
        pad.sThumbRX=SHORT(-24500*std::cos(a));pad.sThumbRY=SHORT(30200*std::sin(a));
        if(i%1000>=180 && i%1000<600)pad.wButtons=WORD(1u<<(12+(i/1000)%4));
        if(i>=1500 && i<2100)pad.wButtons|=XINPUT_GAMEPAD_DPAD_UP|XINPUT_GAMEPAD_LEFT_SHOULDER;
        if(i>=2900 && i<3400)pad.wButtons|=XINPUT_GAMEPAD_RIGHT_THUMB;
        pad.bRightTrigger=BYTE(254*std::max(0.f,std::sin(a*2)));
        return pad;
}
// Reuse one source through settings changes, including the floating fallback.
// Exercise every current well, stick layer and button effect without devices.
void renderingMatrix(){
    customizer::StudioPreview preview;
    check(preview.ready(),"matrix D3D11");
    auto instance=std::make_unique<Overlay>();
    auto &o=*instance;auto &dev=pads110::devices[0];
    o.thumbnailOnly=o.studioPreview=o.previewOnly=true;
    auto draft=customizer::copy();auto *v=draft.get();
    auto num=[&](const char *key,int value){obs_data_set_int(v,key,value);};
    auto flag=[&](const char *key,bool value){obs_data_set_bool(v,key,value);};
    num("slot",-1);num("lcd_mode",history_mode);num("input_count",10);
    flag("lcd_enabled",true);flag("panel_boot",false);flag("press_travel",true);
    flag("glass_on",true);flag("input_time",true);
    int cases=0;
    for(int ps:{0,1})for(int variant:{0,2,1,3}){
        dev.ps=ps;num("layout",ps);
        flag("float_layout",variant==3);num("studio_mode",variant==3?2:variant);
        for(int style=0;style<=lastWell;style++){
            if(style>=9 && style<=11)continue;
            num("left_void",style);num("right_void",style);num("material",style%12);
            num("studio_profile",style%3);num("lcd_transition",style%5);
            num("glass_density",style%2?40:100);
            for(int i=0;i<layer_count;i++)flag(layer_keys[i],(style+i)%4==0 || i==trail_layer);
            for(int i:fxKeys){
                num(fxKey(i,fxFields[0]).c_str(),(style+i)%int(std::size(fxStyles)));
                num(fxKey(i,fxFields[1]).c_str(),style%4);
            }
            update(&o,v);o.studioReady=true;
            for(int step=0;step<3;step++){
                dev.pad={};
                if(step==1){
                    dev.pad.wButtons=0xf3c9;dev.pad.bLeftTrigger=255;dev.pad.bRightTrigger=132;
                    dev.pad.sThumbLX=32767;dev.pad.sThumbRY=-32768;
                }
                advance_overlay(o,1.f/60);
                check(o.connected && o.settings.playstation==bool(ps) && o.settings.well_style[0]==style,"matrix settings");
                check(o.useStudio==(variant==1 || variant==2),"matrix renderer and floating fallback");
                paint_frame(o);
                if(o.useStudio)check(preview.draw(o,true),"matrix Studio frame");
                const auto &pixels=o.useStudio?preview.image:o.pixels;
                int opaque=0;
                for(size_t j=3;j<pixels.size();j+=64)opaque+=pixels[j]>127;
                check(opaque>120,"matrix visible output");
            }
            ++cases;
        }
    }
    printf("%d renderer/layout/well combinations passed with idle, press and release frames\n",cases);
}
// The pressure strip must remain readable even when the cap is behind
// the bumper. Inspect the actual resolved pixels, including edge coverage.
void triggerSilhouetteCheck(){
    customizer::StudioPreview preview;
    check(preview.ready(),"trigger preview device");
    auto &dev=pads110::devices[0];
    for(int ps:{1,0}){
        auto instance=std::make_unique<Overlay>();
        auto &o=*instance;
        o.previewOnly=o.studioPreview=o.thumbnailOnly=true;
        auto data=customizer::copy();auto *v=data.get();
        auto num=[&](const char *key,int value){obs_data_set_int(v,key,value);};
        num("layout",ps);num("slot",dev.key);num("studio_mode",2);num("finish",ps);
        num("studio_yaw",0);num("studio_pitch",0);num("studio_zoom",100);
        num("press_depth",94);num("press_rebound",68);
        obs_data_set_bool(v,"press_travel",true);
        obs_data_set_bool(v,"lcd_enabled",false);
        dev.ps=ps;dev.pad={};
        update(&o,v);o.studioReady=true;
        advance_overlay(o,1.f/60);
        for(int profile:{2,1,0}){
            o.settings.studio.profile=profile;
            for(int side:{0,1}){
                dev.pad={};
                auto &trigger=side?dev.pad.bRightTrigger:dev.pad.bLeftTrigger;
                std::vector<BYTE> rest;
                int partialWidth=0;
                for(int pull:{0,102,246,255,0}){
                    trigger=BYTE(pull);
                    for(int j=0;j<32;j++)advance_overlay(o,1.f/60);
                    paint_frame(o);
                    check(preview.draw(o,true),"trigger pressure frame");
                    auto frame=snapshotStudio(o);
                    check(std::abs(frame.pressure[side]-pull/255.f)<.001f &&
                          frame.pressure[1-side]==0,"independent trigger pressure");
                    if(!pull){rest=preview.image;continue;}
                    int x0=int(400+preview.camera.scale*((ps?(side?614:186):(side?573:223))-400));
                    int lit=0,bright=0;
                    for(int x=x0-48;x<=x0+48;x++){
                        int peak=0;
                        for(int y=0;y<135;y++){
                            auto p=preview.image.data()+4*(y*width+x);
                            if(int(p[0])-p[2]>32){
                                ++lit;
                                if(std::abs(x-x0)<=24 && peak>65)++bright;
                                break;
                            }
                            // The Xbox bumper itself can be white. Count only
                            // highlights introduced by the pull above the LED.
                            peak=std::max(peak,int(p[2])-rest[4*(y*width+x)+2]);
                        }
                    }
                    printf("Trigger ps=%d profile=%d side=%d pull=%d lit=%d stray=%d\n",ps,profile,side,pull,lit,bright);
                    if(pull==102)partialWidth=lit;
                    else check(lit>=55 && partialWidth>=15 && partialWidth<lit-15,"pressure strip follows pull");
                    check(bright==0,"no exposed trigger slivers above the pressure strip");
                }
            }
        }
    }
    dev.pad={};dev.ps=false;
    puts("Trigger silhouette checks passed");
}
#include "showcase-check.inl"
void opticalCheck(){
    customizer::StudioPreview preview;
    check(preview.ready(),"optics device");
    auto instance=std::make_unique<Overlay>();
    auto &o=*instance;
    o.previewOnly=o.studioPreview=o.thumbnailOnly=true;
    auto data=customizer::copy();
    auto *v=data.get();
    obs_data_set_int(v,"layout",1);obs_data_set_int(v,"slot",-1);
    obs_data_set_int(v,"studio_mode",2);obs_data_set_int(v,"studio_profile",2);
    obs_data_set_bool(v,"lcd_enabled",true);obs_data_set_bool(v,"panel_boot",false);
    obs_data_set_int(v,"lcd_mode",2);obs_data_set_int(v,"lcd_transition",0);
    obs_data_set_string(v,"lcd_text","ALICE  /  STUDIO");
    obs_data_set_int(v,"left_void",15);obs_data_set_int(v,"right_void",16);
    update(&o,v);o.studioReady=true;advance_overlay(o,1.f/60);
    o.time=3.8;paint_frame(o);
    auto &s=o.settings.studio;
    check(!s.rock && !s.gravity && !s.recess && !s.glass && !s.shellFinish,"legacy optics defaults");
    check(preview.draw(o,true),"optics reference");
    auto ref=preview.image;
    auto changed=[&](int x0,int y0,int x1,int y1){
        int n=0;
        for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){
            int p=(y*width+x)*4;
            for(int c=0;c<3;++c)if(std::abs(int(preview.image[p+c])-int(ref[p+c]))>2){++n;break;}
        }
        return n;
    };
    for(int i=1;i<=8;i++){
        s.shellFinish=i;
        check(preview.draw(o,false) && changed(0,0,width,height)>500,"material changes render");
    }
    s.shellFinish=0;
    for(int i=1;i<=3;i++){
        s.screenFinish=i;
        check(preview.draw(o,false) && changed(290,90,510,225)>100,"LCD treatment");
        check(!changed(0,280,width,height),"LCD stays inside panel");
    }
    s.screenFinish=0;s.glass=1;
    check(preview.draw(o,false) && changed(200,230,600,420)>100,"glass on wells");
    s.glass=0;s.recess=1;
    check(preview.draw(o,false) && changed(290,90,510,225)>100,"recessed LCD");
    s.recess=0;s.yaw=1.6f;
    // Restart the field with the same clock and camera so animated highlights
    // alone cannot satisfy the gravity assertion.
    for(int gravity:{0,1}){
        s.gravity=float(gravity);
        for(int i=0;i<=40;++i){o.time=1.+i/60.;check(preview.draw(o,false),"tilt fluid step");}
        if(!gravity)ref=preview.image;
    }
    check(changed(400,220,620,410)>100,"mercury settles on slope");
    puts("Component finishes, LCD, glass and tilt fluid checks passed");
}
void presetCheck(){
    using namespace customizer;
    const CLSID encoder={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    auto base=copy();
    obs_data_set_bool(base.get(),"panel_boot",false);
    obs_data_set_bool(base.get(),"lcd_enabled",true);
    obs_data_set_int(base.get(),"slot",-1);
    for(int i=studioLookStart;i<int(std::size(looks));++i){
        auto draft=makeLook(base.get(),i);
        obs_data_set_int(draft.get(),"layout",i%2);
        auto saved=shareablePreset(draft.get());
        check(readStudio(saved.get()).shellFinish>0,"finish survives export");
        printf("Rendering %s\n",looks[i].name);
        Preview view;view.still=true;view.submit(saved.get());
        view.thread=std::thread(&Preview::run,&view);view.thread.join();
        check(view.rendererMode==2 && !view.failed && !view.pixels.empty(),"3D preset thumbnail");
        Bitmap image(width,height,width*4,PixelFormat32bppARGB,view.pixels.data());
        auto path=wide_string(looks[i].name)+L".png";
        check(image.Save(path.c_str(),&encoder)==Ok,"preset PNG");
    }
}
void previewCheck(){
    using namespace customizer;
    Editor e;
    e.w=1340;e.h=910;e.page=StudioPage;
    auto num=[&](const char *key,int v){obs_data_set_int(e.data(),key,v);};
    auto flag=[&](const char *key,bool v){obs_data_set_bool(e.data(),key,v);};
    auto &dev=pads110::devices[0];dev.ps=true;dev.pad={};
    num("slot",-1);num("layout",1);num("studio_mode",2);num("finish",1);
    num("studio_yaw",-20);num("studio_pitch",-12);num("studio_zoom",95);
    num("left_void",0);num("right_void",0);
    flag("panel_boot",false);flag("lcd_enabled",false);
    e.rebuild();
    auto &preview=e.preview;
    preview.thread=std::thread(&Preview::run,&preview);
    auto waitFrame=[&](int mode){
        preview.submit(e.data());
        for(int j=0;j<800;++j){
            {
                std::lock_guard lock(preview.mutex);
                check(!preview.failed,"editor worker");
                if(preview.fresh && preview.rendererMode==mode){
                    check(preview.pixels.size()==width*height*4,"editor framebuffer");
                    preview.dirty=preview.fresh=false;
                    return preview.pixels;
                }
            }
            Sleep(10);
        }
        check(false,"editor preview timeout");return std::vector<BYTE>{};
    };
    auto left=waitFrame(2);
    e.shown=left;
    Bitmap ui(int(e.w),int(e.h),PixelFormat32bppARGB);
    {Graphics g(&ui);e.draw(g);}
    const CLSID encoder={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    check(ui.Save(L"studio-customizer.png",&encoder)==Ok,"3D editor image");
    const auto &camera=e.shownCamera;
    check(camera.yaw<0 && camera.scale>0,"editor camera recorded");
    // Project a face button using the shader's perspective division.
    float x=223,y=-67,z=-x*std::sin(camera.yaw);
    float w=1-(z*std::cos(camera.pitch)-y*std::sin(camera.pitch))*camera.perspective;
    Point hit=camera.face(400+x*std::cos(camera.yaw)*camera.scale/w,
                         260+(y*std::cos(camera.pitch)+z*std::sin(camera.pitch))*camera.scale/w);
    check(std::hypot(hit.x-623,hit.y-193)<.01f,"angled button selection");
    auto finish=e.finishAt(e.controller.X+(400+x*std::cos(camera.yaw)*camera.scale/w)*e.controller.Width/800,
        e.controller.Y+(260+(y*std::cos(camera.pitch)+z*std::sin(camera.pitch))*camera.scale/w)*e.controller.Height/520);
    check(finish && !strcmp(finish,"studio_keys"),"angled component finish selection");
    auto view=[&](int id){
        for(auto hit:e.hits)if(hit.action==CameraView && hit.index==id){
            e.click(hit.r.X+5,hit.r.Y+5);return;
        }
        check(false,"camera view hit");
    };
    view(2);
    check(obs_data_get_int(e.data(),"studio_yaw")==20 && obs_data_get_int(e.data(),"studio_zoom")==95,"right camera");
    check(waitFrame(2)!=left,"editor updates on camera change");
    view(3);
    check(obs_data_get_int(e.data(),"studio_zoom")==100 && obs_data_get_int(e.data(),"studio_yaw")==0,"reset camera");
    e.undoStep(false);
    check(obs_data_get_int(e.data(),"studio_zoom")==95,"undo camera");
    size_t steps=e.history.size();
    e.canvas(490,385);e.move(410,390);e.move(-100,900);e.drag={};
    check(e.history.size()==steps+1 && obs_data_get_int(e.data(),"studio_yaw")==-40 &&
          obs_data_get_int(e.data(),"studio_pitch")==30,"bounded camera drag");
    e.undoStep(false);
    check(obs_data_get_int(e.data(),"studio_yaw")==20,"undo drag");
    flag("float_layout",true);waitFrame(0);
    flag("float_layout",false);num("studio_mode",1);waitFrame(1);
    num("studio_mode",0);waitFrame(0);
    num("studio_mode",2);waitFrame(2);
    puts("Studio Customizer checks passed");
}
void triggerCheck(){
    for(bool ps:{false,true}){
        auto overlay=std::make_unique<Overlay>();
        auto &o=*overlay;o.previewOnly=true;
        auto data=customizer::copy();
        obs_data_set_int(data.get(),"layout",ps);
        obs_data_set_bool(data.get(),"lcd_enabled",false);
        obs_data_set_bool(data.get(),"press_travel",true);
        update(&o,data.get());
        for(int pair:{0,0xff00,0xb2ff,0,0x00ff}){
            o.pad.bLeftTrigger=BYTE(pair);o.pad.bRightTrigger=BYTE(pair>>8);
            o.triggerTravel={o.pad.bLeftTrigger/255.f,o.pad.bRightTrigger/255.f};
            paint_frame(o);paint_frame(o);
            check(o.baseTriggers==pair,"held trigger cache");
            paint_frame(o);
            auto cached=o.pixels;
            o.shell_base.clear();
            paint_frame(o);
            check(cached==o.pixels,"held trigger pixel parity");
        }
        o.triggerTravel={};o.settings.fade=true;o.settings.delay=0;o.settings.fade_time=1;
        o.frame_dirty=o.transformDirty=o.presentationDirty=false;
        o.fadeEffect=createFadeEffect();
        check(o.fadeEffect!=nullptr,"opacity shader");
        behavior(o,{},.5f);
        check(o.presentationDirty && !o.transformDirty && !o.frame_dirty && frameDue(o),"fade reuses scene");
        gs_effect_destroy(o.fadeEffect);o.fadeEffect=nullptr;
    }
    puts("Trigger cache and idle fade checks passed");
}
void run(bool movie){
    StudioRenderer renderer;
    check(renderer.init(),"shader initialization");
    auto *texture=gs_texture_create(width,height,GS_BGRA,1,nullptr,GS_DYNAMIC);
    auto *target=gs_texrender_create(GS_BGRA,GS_ZS_NONE);
    auto *stage=gs_stagesurface_create(width,height,GS_BGRA);
    auto *timer=gs_timer_create();
    auto *range=gs_timer_range_create();
    check(texture && target && stage && timer && range,"graphics resources");
    auto &dev=pads110::devices[0];
    auto base=customizer::copy();
    auto *fields=customizer_fields();
    auto *activity=obs_property_group_content(obs_properties_get(fields,"activity"));
    auto *modeList=obs_properties_get(activity,"studio_mode");
    check(modeList && obs_property_list_item_count(modeList)==3 &&
          obs_property_list_item_int(modeList,2)==2 &&
          !strcmp(obs_property_list_item_name(modeList,2),"3D Studio"),"3D Studio name and saved mode");
    for(int mode:{0,1,2,0}){
        obs_data_set_int(base.get(),"studio_mode",mode);
        update_property_visibility(fields,nullptr,base.get());
        for(auto key:{"studio_yaw","studio_pitch","studio_roll","studio_zoom","studio_perspective","studio_shell","studio_grips","studio_keys","studio_glass","studio_gravity","studio_screen","studio_recess"}){
            auto *field=obs_properties_get(activity,key);
            check(field && obs_property_visible(field)==(mode==2),"3D control visibility");
        }
    }
    obs_properties_destroy(fields);
    uint64_t serial=0;
    FILE *out=movie?fopen("studio.raw","wb"):nullptr;
    check(!movie || out,"raw output");
    for(bool ps:{true,false}){
        auto source=std::make_unique<Overlay>();
        auto &o=*source;
        o.previewOnly=true;dev.ps=ps;
        auto data=customizer::makeLook(base.get(),ps?0:1);
        auto num=[&](const char *key,int v){obs_data_set_int(data.get(),key,v);};
        auto flag=[&](const char *key,bool v){obs_data_set_bool(data.get(),key,v);};
        num("layout",ps);num("slot",-1);num("studio_mode",2);num("studio_profile",2);
        num("studio_yaw",ps?-23:24);num("studio_pitch",ps?-15:16);num("studio_zoom",100);
        num("studio_reflect",ps?21:47);num("studio_rough",ps?83:44);
        num("studio_key",52);num("studio_shadows",72);num("press_depth",96);
        flag("press_travel",true);flag("panel_boot",false);flag("gyro_tilt",false);
        flag("skin_enabled",false);flag("reactive_shell",false);
        num("left_void",17);num("right_void",17);num("accent",RGB(130,215,255));
        num("lcd_mode",0);flag("lcd_enabled",true);
        if(ps){num("finish",1);num("material",0);}
        else{num("shell",RGB(170,199,218));num("grip_color",RGB(42,51,62));}
        update(&o,data.get());o.studioModel=stockModel(ps);
        o.studioRequested=true;o.studioReady=true;
        check(bool(o.studioModel),"stock model");
        printf("%s %zu vertices, %zu indices\n",ps?"PS":"Xbox",o.studioModel->vertices.size(),o.studioModel->indices.size());
        for(int profile=movie?2:0;profile<=2;++profile){
            o.settings.studio.profile=profile;
            const int frames=movie?240:120;
            double cpu=0,gpu=0;
            for(int i=-16;i<frames;++i){
                const int tick=std::max(i,0)*(240/frames);
                dev.pad=sampleInput(1000*tick/60);
                auto start=Clock::now();
                advance_overlay(o,1.f/60);
                paint_frame(o);
                auto f=snapshotStudio(o);
                check(f.cfg.mode==2 && f.model && o.connected,"input and snapshot");
                check(std::abs(f.pressure[1]*255-dev.pad.bRightTrigger)<0.01f,"trigger pressure");
                if(movie){
                    // One slow camera move per view. All inputs come from
                    // the same time base on both layouts.
                    float t=std::clamp(i/239.f,0.f,1.f);
                    f.cfg.yaw*=0.54f+0.62f*t*t*(3.f-2.f*t);
                }else if(i<0){
                    // Sweep combinations of yaw, pitch, roll and perspective.
                    f.cfg.yaw=(i&1?40.f:-40.f)*.079333f;
                    f.cfg.pitch=(i&2?30.f:-30.f)*.079333f;
                    f.cfg.roll=(i&4?20.f:-20.f)*.017453293f;
                    f.cfg.perspective=i&8?1.5f/1450.f:0;
                }
                if(i>=0)cpu+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
                gs_texture_set_image(texture,o.pixels.data(),width*4,false);
                gs_texrender_reset(target);
                check(gs_texrender_begin(target,width,height),"render target");
                gs_ortho(0,width,0,height,-100,100);gs_matrix_identity();gs_enable_depth_test(false);
                vec4 zero;vec4_zero(&zero);gs_clear(GS_CLEAR_COLOR,&zero,0,0);
                gs_blend_state_push();
                gs_enable_blending(true);
                gs_blend_function_separate(GS_BLEND_SRCALPHA,GS_BLEND_INVSRCALPHA,GS_BLEND_ONE,GS_BLEND_INVSRCALPHA);
                if(i>=0 && !movie){gs_timer_range_begin(range);gs_timer_begin(timer);}
                check(renderer.draw(f,texture,1,0,++serial),"draw");
                if(i>=0 && !movie){gs_timer_end(timer);gs_timer_range_end(range);}
                gs_blend_state_pop();
                gs_texrender_end(target);
                if(i<0 && movie)continue;
                gs_stage_texture(stage,gs_texrender_get_texture(target));
                uint8_t *pixels;uint32_t stride;
                check(gs_stagesurface_map(stage,&pixels,&stride),"readback");
                if(i<0){
                    int count=0,clipped=0;
                    for(int y=0;y<height;y++)for(int x=0;x<width;x++){
                        if(pixels[y*stride+x*4+3]<128)continue;
                        ++count;
                        if(!x || !y || x==width-1 || y==height-1)++clipped;
                    }
                    check(count>35000 && !clipped,"camera fit and coverage");
                    gs_stagesurface_unmap(stage);
                    continue;
                }else if(movie){
                    for(int j=0;j<height;++j)check(fwrite(pixels+stride*j,1,width*4,out)==width*4,"write");
                }else if(i==12 && profile==2){
                    const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
                    Bitmap result(width,height,stride,PixelFormat32bppPARGB,pixels);
                    check(result.Save(ps?L"studio-ps.png":L"studio-xbox.png",&png)==Ok,"PNG");
                }
                gs_stagesurface_unmap(stage);
                if(!movie){
                    bool disjoint=false;uint64_t frequency=0,ticks=0;
                    check(gs_timer_range_get_data(range,&disjoint,&frequency) && !disjoint &&
                        frequency && gs_timer_get_data(timer,&ticks),"GPU timestamps");
                    gpu+=1000.*ticks/frequency;
                }
            }
            if(!movie)printf("profile %d mean CPU %.3f ms GPU %.3f ms\n",profile,cpu/frames,gpu/frames);
        }
    }
    if(out)fclose(out);
    renderer.release();
    gs_timer_destroy(timer);gs_timer_range_destroy(range);
    gs_stagesurface_destroy(stage);gs_texrender_destroy(target);gs_texture_destroy(texture);
}
}
int main(int argc,char **argv){
    VoidParticle ember{};ember.position={1.2f,0};ember.velocity={1,.2f};
    collideWithRim(ember);
    check(std::abs(ember.position.x-1)<.001f && ember.velocity.x<0 && ember.velocity.y==.2f,"ember rim reflection");
    decltype(Overlay::rock) a{},v{},b{},w{};
    XINPUT_GAMEPAD press{};press.wButtons=XINPUT_GAMEPAD_A;
    check(!studioRock(a,v,{},press,0,.016f),"rock disabled");
    studioRock(a,v,{},press,1,1.f/30);
    studioRock(b,w,{},press,1,1.f/60);
    studioRock(b,w,press,press,1,1.f/60);
    check(a.x>0 && a.x<.12f && std::abs(a.x-b.x)<.00001f,"rock frame independence");
    for(int i=0;i<60;i++)studioRock(a,v,press,press,1,1.f/60);
    check(!a.x && !a.y,"held button settles");
    press={};press.bLeftTrigger=255;
    studioRock(a,v,{},press,1,.016f);
    check(a.x<0 && a.y>0,"left trigger impulse");
    setbuf(stdout,nullptr);
    GdiplusStartupInput init;
    GdiplusStartup(&gdiplus_token,&init,nullptr);
    pads110::devices.resize(1);
    auto &dev=pads110::devices[0];dev.instance=77;dev.key=1077;
    if(argc==1 || (argc==2 && !strcmp(argv[1],"--showcase"))){
        showcaseCheck(argc==2);
        if(argc==2){GdiplusShutdown(gdiplus_token);return 0;}
    }
    if(argc==1 || (argc==2 && !strcmp(argv[1],"--triggers"))){
        triggerSilhouetteCheck();
        if(argc==2){GdiplusShutdown(gdiplus_token);return 0;}
        previewCheck();presetCheck();opticalCheck();renderingMatrix();
    }
    graphics_t *graphics=nullptr;
    check(gs_create(&graphics,"libobs-d3d11.dll",0)==0,"D3D11");
    gs_enter_context(graphics);
    if(argc==1)triggerCheck();
    run(argc==2 && !strcmp(argv[1],"--movie"));
    gs_leave_context();
    gs_destroy(graphics);
    GdiplusShutdown(gdiplus_token);
}
