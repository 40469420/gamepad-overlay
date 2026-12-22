constexpr int pond=15, lastWell=25;
constexpr const char *newWells[]={"Koi Pond","Liquid Mercury","Aurora","Plasma Globe","Smoke Chamber",
    "Lava Lamp","Bioluminescence","Topographic","Digital Rain","Oscilloscope","Oil Slick"};
// The final tuning slot controls the well background. Rim has its own editor.
struct WellTune {
    Color a{255,104,217,255},b{255,255,151,85},halo{255,76,186,255};
    float power{},alpha{1},rate{1},density{1},sense{1},life{1};
    int blend{};
    bool custom{},palette{};
};
struct TuneField {const char *key,*label;int initial,lo,hi;};
constexpr TuneField tuneFields[]={
    {"palette","Colors",0,0,1},{"a","Primary",0xffd968,0,0xffffff},
    {"b","Secondary",0x5597ff,0,0xffffff},{"halo","Glow color",0xffba4c,0,0xffffff},
    {"power","Glow strength (%)",0,0,150},{"alpha","Opacity (%)",100,0,100},
    {"rate","Animation speed (%)",100,10,250},{"density","Density (%)",100,25,200},
    {"sense","Movement sensitivity (%)",100,0,250},{"life","Persistence (%)",100,10,300},
    {"blend","Blend mode",0,0,3}};
std::string tunePrefix(int side,int id){
    return "tune_"+std::to_string(side)+"_"+std::to_string(id)+"_";
}
void tuneProperties(obs_properties_t *sticks){
    auto list=[&](const char *key,const char *label){
        return obs_properties_add_list(sticks,key,label,OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    };
    auto *target=list("tune_target","Customize");
    obs_property_list_add_int(target,"Well background",layer_count);
    for(int i=0;i<layer_count;i++)if(i!=rim_impact)obs_property_list_add_int(target,layer_labels[i],i);
    for(int s=0;s<2;s++)for(int id=0;id<=layer_count;id++)if(id!=rim_impact){
        auto prefix=tunePrefix(s,id);
        for(auto &f:tuneFields){
            auto key=prefix+f.key;
            if(f.hi==0xffffff)obs_properties_add_color(sticks,key.c_str(),f.label);
            else if(f.hi<=3){
                auto *p=list(key.c_str(),f.label);
                if(f.hi==1){
                    obs_property_list_add_int(p,"Original",0);obs_property_list_add_int(p,"Custom gradient",1);
                }else{
                    int n=0;for(auto name:{"Normal","Add","Screen","Multiply"})obs_property_list_add_int(p,name,n++);
                }
            }else obs_properties_add_int_slider(sticks,key.c_str(),f.label,f.lo,f.hi,5);
        }
    }
}
void tuneDefaults(obs_data_t *v){
    obs_data_set_default_int(v,"tune_target",layer_count);
    for(int side=0;side<2;side++)for(int id=0;id<=layer_count;id++)if(id!=rim_impact)
        for(auto &f:tuneFields)obs_data_set_default_int(v,(tunePrefix(side,id)+f.key).c_str(),f.initial);
}
struct WellScene {
    struct Fish { Point pos{},vel{};float heading{},phase{}; };
    std::array<Fish,5> fish{};
    int stocked{};
    bool rimArmed{true};
    Point impact{};
    float splashAge{2},splashPower{};
    double clock{};
    Point focus{},velocity{},last{};
    float energy{},kick{},wake{},age{9};
    Point origin{};
    std::array<Point,64> history{};
    int next{},count{};
    double sample{},rendered{-1};
    int cachedStyle{-1};
    std::vector<DWORD> pixels,scratch;
    std::vector<BYTE> blur;
};
