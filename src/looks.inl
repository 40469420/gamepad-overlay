// Appearance recipes use the same COLORREF and well IDs as saved OBS sources.
struct Look {
    const char *name;
    DWORD shell,accent,secondary;
    int material,well,trail;
};
constexpr Look looks[]={
    {"Factory",RGB(234,239,239),RGB(141,212,255),RGB(255,255,255),0,0,230},
    {"Midnight",RGB(37,40,47),RGB(235,242,255),RGB(150,180,219),0,0,320},
    {"Sakura",RGB(250,178,199),RGB(255,196,216),RGB(255,244,191),0,15,260},
    {"Cyberpunk",RGB(49,38,76),RGB(58,248,255),RGB(255,47,170),5,18,380},
    {"Arctic",RGB(204,229,255),RGB(153,250,255),RGB(178,153,255),6,17,310},
    {"Competitive",RGB(106,117,136),RGB(255,255,255),RGB(255,202,74),0,0,0},
    {"Retro",RGB(218,206,173),RGB(109,255,154),RGB(255,177,61),0,8,420},
    {"Stealth",RGB(48,51,58),RGB(168,184,208),RGB(92,108,128),1,0,180}
};

Data makeLook(obs_data_t *draft,int index){
    auto out=copy(draft);
    if(index<0 || index>=int(std::size(looks)))return out;
    const auto &look=looks[index];
    auto *v=out.get();
    auto num=[&](const char *key,long long value){obs_data_set_int(v,key,value);};
    auto flag=[&](const char *key,bool value){obs_data_set_bool(v,key,value);};
    const bool neon=index==3,ice=index==4,fast=index==5;
    // Keep controller selection, component positions, scaling, media paths and LCD layers.
    flag("skin_enabled",false);
    flag("float_layout",false);
    num("finish",0);num("material",look.material);num("shell",look.shell);
    num("left_void",look.well);num("right_void",look.well);
    num("trail",look.trail);num("accent",look.accent);
    flag("custom_glow",index!=0);num("glow_color",look.accent);
    flag("custom_face_colors",false);num("face_color_style",0);
    flag("xbox_grips",index==1 || index==7);
    num("grip_color",RGB(24,25,29));
    flag("internal_led",neon||ice);num("led_color",look.secondary);
    num("led_level",neon?85:37);num("shell_clarity",neon?93:62);
    num("resin_tint",ice?RGB(188,224,255):RGB(195,171,252));
    flag("rgb_edge",neon);num("perimeter_mode",2);
    num("edge_a",look.accent);num("edge_b",look.secondary);num("edge_speed",13);
    flag("reactive_shell",index==1 || index==2 || neon);
    flag("well_light",index==1 || ice || index==7);flag("light_trail",true);
    num("light_power",ice?56:30);num("light_width",26);
    flag("press_travel",!fast && index!=0);num("press_depth",42);num("press_response",55);
    flag("input_heat",false);flag("gyro_tilt",false);
        for(int i:fxKeys)num(fxKey(i,fxFields[0]).c_str(),0);
    for(int i=0;i<layer_count;i++){
        bool enabled=(i==trail_layer && look.trail) || (i==rim_impact && index>0 && !fast && index!=7)
            || (i==afterimage && neon) || (i==compass && index==6);
        flag(layer_keys[i],enabled);
        obs_data_unset_user_value(v,(std::string(layer_keys[i])+"_side").c_str());
    }
    for(int side=0;side<2;side++)for(int i=0;i<=layer_count;i++)if(i!=rim_impact)
        for(const auto &f:tuneFields)obs_data_unset_user_value(v,(tunePrefix(side,i)+f.key).c_str());
    flag("rim_linked",true);
    for(auto suffix:{"threshold","speed","duration","spread","cooldown","core_width","segments","trigger","scrape","release","speed_strength"})
        obs_data_unset_user_value(v,(std::string("rim_left_")+suffix).c_str());
    flag("rim_left_trail_color",false);num("rim_left_color",look.accent);
    num("rim_left_style",neon?3:index==6?4:1);num("rim_left_halo",neon?62:21);
    flag("rim_left_two_tone",neon||ice||index==2);num("rim_left_fade_color",look.secondary);
    return out;
}
