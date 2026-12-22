// Appearance recipes use the same COLORREF and well IDs as saved OBS sources.
struct Look {
    const char *name;
    DWORD shell,accent,secondary;
    int material,well,trail;
    int water{},weather{},bounce{};
    bool links{};
};
constexpr Look looks[]={
    {"Factory",RGB(234,239,239),RGB(141,212,255),RGB(255,255,255),0,0,230},
    {"Midnight",RGB(37,40,47),RGB(235,242,255),RGB(150,180,219),0,0,320},
    {"Sakura",RGB(250,178,199),RGB(255,196,216),RGB(255,244,191),0,15,260},
    {"Cyberpunk",RGB(49,38,76),RGB(58,248,255),RGB(255,47,170),5,18,380},
    {"Arctic",RGB(204,229,255),RGB(153,250,255),RGB(178,153,255),6,17,310},
    {"Competitive",RGB(106,117,136),RGB(255,255,255),RGB(255,202,74),0,0,0},
    {"Retro",RGB(218,206,173),RGB(109,255,154),RGB(255,177,61),0,8,420},
    {"Stealth",RGB(48,51,58),RGB(168,184,208),RGB(92,108,128),1,0,180},
    {"Koi Aquarium",RGB(16,107,119),RGB(104,245,223),RGB(25,210,203),5,1,280,1},
    {"Blue Tide",RGB(41,72,160),RGB(157,214,255),RGB(57,118,255),5,1,300,2},
    {"Rainfall",RGB(28,43,64),RGB(138,204,255),RGB(97,142,210),0,1,220,0,1},
    {"Snowfall",RGB(33,48,76),RGB(214,246,255),RGB(106,177,248),0,2,240,0,2},
    {"Aurora Pulse",RGB(27,23,46),RGB(84,236,255),RGB(246,60,192),0,17,240,0,0,100,true},
    {"Porcelain",RGB(244,245,248),RGB(144,202,245),RGB(220,240,255),0,0,150},
    {"Obsidian",RGB(32,28,43),RGB(185,112,255),RGB(83,57,183),0,18,230},
    {"Aquarium",RGB(32,129,154),RGB(108,245,242),RGB(22,128,179),5,15,180,1},
    {"Titanium",RGB(154,164,178),RGB(235,248,255),RGB(122,175,214),2,16,180},
    {"Aurora",RGB(94,147,180),RGB(75,255,207),RGB(177,123,255),6,17,270},
    {"Crystal",RGB(184,208,244),RGB(142,208,255),RGB(243,174,249),5,1,200}
};
constexpr int studioLookStart=13;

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
    num("living_water",look.water);num("living_weather",look.weather);
    num("living_bounce",look.bounce);flag("living_links",look.links);
    if(look.water){
        num("shell_clarity",69);num("resin_tint",RGB(222,237,255));
        num("living_tint",look.secondary);num("living_level",60);
        num("living_opacity",look.water==1?94:78);
    }
    if(look.weather)num("living_density",83);
    if(look.links){
        num("living_signal",look.accent);num("right_void",4);flag("well_mix",true);
        num("well_ink_a",look.accent);num("well_ink_b",look.secondary);
    }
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
    for(auto key:{"studio_shell","studio_grips","studio_keys","studio_screen","studio_recess","studio_glass","studio_gravity","studio_rock"})
        obs_data_unset_user_value(v,key);
    if(index>=studioLookStart){
        struct Recipe {int shell,grip,keys,yaw,rough,reflect,spill,glass;};
        constexpr Recipe recipes[]={
            {1,1,2,-10,81,17,8,0},{2,4,2,17,24,36,62,34},
            {5,0,2,-15,40,25,28,42},{3,7,8,14,39,41,30,24},
            {6,5,2,-18,46,29,66,29},{2,5,6,12,20,43,47,67}
        };
        static_assert(std::size(recipes)+studioLookStart==std::size(looks));
        auto r=recipes[index-studioLookStart];
        num("studio_mode",2);num("studio_shell",r.shell);num("studio_grips",r.grip);num("studio_keys",r.keys);
        num("studio_yaw",r.yaw);num("studio_pitch",-9);num("studio_roll",0);num("studio_zoom",100);
        num("studio_rough",r.rough);num("studio_reflect",r.reflect);num("studio_spill",r.spill);
        num("studio_glass",r.glass);num("studio_gravity",55);num("studio_recess",52);num("studio_rock",29);
        flag("rgb_edge",index!=studioLookStart);num("perimeter_mode",1);
        flag("internal_led",index==17 || index==18);num("led_color",look.accent);
    }
    return out;
}
