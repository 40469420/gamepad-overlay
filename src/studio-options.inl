// Keep the original renderer IDs and default to Classic.
struct StudioSettings {
    int mode{}, profile{}, grid{};
    float rough{}, reflection{}, strength{}, grain{}, bounce{}, shadows{}, yaw{}, pitch{};
    float azimuth{},elevation{},softness{},rotation{},impulse{},damping{};
    float roll{},zoom{},perspective{};
    Color sky;
};
struct StudioRange {const char *key,*label;int initial,lo,hi;};
constexpr StudioRange studioRanges[]={
    {"studio_rough","Surface roughness (%)",52,5,100},
    {"studio_reflect","Environment reflection (%)",28,0,100},
    {"studio_grain","Surface grain (%)",20,0,100},
    {"studio_key","Key light intensity (%)",48,0,100},
    {"studio_bounce","LCD and button spill (%)",34,0,100},
    {"studio_shadows","Contact shadows (%)",40,0,100},
    {"studio_yaw","Horizontal angle (degrees)",0,-40,40},
    {"studio_pitch","Vertical angle (degrees)",0,-30,30},
    {"studio_grid","Liquid grid per well",80,40,128},
    {"studio_azimuth","Key light rotation (degrees)",0,-180,180},
    {"studio_elevation","Key light elevation (degrees)",52,12,85},
    {"studio_softness","Shadow softness (%)",56,0,100},
    {"studio_rotation","Environment rotation (degrees)",0,-180,180},
    {"studio_impulse","Liquid response (%)",100,0,170},
    {"studio_damping","Liquid damping (%)",50,0,100},
    {"studio_roll","Camera roll (degrees)",0,-20,20},
    {"studio_zoom","Camera zoom (%)",100,55,115},
    {"studio_perspective","Perspective (0 = orthographic)",100,0,150}
};
void studioDefaults(obs_data_t *v){
    obs_data_set_default_int(v,"studio_mode",0);
    obs_data_set_default_int(v,"studio_profile",1);
    obs_data_set_default_int(v,"studio_sky",0xfff6ee);
    for(auto &r:studioRanges)obs_data_set_default_int(v,r.key,r.initial);
}
void studioProperties(obs_properties_t *p){
    auto list=[&](const char *key,const char *name,std::initializer_list<const char*> names){
        auto *menu=obs_properties_add_list(p,key,name,OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
        int i=0;for(auto item:names)obs_property_list_add_int(menu,item,i++);
    };
    list("studio_mode","OBS renderer (preview stays classic)",{"Classic","GPU Studio","3D Studio (experimental)"});
    list("studio_profile","Rendering profile",{"Performance","Balanced","Quality","Custom"});
    obs_properties_add_color(p,"studio_sky","Environment color");
    obs_properties_add_path(p,"studio_map","Reflection environment (2:1 PNG)",OBS_PATH_FILE,"PNG (*.png)",nullptr);
    for(auto &r:studioRanges)obs_properties_add_int_slider(p,r.key,r.label,r.lo,r.hi,1);
}
StudioSettings readStudio(obs_data_t *v){
    StudioSettings s;
    s.mode=int(std::clamp(obs_data_get_int(v,"studio_mode"),0LL,2LL));
    s.profile=int(std::clamp(obs_data_get_int(v,"studio_profile"),0LL,3LL));
    auto read=[&](int i){
        auto &r=studioRanges[i];
        return float(std::clamp<long long>(obs_data_get_int(v,r.key),r.lo,r.hi));
    };
    s.grid=s.profile==0?48:s.profile==1?64:s.profile==2?96:int(read(8));
    s.rough=read(0)*.01f;s.reflection=read(1)*.003f;s.grain=read(2)*.0008f;
    s.strength=read(3)*.006f;s.bounce=read(4)*.003f;s.shadows=read(5)*.01f;
    s.yaw=read(6)*.079333f;s.pitch=read(7)*.079333f;
    s.azimuth=read(9)*.017453293f;s.elevation=read(10)*.017453293f;
    s.softness=read(11)*.01f;s.rotation=read(12)/360.f;
    s.impulse=read(13)*.01f;s.damping=.45f+read(14)*.011f;
    s.roll=read(15)*.017453293f;s.zoom=read(16)*.01f;
    s.perspective=read(17)/145000.f;
    const auto c=obs_data_get_int(v,"studio_sky");
    s.sky=Color(255,BYTE(c),BYTE(c>>8),BYTE(c>>16));
    return s;
}
