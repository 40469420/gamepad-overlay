// Stable IDs keep the original LCD presets and saved overlays compatible.
constexpr int history_mode=7, album_mode=8, stack_mode=9;
constexpr int chat_mode=10,chat_layer=7,aquarium_layer=8,aquarium_id=11;
constexpr int lcd_ids[]={1,8,4,3,2,7,5,chat_mode,aquarium_id};
constexpr const char *lcd_names[]={"GIF","Album art","Visualizer","Spotify","Scrolling text","Input history","Battery","Twitch chat","Interactive aquarium"};
constexpr int lcd_count=int(std::size(lcd_ids));
struct LcdLayer {
    bool visible{};
    float x{},y{},scale{1},alpha{1};
};
// Per compositor, so the editor and the source never share scratch pixels.
struct LcdLens {
    struct Tap {int offset;float light;};
    std::vector<Tap> taps;
    std::vector<BYTE> source,dest;
    int w{},h{},cols{},rows{};
    float curvature{},bleed{};
};
using StackOrder=std::array<int,lcd_count>;
std::string lcd_key(int i,const char *suffix) {
    return "panel_"+std::to_string(i)+"_"+suffix;
}
StackOrder panel_order(obs_data_t *data) {
    StackOrder order{};
    bool seen[lcd_count]={};
    for(int i=0;i<lcd_count;++i){
        const auto key=lcd_key(i,"order");
        // Presets saved before the aquarium have no ninth slot.
        auto v=obs_data_has_user_value(data,key.c_str())?obs_data_get_int(data,key.c_str()):i;
        if(v<0 || v>=lcd_count || seen[v]){
            for(int j=0;j<lcd_count;++j)order[j]=j;
            break;
        }
        seen[v]=true;
        order[i]=int(v);
    }
    return order;
}
struct LcdOptions {
    StackOrder order{};
    std::array<LcdLayer,lcd_count> layers{};
    bool boot{},bar{true};
    bool glass{},holds{},albumColors{};
    int directions{},density{100};
    float bleed{},curvature{},artFade{};
    int saver{},logo{},history_size{6};
    float duration{2},delay{45},fade{.35f};
    std::wstring boot_file,logo_file;
    bool uses(int mode,int id) const {
        if(mode==6)return id==1||id==3;
        if(mode!=stack_mode)return mode==id;
        for(int i=0;i<lcd_count;++i)
            if(lcd_ids[i]==id)return layers[i].visible && layers[i].alpha>0;
        return false;
    }
};
LcdOptions panel_options(obs_data_t *data) {
    LcdOptions p;
    auto value=[&](const std::string &key,int low,int high){
        return int(std::clamp(obs_data_get_int(data,key.c_str()),(long long)low,(long long)high));
    };
    p.order=panel_order(data);
    for(int i=0;i<lcd_count;++i){
        auto &l=p.layers[i];
        l.visible=obs_data_get_bool(data,lcd_key(i,"on").c_str());
        l.x=value(lcd_key(i,"x"),-100,100)*.01f;
        l.y=value(lcd_key(i,"y"),-100,100)*.01f;
        l.scale=value(lcd_key(i,"size"),10,200)*.01f;
        l.alpha=value(lcd_key(i,"opacity"),0,100)*.01f;
    }
    p.boot=obs_data_get_bool(data,"panel_boot");
    p.bar=obs_data_get_bool(data,"album_bar");
    p.duration=value("boot_ms",500,15000)*.001f;
    p.delay=float(value("saver_seconds",1,600));
    p.fade=value("saver_fade",0,2000)*.001f;
    p.saver=value("panel_saver",0,4);
    p.logo=value("panel_logo",0,4);
    p.history_size=value("input_count",3,10);
    p.holds=obs_data_get_bool(data,"input_time");
    p.directions=value("input_arrows",0,3);
    p.glass=obs_data_get_bool(data,"glass_on");
    p.density=value("glass_density",40,100);
    p.bleed=value("glass_bleed",0,100)*.01f;
    p.curvature=value("glass_curve",0,100)*.01f;
    p.albumColors=obs_data_get_bool(data,"album_colors");
    p.artFade=value("album_fade",0,1500)*.001f;
    return p;
}
void panel_defaults(obs_data_t *v){
    obs_data_set_default_int(v,"boot_ms",2200);
    obs_data_set_default_int(v,"saver_seconds",45);
    obs_data_set_default_int(v,"saver_fade",350);
    obs_data_set_default_bool(v,"album_bar",true);
    obs_data_set_default_int(v,"input_count",6);
    obs_data_set_default_bool(v,"input_time",true);
    obs_data_set_default_int(v,"glass_density",100);
    obs_data_set_default_int(v,"glass_bleed",40);
    obs_data_set_default_int(v,"glass_curve",42);
    obs_data_set_default_int(v,"album_fade",420);
    for(int i=0;i<lcd_count;++i){
        obs_data_set_default_int(v,lcd_key(i,"order").c_str(),i);
        obs_data_set_default_bool(v,lcd_key(i,"on").c_str(),i==0||i==3);
        obs_data_set_default_int(v,lcd_key(i,"size").c_str(),i==6?32:100);
        obs_data_set_default_int(v,lcd_key(i,"opacity").c_str(),i==0?65:100);
        obs_data_set_default_int(v,lcd_key(i,"x").c_str(),i==6?32:0);
        obs_data_set_default_int(v,lcd_key(i,"y").c_str(),i==6?-30:0);
    }
}
void panel_fields(obs_properties_t *d) {
    auto list=[&](const char *k,const char *title){
        return obs_properties_add_list(d,k,title,OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    };
    auto *edit=list("panel_edit","LCD layer stack");
    for(int i=0;i<lcd_count;++i){
        obs_property_list_add_int(edit,lcd_names[i],i);
        auto slider=[&](const char *suffix,const char *title,int lo,int hi){
            obs_properties_add_int_slider(d,lcd_key(i,suffix).c_str(),title,lo,hi,1);
        };
        slider("x","Horizontal offset (%)",-100,100);
        slider("y","Vertical offset (%)",-100,100);
        slider("size","Layer scale (%)",10,200);
        slider("opacity","Layer opacity (%)",0,100);
    }
    obs_properties_add_bool(d,"album_bar","Album art progress bar");
    obs_properties_add_bool(d,"album_colors","Match controller to album colors");
    obs_properties_add_int_slider(d,"album_fade","Artwork fade (ms)",0,1500,20);
    obs_properties_add_int_slider(d,"input_count","Recent inputs",3,10,1);
    obs_properties_add_bool(d,"input_time","Show hold times");
    auto *arrows=list("input_arrows","Directional arrows");
    int index=0;
    for(auto item:{"D-pad","D-pad and left stick","D-pad and right stick","D-pad and both sticks"})
        obs_property_list_add_int(arrows,item,index++);
    obs_properties_add_bool(d,"glass_on","Curved LCD glass");
    obs_properties_add_int_slider(d,"glass_curve","Glass curvature (%)",0,100,1);
    obs_properties_add_int_slider(d,"glass_bleed","Backlight bleed (%)",0,100,1);
    obs_properties_add_int_slider(d,"glass_density","Pixel density (%)",40,100,1);
}
void panel_idle_fields(obs_properties_t *d){
    obs_properties_add_bool(d,"panel_boot","Boot animation on connection");
    obs_properties_add_path(d,"boot_file","Boot GIF (optional)",OBS_PATH_FILE,"GIF (*.gif)",nullptr);
    obs_properties_add_int_slider(d,"boot_ms","Boot duration (ms)",500,15000,100);
    auto *s=obs_properties_add_list(d,"panel_saver","Screensaver",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    int i=0;
    for(auto n:{"Off","Bouncing logo","Digital rain","Digital clock","Pulsing logo"})obs_property_list_add_int(s,n,i++);
    auto *l=obs_properties_add_list(d,"panel_logo","Boot and screensaver logo",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    i=0;
    for(auto n:{"Match controller","Xbox","PlayStation","OBS","Custom PNG"})obs_property_list_add_int(l,n,i++);
    obs_properties_add_path(d,"panel_png","Custom logo",OBS_PATH_FILE,"PNG (*.png)",nullptr);
    obs_properties_add_int_slider(d,"saver_seconds","Screensaver delay (seconds)",1,600,1);
    obs_properties_add_int_slider(d,"saver_fade","Sleep and wake fade (ms)",0,2000,50);
}
