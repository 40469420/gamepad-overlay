// Synthetic libobs audio and video only. No capture modules or audio hardware.
#include <obs-module.h>
#include <util/platform.h>
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>
namespace {
std::atomic<int> red{},frames{};
void inspect(void *,video_data *video){
    int sum=0;
    for(int y=0;y<520;y+=2)for(int x=0;x<800;x+=2){
        auto p=video->data[0]+video->linesize[0]*y+x*4;
        sum+=int(p[2])-p[1];
    }
    red=sum;++frames;
}
int sendSamples(obs_source_t *source,float amplitude){
    float samples[960];
    obs_source_audio a{};
    a.format=AUDIO_FORMAT_FLOAT_PLANAR;a.speakers=SPEAKERS_STEREO;
    a.data[0]=a.data[1]=reinterpret_cast<uint8_t*>(samples);
    a.frames=960;a.samples_per_sec=48000;
    auto start=os_gettime_ns();
    for(int i=0;i<65;++i){
        for(int j=0;j<960;++j)samples[j]=amplitude*std::sin(6.2831853f*100*j/48000.f);
        a.timestamp=start+i*20000000ULL;
        obs_source_output_audio(source,&a);
        os_sleepto_ns(a.timestamp+20000000ULL);
    }
    return red;
}
}
int main(int argc,char **argv){
    if(argc!=3)return 1;
    SetEnvironmentVariableA("GAMEPAD_OVERLAY_DISABLE_UPDATE_CHECK","1");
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
    if(obs_open_module(&module,(root+"/obs-plugins/64bit/gamepad-overlay.dll").c_str(),
        (root+"/data/obs-plugins/gamepad-overlay").c_str())!=0 || !obs_init_module(module))return 5;
    obs_source_info info{};
    info.id="studio_tone";info.type=OBS_SOURCE_TYPE_INPUT;info.output_flags=OBS_SOURCE_AUDIO;
    info.get_name=[](void*){return "Generated tone";};
    info.create=[](obs_data_t*,obs_source_t *s){return static_cast<void*>(s);};
    info.destroy=[](void*){};
    obs_register_source(&info);
    auto tone=obs_source_create(info.id,"Test tone",nullptr,nullptr);
    auto d=obs_data_create();
    obs_data_set_bool(d,"hide",false);obs_data_set_int(d,"slot",3);
    obs_data_set_int(d,"layout",1);obs_data_set_bool(d,"lcd_enabled",false);
    obs_data_set_bool(d,"music_on",true);obs_data_set_int(d,"music_mix",1);
    obs_data_set_int(d,"music_left",255);obs_data_set_int(d,"music_right",255);
    obs_data_set_int(d,"music_sensitivity",200);obs_data_set_int(d,"music_release",70);
    auto pad=obs_source_create("machiko_stick_trails","Music test",d,nullptr);
    if(!tone || !pad)return 6;
    obs_source_set_audio_mixers(tone,1);
    obs_set_output_source(0,pad);obs_set_output_source(1,tone);
    obs_add_raw_video_callback(nullptr,inspect,nullptr);
    int base=sendSamples(tone,0),lit=sendSamples(tone,.72f),fade=sendSamples(tone,0);
    obs_data_set_int(d,"music_mix",2);obs_source_update(pad,d);
    int isolated=sendSamples(tone,.72f);
    obs_source_set_audio_mixers(tone,2);
    int routed=sendSamples(tone,.72f);
    obs_data_set_bool(d,"music_on",false);obs_source_update(pad,d);
    int off=sendSamples(tone,.72f);
    printf("Music %s frames %d base %d lit %d fade %d isolated %d routed %d off %d\n",
        obs_get_version_string(),int(frames),base,lit,fade,isolated,routed,off);
    obs_remove_raw_video_callback(inspect,nullptr);
    obs_set_output_source(1,nullptr);obs_set_output_source(0,nullptr);
    obs_source_release(pad);obs_source_release(tone);obs_data_release(d);
    obs_wait_for_destroy_queue();obs_shutdown();
    return frames>180 && lit-base>10000 && routed-base>10000 && std::abs(fade-base)<5000 &&
        std::abs(isolated-base)<5000 && std::abs(off-base)<5000?0:7;
}
