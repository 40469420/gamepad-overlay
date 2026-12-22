struct LivingOptions {
    int water{},weather{},density{},level{},opacity{},bounce{};
    bool links{},equalizer{};
    int accumulation{};
    Color tint,signal;
    bool layer()const{return water || weather || links || equalizer;}
    bool active()const{return layer() || bounce;}
};

struct LivingScene {
    struct Deposit {float x{},y{},age{},radius{},vx{},vy{};bool loose{};};
    std::array<Deposit,180> deposits{};
    unsigned generation{};
    struct Pulse {Point from,to;double start{-10};};
    std::array<Pulse,8> pulses{};
    int next{},lastKey{-1};
    double lastPress{-10},rendered{-1};
    std::array<float,41> surface{},velocity{};
    Point input{};
    float slope{},speed{};
    std::array<WellScene::Fish,6> fish{};
    bool stocked{},dirty{true},playing{};
    std::array<std::array<Color,16>,2> light{};
    int sampledStyle[2]{};
    std::vector<BYTE> pixels,reef;
};

void livingDefaults(obs_data_t *v){
    obs_data_set_default_int(v,"living_level",58);
    obs_data_set_default_int(v,"living_opacity",86);
    obs_data_set_default_int(v,"living_tint",0xdac81a);
    obs_data_set_default_int(v,"living_density",55);
    obs_data_set_default_int(v,"living_signal",0xffec54);
}
LivingOptions livingSettings(obs_data_t *v){
    LivingOptions s;
    if(obs_data_get_bool(v,"float_layout"))return s;
    auto get=[&](const char *k,int lo,int hi){return int(std::clamp<long long>(obs_data_get_int(v,k),lo,hi));};
    s.water=get("living_water",0,2);s.weather=get("living_weather",0,2);
    s.density=get("living_density",1,100);s.level=get("living_level",10,95);
    s.opacity=get("living_opacity",1,100);s.bounce=get("living_bounce",0,100);
    s.accumulation=get("living_accumulation",0,100);
    s.equalizer=obs_data_get_bool(v,"music_equalizer");
    s.links=obs_data_get_bool(v,"living_links");
    s.tint=color(obs_data_get_int(v,"living_tint"));
    s.signal=color(obs_data_get_int(v,"living_signal"));
    return s;
}
void livingProperties(obs_properties_t *p){
    auto menu=[&](const char *key,const char *label,const char *a,const char *b){
        auto *m=obs_properties_add_list(p,key,label,OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
        obs_property_list_add_int(m,"Off",0);
        obs_property_list_add_int(m,a,1);obs_property_list_add_int(m,b,2);
    };
    menu("living_water","Inside the shell","Koi aquarium","Liquid");
    obs_properties_add_color(p,"living_tint","Water color");
    obs_properties_add_int_slider(p,"living_level","Fill level (%)",10,95,1);
    obs_properties_add_int_slider(p,"living_opacity","Water opacity (%)",1,100,1);
    menu("living_weather","Weather","Rain","Snow");
    obs_properties_add_int_slider(p,"living_density","Weather density (%)",1,100,1);
    obs_properties_add_int_slider(p,"living_accumulation","Weather accumulation (%)",0,100,1);
    obs_properties_add_int_slider(p,"living_bounce","Light from stick wells (%)",0,100,1);
    obs_properties_add_bool(p,"living_links","Light trails between buttons");
    obs_properties_add_color(p,"living_signal","Trail color");
}
template<class Show> void livingVisibility(obs_data_t *v,Show show){
    const auto s=livingSettings(v);
    const bool shell=!obs_data_get_bool(v,"float_layout");
    for(auto k:{"living_water","living_weather","living_bounce","living_links"})show("appearance",k,shell);
    for(auto k:{"living_tint","living_opacity"})show("appearance",k,s.water!=0);
    show("appearance","living_level",s.water==2);
    show("appearance","living_density",s.weather!=0);
    show("appearance","living_accumulation",s.weather!=0);
    show("appearance","music_equalizer",shell);
    show("appearance","living_signal",s.links);
}
