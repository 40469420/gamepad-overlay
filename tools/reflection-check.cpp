// Isolated libobs test. Pass the runtime's data/libobs directory and the
// staged plugin root. The only scene input is a generated solid color.
#include <obs-module.h>
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <string>
#include <algorithm>
#include <chrono>
#include <mutex>
#include <vector>
#include <psapi.h>
#pragma comment(lib,"psapi.lib")
namespace {
std::mutex timingLock;
std::vector<double> intervals;
bool sampling{};
void timing(void*,video_data*){
    using Clock=std::chrono::steady_clock;
    static auto last=Clock::now();
    auto now=Clock::now();
    std::lock_guard guard(timingLock);
    if(sampling)intervals.push_back(std::chrono::duration<double,std::milli>(now-last).count());
    last=now;
}
double cpu(){
    FILETIME start,end,kernel,user;
    if(!GetProcessTimes(GetCurrentProcess(),&start,&end,&kernel,&user))return -1;
    auto seconds=[](FILETIME t){return (t.dwHighDateTime*4294967296.+t.dwLowDateTime)*1e-7;};
    return seconds(kernel)+seconds(user);
}
double memory(){
    PROCESS_MEMORY_COUNTERS_EX m{};
    if(!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m)))return -1;
    return m.PrivateUsage/1048576.;
}
std::atomic<int> red{},calls{},balance{},frames{};
std::atomic<int> duplicateDraws{};
void renderColor(void*,gs_effect_t*);
void renderBackdrop(void*,gs_effect_t*){
    static uint64_t last{};
    const auto now=obs_get_video_frame_time();
    if(now && now==last)++duplicateDraws;
    last=now;
    renderColor(nullptr,nullptr);
}
void renderColor(void*,gs_effect_t*){
    ++calls;
    vec4 color;
    vec4_set(&color,red?1.f:0.f,0.f,red?0.f:1.f,1.f);
    gs_clear(GS_CLEAR_COLOR,&color,0,0);
}
void measure(void*,video_data *video){
    int sum=0;
    for(int y=0;y<520;y+=3)for(int x=0;x<800;x+=3){
        auto *p=video->data[0]+video->linesize[0]*y+x*4;
        sum+=int(p[2])-p[0];
    }
    balance=sum;++frames;
}
}
int main(int argc,char **argv){
    const bool studioSoak=argc==4 && std::string(argv[3])=="--studio-soak";
    const bool soak=studioSoak || (argc==4 && std::string(argv[3])=="--soak");
    const bool control=argc==4 && std::string(argv[3])=="--control";
    const bool cycles=argc==4 && std::string(argv[3])=="--cycles";
    const bool idleModule=argc==4 && std::string(argv[3])=="--idle-module";
    if(argc!=3 && !soak && !control && !cycles && !idleModule)return 1;
    setbuf(stdout,nullptr);
    SetEnvironmentVariableA("GAMEPAD_OVERLAY_DISABLE_UPDATE_CHECK","1");
    printf("RUNTIME %s\n",obs_get_version_string());
    if(!obs_startup("en-US",nullptr,nullptr))return 2;
    obs_add_data_path(argv[1]);
    obs_audio_info audio{48000,SPEAKERS_STEREO};
    if(!obs_reset_audio(&audio))return 3;
    obs_video_info video{};
    video.graphics_module="libobs-d3d11.dll";video.base_width=video.output_width=800;
    video.base_height=video.output_height=520;video.fps_num=60;video.fps_den=1;
    video.output_format=VIDEO_FORMAT_BGRA;video.colorspace=VIDEO_CS_709;
    video.range=VIDEO_RANGE_FULL;video.scale_type=OBS_SCALE_BILINEAR;
    if(obs_reset_video(&video))return 4;
    obs_module_t *module=nullptr;
    std::string root=argv[2];
    if(!control && (obs_open_module(&module,(root+"/obs-plugins/64bit/gamepad-overlay.dll").c_str(),
            (root+"/data/obs-plugins/gamepad-overlay").c_str())!=0 || !obs_init_module(module)))return 5;
    obs_source_info info{};
    info.id="reflection_test";info.type=OBS_SOURCE_TYPE_INPUT;
    info.output_flags=OBS_SOURCE_VIDEO|OBS_SOURCE_CUSTOM_DRAW;
    info.get_name=[](void*){return "Simulated game";};
    info.create=[](obs_data_t*,obs_source_t *s){return static_cast<void*>(s);};
    info.destroy=[](void*){};
    info.get_width=[](void*){return 256U;};
    info.get_height=[](void*){return 144U;};
    info.video_render=renderColor;
    obs_register_source(&info);
    auto *game=obs_source_create(info.id,"Test feed",nullptr,nullptr);
    if(!game)return 6;
    if(control || cycles || idleModule){
        obs_set_output_source(0,game);
        obs_add_raw_video_callback(nullptr,measure,nullptr);
        obs_add_raw_video_callback(nullptr,timing,nullptr);
        Sleep(2500);
        int failures=0;
        for(int i=0;i<=60;++i){
            if(i%10==0){
                DWORD handles=0;GetProcessHandleCount(GetCurrentProcess(),&handles);
                printf("TEST %s iteration=%d memory_MiB=%.2f handles=%lu frames=%d\n",
                    control?"baseline":idleModule?"idle-module":"cycles",i,memory(),handles,int(frames));
            }
            if(i==60)break;
            red=i%2;
            if(!cycles){Sleep(2000);continue;}
            auto settings=obs_data_create();
            obs_data_set_int(settings,"slot",3);
            obs_data_set_int(settings,"layout",i%2);
            obs_data_set_bool(settings,"hide",false);
            obs_data_set_bool(settings,"music_on",true);
            obs_data_set_int(settings,"studio_mode",i%3);
            auto src=obs_source_create("machiko_stick_trails","Lifecycle",settings,nullptr);
            if(!src)return 10;
            auto weak=obs_source_get_weak_source(src);
            obs_set_output_source(0,src);Sleep(340);
            obs_set_output_source(0,game);Sleep(80);
            obs_data_set_bool(settings,"music_on",false);
            obs_data_set_int(settings,"layout",1-i%2);
            obs_source_update(src,settings);
            obs_set_output_source(0,src);Sleep(320);
            obs_set_output_source(0,game);obs_source_release(src);
            obs_data_release(settings);Sleep(80);obs_wait_for_destroy_queue();
            if(auto alive=obs_weak_source_get_source(weak)){++failures;obs_source_release(alive);}
            obs_weak_source_release(weak);
        }
        obs_remove_raw_video_callback(timing,nullptr);
        obs_remove_raw_video_callback(measure,nullptr);
        obs_set_output_source(0,nullptr);obs_source_release(game);
        obs_wait_for_destroy_queue();obs_shutdown();
        printf("FAILURES %d\n",failures);
        return failures;
    }
    auto *d=obs_data_create();
    obs_data_set_string(d,"studio_source",obs_source_get_uuid(game));
    obs_data_set_int(d,"studio_live",100);
    obs_data_set_int(d,"studio_mode",2);
    obs_data_set_int(d,"slot",3);obs_data_set_int(d,"layout",1);
    obs_data_set_bool(d,"lcd_enabled",false);obs_data_set_bool(d,"hide",false);
    auto *source=obs_source_create("machiko_stick_trails","Reflection test",d,nullptr);
    if(!source)return 7;
    obs_set_output_source(0,source);
    obs_add_raw_video_callback(nullptr,measure,nullptr);
    Sleep(1100);
    int idle=balance,errors=(calls!=0 || frames<10);
    obs_source_inc_showing(game);
    for(int mode:{2,1}){
        obs_data_set_int(d,"studio_mode",mode);obs_source_update(source,d);
        red=1;Sleep(550);int warm=balance;
        red=0;Sleep(550);int cool=balance;
        printf("mode %d red %d blue %d baseline %d calls %d\n",mode,warm,cool,idle,int(calls));
        if(warm-cool<100000 || calls==0)++errors;
    }
    obs_source_dec_showing(game);Sleep(350);
    int stop=calls;
    Sleep(220);
    if(calls!=stop || std::abs(int(balance)-idle)>100000)++errors;
    obs_data_set_string(d,"studio_source",obs_source_get_uuid(source));
    obs_source_update(source,d);Sleep(250);
    if(calls!=stop)++errors;
    // No capture modules are loaded. Give the synthetic input the OBS type
    // used by Game Capture and count every extra draw of it within a tick.
    info.id="game_capture";info.video_render=renderBackdrop;
    obs_register_source(&info);
    auto *backdrop=obs_source_create(info.id,"Generated background",nullptr,nullptr);
    if(!backdrop)return 8;
    obs_scene_t *scene=obs_scene_create("Underlay test");
    auto *item=obs_scene_add(scene,backdrop);
    auto *controller=obs_scene_add(scene,source);
    obs_data_set_int(d,"studio_mode",2);obs_data_set_int(d,"studio_profile",0);
    obs_data_set_int(d,"animation_fps",30);
    obs_data_set_string(d,"studio_source",obs_source_get_uuid(backdrop));
    obs_data_set_int(d,"studio_live",0);obs_source_update(source,d);
    obs_set_output_source(0,obs_scene_get_source(scene));
    red=1;Sleep(750);int plainRed=balance;
    red=0;Sleep(400);int plainBlue=balance;
    int start=frames,first=calls;
    obs_data_set_int(d,"studio_live",100);obs_source_update(source,d);
    Sleep(600);int blue=balance;
    red=1;Sleep(600);int warm=balance;
    printf("backdrop frames %d source draws %d duplicates %d reflected red %d blue %d\n",
        int(frames)-start,int(calls)-first,int(duplicateDraws),warm-plainRed,blue-plainBlue);
    if(frames-start<45 || calls-first<45 || duplicateDraws || warm-plainRed<50000 || plainBlue-blue<50000)++errors;
    if(soak){
        if(studioSoak){
            obs_data_set_int(d,"studio_shell",6);obs_data_set_int(d,"studio_grips",4);
            obs_data_set_int(d,"studio_keys",8);obs_data_set_int(d,"studio_screen",3);
            obs_data_set_int(d,"studio_glass",72);obs_data_set_int(d,"studio_recess",80);
            obs_data_set_int(d,"studio_gravity",90);obs_data_set_int(d,"studio_yaw",23);
            obs_data_set_int(d,"studio_pitch",-15);obs_data_set_int(d,"studio_spill",70);
        }
        obs_add_raw_video_callback(nullptr,timing,nullptr);
        obs_data_set_bool(d,"lcd_enabled",true);
        obs_data_set_int(d,"lcd_mode",2);
        obs_data_set_string(d,"lcd_text","Gamepad Overlay  /  Frame pacing test");
        obs_data_set_bool(d,"panel_boot",false);
        obs_data_set_int(d,"living_water",1);
        obs_data_set_int(d,"living_weather",1);
        obs_data_set_int(d,"living_bounce",75);
        obs_data_set_int(d,"left_void",15);
        obs_data_set_int(d,"right_void",studioSoak?16:17);
        for(int mode:{-1,0,1,2,2,-1}){
            obs_sceneitem_set_visible(controller,mode>=0);
            obs_data_set_int(d,"studio_mode",std::max(0,mode));
            obs_source_update(source,d);Sleep(2000);
            auto lag=obs_get_lagged_frames();
            int dup=duplicateDraws;
            double before=memory(),cost=cpu();
            auto startTime=std::chrono::steady_clock::now();
            {std::lock_guard guard(timingLock);intervals.clear();sampling=true;}
            for(int i=0;i<60;++i){red=i%2;Sleep(1000);}
            {std::lock_guard guard(timingLock);sampling=false;}
            double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-startTime).count();
            double percent=100*(cpu()-cost)/elapsed;
            auto missed=obs_get_lagged_frames()-lag;
            std::sort(intervals.begin(),intervals.end());
            if(intervals.empty()){++errors;puts("SOAK no frames");continue;}
            auto p=[](int q){return intervals[(intervals.size()-1)*q/100];};
            printf("SOAK mode=%d frames=%zu CPU_one_core_pct=%.2f private_MiB=%.2f->%.2f callback_ms_p50=%.3f p95=%.3f p99=%.3f max=%.3f missed=%u duplicates=%d\n",
                mode,intervals.size(),percent,before,memory(),p(50),p(95),p(99),intervals.back(),missed,int(duplicateDraws)-dup);
            if(intervals.size()<elapsed*59 || duplicateDraws!=dup || missed)++errors;
        }
        obs_remove_raw_video_callback(timing,nullptr);
        obs_sceneitem_set_visible(controller,true);
        obs_data_set_bool(d,"lcd_enabled",false);
    }
    // Stress the live worker with animated interiors and overlapping effects.
    // The synthetic backdrop must still be drawn just once per frame.
    for(int mode:{0,1,2}){
        obs_data_set_int(d,"studio_mode",mode);
        obs_data_set_int(d,"living_water",mode==1?2:1);
        obs_data_set_int(d,"living_weather",mode==1?2:1);
        obs_data_set_int(d,"living_bounce",75);
        obs_data_set_bool(d,"living_links",true);
        obs_data_set_int(d,"left_void",15);obs_data_set_int(d,"right_void",17);
        obs_source_update(source,d);Sleep(700);
        const int initial=frames,draws=calls,firstColor=balance;
        const auto lag=obs_get_lagged_frames();
        Sleep(1100);
        printf("living mode %d frames %d draws %d duplicates %d missed %u\n",mode,
            int(frames)-initial,int(calls)-draws,int(duplicateDraws),obs_get_lagged_frames()-lag);
        if(frames-initial<50 || duplicateDraws || firstColor==balance)++errors;
    }
    for(auto key:{"living_water","living_weather","living_bounce","left_void","right_void"})obs_data_set_int(d,key,0);
    obs_data_set_bool(d,"living_links",false);obs_source_update(source,d);
    obs_sceneitem_set_visible(item,false);Sleep(500);
    if(std::abs(int(balance)-idle)>100000)++errors;
    obs_remove_raw_video_callback(measure,nullptr);
    obs_set_output_source(0,nullptr);
    obs_sceneitem_remove(controller);obs_sceneitem_remove(item);
    obs_scene_release(scene);obs_source_release(backdrop);
    obs_source_release(source);obs_source_release(game);obs_data_release(d);
    obs_wait_for_destroy_queue();
    obs_shutdown();printf("FAILURES %d\n",errors);return errors;
}
