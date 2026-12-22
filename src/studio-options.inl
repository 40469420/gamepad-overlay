// Keep the original renderer IDs and default to Classic.
struct StudioSettings {
    int shellFinish{},gripFinish{},keyFinish{},screenFinish{};
    float glass{},gravity{},recess{},explode{},caps{},direction{};
    int environment{};
    int mode{}, profile{}, grid{},frameLimit{};
    float rough{}, reflection{}, strength{}, grain{}, bounce{}, shadows{}, yaw{}, pitch{};
    float azimuth{},elevation{},softness{},rotation{},impulse{},damping{};
    float roll{},zoom{},perspective{},rock{};
    Color sky;
    std::string reflectionSource;
    float live{},prints{},scratches{},flakes{},rubber{},spill{};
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
    {"studio_perspective","Perspective (0 = orthographic)",100,0,150},
    {"studio_live","Gameplay reflection (%)",48,0,100},
    {"studio_prints","Fingerprints (%)",0,0,100},
    {"studio_scratches","Fine scratches (%)",0,0,100},
    {"studio_flakes","Metallic flakes (%)",0,0,100},
    {"studio_rubber","Textured rubber grips (%)",0,0,100},
    {"studio_spill","RGB light spill (%)",0,0,100},
    {"studio_rock","Input rocking (%)",0,0,100},
    {"studio_glass","Well glass (%)",0,0,100},
    {"studio_gravity","Liquid gravity (%)",0,0,100},
    {"studio_recess","LCD glass depth (%)",0,0,100},
    {"studio_explode","Exploded view (%)",0,0,100},
    {"studio_caps","Extra button height (%)",0,0,100},
    {"studio_direction","Stick directional lighting (%)",0,0,100}
};
bool reflectionCandidate(obs_source_t *source){
    return source && obs_source_get_type(source)==OBS_SOURCE_TYPE_INPUT &&
        (obs_source_get_output_flags(source)&OBS_SOURCE_VIDEO) &&
        strcmp(obs_source_get_unversioned_id(source),"machiko_stick_trails")!=0 &&
        !obs_source_removed(source);
}
void reflectionChoices(obs_property_t *menu){
    obs_property_list_clear(menu);
    obs_property_list_add_string(menu,"Off","");
    if(obs_initialized())obs_enum_sources([](void *param,obs_source_t *s){
        if(reflectionCandidate(s))
            obs_property_list_add_string(static_cast<obs_property_t*>(param),obs_source_get_name(s),obs_source_get_uuid(s));
        return true;
    },menu);
}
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
    list("studio_mode","Renderer",{"Classic","GPU Studio","3D Studio"});
    list("studio_profile","Rendering profile",{"Performance","Balanced","Quality","Custom"});
    auto slider=[&](int i){
        const auto &r=studioRanges[i];
        obs_properties_add_int_slider(p,r.key,r.label,r.lo,r.hi,1);
    };
    // Keep the persisted ranges in their original order and group related
    // controls together in the editor.
    for(int i:{6,7,15,16,17,24})slider(i);
    slider(28);slider(29);
    obs_properties_add_text(p,"studio_engrave","Surface engraving",OBS_TEXT_DEFAULT);
    obs_properties_add_path(p,"studio_emblem","Engraved logo (transparent PNG)",OBS_PATH_FILE,"PNG (*.png)",nullptr);
    for(auto key:{"studio_shell","studio_grips","studio_keys"})
        list(key,!strcmp(key,"studio_shell")?"Shell finish":!strcmp(key,"studio_grips")?"Grip finish":"Face button finish",
            {"Original","Matte","Gloss","Brushed aluminum","Carbon fiber","Frosted glass","Pearlescent","Rubber","Chrome"});
    list("studio_screen","LCD finish",{"Original","OLED","Retro LCD","Dot matrix"});
    for(int i:{27,25,26})slider(i);
    list("studio_environment","Studio environment",{"Custom","Sunset","Arcade","Moonlight","Photo studio"});
    slider(30);
    obs_properties_add_color(p,"studio_sky","Environment color");
    obs_properties_add_path(p,"studio_map","Reflection environment (2:1 PNG)",OBS_PATH_FILE,"PNG (*.png)",nullptr);
    reflectionChoices(obs_properties_add_list(p,"studio_source","Reflect visible source (OBS canvas)",
                      OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_STRING));
    for(int i:{18,12,0,1,2,19,20,21,22,3,9,10,4,23,5,11,8,13,14})slider(i);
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
    s.rock=read(24)*.01f;
    s.glass=read(25)*.01f;s.gravity=read(26)*.01f;s.recess=read(27)*.01f;
    auto finish=[&](const char *key,int maxId=8){return int(std::clamp<long long>(obs_data_get_int(v,key),0,maxId));};
    s.explode=read(28)*.01f;s.caps=read(29)*.01f;s.direction=read(30)*.01f;
    s.environment=s.mode==2?finish("studio_environment",4):0;
    s.shellFinish=finish("studio_shell");s.gripFinish=finish("studio_grips");
    s.keyFinish=finish("studio_keys");s.screenFinish=finish("studio_screen",3);
    s.reflectionSource=obs_data_get_string(v,"studio_source");
    s.live=read(18)*.01f;s.prints=read(19)*.01f;s.scratches=read(20)*.01f;
    s.flakes=read(21)*.01f;s.rubber=read(22)*.01f;s.spill=read(23)*.01f;
    const auto c=obs_data_get_int(v,"studio_sky");
    s.sky=Color(255,BYTE(c),BYTE(c>>8),BYTE(c>>16));
    // Presets offset the existing rig, preserving the user's fine adjustments.
    if(s.environment){
        const Color palette[]={s.sky,Color(255,255,153,87),Color(255,248,75,216),
                               Color(255,104,152,255),Color(255,250,250,255)};
        constexpr float rotation[]={0,-.93f,1.12f,.64f,-.21f};
        s.sky=palette[s.environment];
        s.azimuth+=rotation[s.environment];
        s.softness*=s.environment==4?1.6f:.68f;
        s.reflection=std::min(.46f,s.reflection*1.65f);
    }
    return s;
}
