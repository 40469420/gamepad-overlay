#include <obs-module.h>
#include <string>
#include <cstdio>
#include <cstdlib>

namespace {
void require(bool ok,const char *label){
    if(!ok){fprintf(stderr,"FAIL %s\n",label);exit(1);}
}
// Inject samples at the OBS callback boundary without opening an audio device.
struct Listener { audio_output_callback_t callback{}; void *instance{}; };
Listener tracks[6];
void attach(size_t track,const audio_convert_info *fmt,audio_output_callback_t fn,void *instance){
    require(track<6 && !tracks[track].callback,"one listener per mix");
    require(fmt->samples_per_sec==24000 && fmt->format==AUDIO_FORMAT_FLOAT &&
            fmt->speakers==SPEAKERS_MONO,"audio format");
    tracks[track]={fn,instance};
}
void detach(size_t track,audio_output_callback_t fn,void *instance){
    require(track<6 && tracks[track].callback==fn && tracks[track].instance==instance,"listener removed");
    tracks[track]={};
}
}
#define obs_add_raw_audio_callback attach
#define obs_remove_raw_audio_callback detach
#undef obs_module_file
#define obs_module_file(x) bstrdup((std::string("data/obs-plugins/gamepad-overlay/")+(x)).c_str())
#include "../src/plugin.cpp"
void start_update_check(){}
void stop_update_check(){}
bool has_overlay_update(){return false;}
void open_overlay_release(){}

namespace {
void submit(int track,float *samples,int count){
    auto listener=tracks[track];
    require(listener.callback!=nullptr,"active track");
    audio_data block{};
    block.data[0]=reinterpret_cast<uint8_t*>(samples);
    block.frames=count;
    listener.callback(listener.instance,track,&block);
}
void tone(Overlay &o,int track,int hz){
    float samples[800];
    for(int frame=0;frame<6;++frame){
        for(int j=0;j<800;++j)samples[j]=.55f*std::sin(6.2831853f*hz*(frame*800+j)/24000.f);
        submit(track,samples,800);
        advance_overlay(o,1.f/30);
    }
}
void checkLighting(bool ps){
    auto overlay=std::make_unique<Overlay>();
    auto &o=*overlay;o.previewOnly=true;
    pads110::devices[0].ps=ps;
    auto data=customizer::copy();
    auto *v=data.get();
    auto flag=[&](auto key,bool value){obs_data_set_bool(v,key,value);};
    auto num=[&](auto key,int value){obs_data_set_int(v,key,value);};
    num("layout",ps);num("slot",-1);num("finish",1);
    flag("lcd_enabled",false);flag("panel_boot",false);flag("logo_lcd",false);
    num("left_void",0);num("right_void",0);num("visual_mix",2);
    update(&o,v);advance_overlay(o,1.f/30);paint_frame(o);
    auto baseline=o.pixels;
    require(!o.settings.lighting.enabled && !tracks[2].callback,"off by default");
    flag("music_on",true);update(&o,v);
    require(o.lightingSpectrum.mix==2 && o.spectrum.mix==-1,"follow track with LCD off");
    require(!o.fx.music.empty(),"shell prepared");
    paint_frame(o);require(o.pixels==baseline,"silence preserves original");
    tone(o,2,94);paint_frame(o);
    require(o.envelope.value[0]>.9f && o.pixels!=baseline,"music reaches renderer");
    for(int j=0;j<60;++j)advance_overlay(o,1.f/30);
    paint_frame(o);
    require(!o.envelope.active() && o.pixels==baseline,"return to original after callbacks stop");
    for(int i=0;i<3;++i){
        num("music_band",4);update(&o,v);
        int frequencies[]={94,750,4500};
        tone(o,2,frequencies[i]);
        for(int j=0;j<3;++j)require(i==j?o.envelope.target[j]>.9f:o.envelope.target[j]<.03f,"split band isolation");
        num("music_band",i+1);update(&o,v);
        tone(o,2,frequencies[(i+1)%3]);
        require(o.envelope.target[0]==0,"unselected band rejected");
        tone(o,2,frequencies[i]);
        require(o.envelope.value[0]>.9f && o.envelope.value[2]>.9f,"selected band lights both sides");
    }
    flag("lcd_enabled",true);num("lcd_mode",4);num("music_band",0);update(&o,v);
    require(o.spectrum.mix==2 && o.lightingSpectrum.mix==-1,"reuse visualizer");
    tone(o,2,94);require(o.envelope.active() && o.spectrum.bars[2]>.5f,"shared transform");
    num("music_mix",6);update(&o,v);
    require(o.spectrum.mix==2 && o.lightingSpectrum.mix==5 && !o.envelope.active(),"independent mix");
    tone(o,2,94);require(!o.envelope.active(),"LCD track isolated");
    num("music_target",2);update(&o,v);tone(o,5,750);
    require(o.fx.music.empty() && o.envelope.active(),"wells only");
    num("music_target",1);update(&o,v);
    require(!o.fx.music.empty() && !o.settings.lighting.wells(),"perimeter only");
    flag("float_layout",true);flag("lcd_enabled",false);update(&o,v);
    require(o.settings.lighting.wells() && !o.settings.lighting.perimeter(),"floating layout");
    tone(o,5,750);paint_frame(o);
    auto floating=o.pixels;
    flag("music_on",false);update(&o,v);
    require(!o.envelope.active() && !tracks[5].callback && !tracks[2].callback,"stop on disable");
    paint_frame(o);require(o.pixels!=floating,"floating well pixels respond");
    flag("float_layout",false);flag("rgb_edge",true);num("perimeter_mode",1);
    update(&o,v);paint_frame(o);
    auto solid=o.pixels;
    flag("music_equalizer",true);update(&o,v);
    require(tracks[5].callback && !o.settings.lighting.enabled,"independent equalizer track");
    tone(o,5,750);paint_frame(o);
    require(o.pixels!=solid,"equalizer without LCD or edge lighting");
    for(int j=0;j<60;++j)advance_overlay(o,1.f/30);
    paint_frame(o);require(o.pixels==solid,"equalizer fades to silence");
    flag("music_equalizer",false);update(&o,v);
    require(!tracks[5].callback,"equalizer listener released");
    flag("music_on",true);update(&o,v);
    tone(o,5,94);paint_frame(o);require(o.pixels!=solid,"pulse over solid perimeter");
    for(int j=0;j<60;++j)advance_overlay(o,1.f/30);
    paint_frame(o);require(o.pixels==solid,"solid perimeter restored");
}
}
int main(){
    GdiplusStartupInput init;
    GdiplusStartup(&gdiplus_token,&init,nullptr);
    pads110::devices.resize(1);
    auto &dev=pads110::devices[0];dev.instance=77;dev.key=1077;
    checkLighting(false);checkLighting(true);
    GdiplusShutdown(gdiplus_token);
    puts("Audio lighting checks passed");
    return 0;
}
