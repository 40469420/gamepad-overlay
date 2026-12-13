constexpr const char *widgetKeys[]={"tw_viewers","tw_uptime","tw_follower","tw_sub","tw_custom"};
constexpr const char *widgetTitles[]={"Live viewers","Stream uptime","Latest follower","Latest subscriber","Custom card"};
struct StreamOptions {
    LcdLayer placement[5];
    int mode{},font{13},durationChat{20},idle{15},shade{65};
    bool hideCommands{},hideBots{};
    std::wstring ignored;
    bool enabled{},alerts{},chat{},points{};
    bool widgets[5]{};
    int interval{},duration{},cooldown{},rewardCooldown{};
    std::wstring reward,title,caption;
    Color color;
};
struct StreamView {
    int card{-1};
    twitch::Chat feed;
    unsigned imageVersion{};
    uint64_t arrived{};
    double chatStart{};
    std::vector<std::pair<std::wstring,std::unique_ptr<Bitmap>>> icons;
    uint64_t chat{},points{},chatReady{},rewardReady{},end{},sample{},next{};
    int effect{};
    std::wstring title,value;
};
std::atomic<uint64_t> sampleStream{},widgetPreviewUntil{};
std::atomic<int> widgetPreview{-1};
void streamDefaults(obs_data_t *v){
    obs_data_set_default_int(v,"tw_interval",8);
    for(auto k:widgetKeys)obs_data_set_default_int(v,(std::string(k)+"_size").c_str(),100);
    obs_data_set_default_int(v,"feed_font",13);
    obs_data_set_default_int(v,"feed_duration",20);
    obs_data_set_default_int(v,"feed_idle",15);
    obs_data_set_default_int(v,"feed_shade",65);
    obs_data_set_default_bool(v,"feed_commands",true);
    obs_data_set_default_bool(v,"feed_bots",true);
    obs_data_set_default_int(v,"tw_duration",6);
    obs_data_set_default_int(v,"tw_cooldown",30);
    obs_data_set_default_int(v,"tw_reward_wait",10);
    obs_data_set_default_int(v,"tw_color",0xff628a);
    obs_data_set_default_string(v,"tw_reward","Controller glow");
    obs_data_set_default_bool(v,"tw_alerts",true);
    obs_data_set_default_string(v,"tw_title","ON AIR");
    obs_data_set_default_string(v,"tw_caption","Thanks for watching");
}
void streamProperties(obs_properties_t *props){
    auto p=obs_properties_create();
    auto toggle=[&](const char *k,const char *s){obs_properties_add_bool(p,k,s);};
    auto field=[&](const char *k,const char *s){obs_properties_add_text(p,k,s,OBS_TEXT_DEFAULT);};
    auto slider=[&](const char *k,const char *s,int lo,int hi){obs_properties_add_int_slider(p,k,s,lo,hi,1);};

    toggle("tw_on","Enable Twitch");
    toggle("tw_alerts","Follow and subscription alerts");
    toggle("tw_chat","Chat · !pulse, !rainbow, !ice");
    slider("tw_cooldown","Chat cooldown (s)",1,300);
    toggle("tw_points","Channel point glow");
    field("tw_reward","Exact reward title");
    obs_properties_add_color(p,"tw_color","Reward color");
    slider("tw_reward_wait","Reward cooldown (s)",0,300);
    slider("tw_duration","Effect and alert duration (s)",2,30);
    toggle("panel_7_on","Show chat on LCD");
    auto list=obs_properties_add_list(p,"feed_mode","Chat display",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    obs_property_list_add_int(list,"Scrolling feed",0);
    obs_property_list_add_int(list,"Latest message",1);
    obs_property_list_add_int(list,"Horizontal ticker",2);
    slider("feed_font","Chat font size",9,22);
    slider("feed_duration","Message lifetime (s)",3,120);
    slider("feed_idle","Return to LCD after idle (s)",3,120);
    slider("feed_shade","Chat background opacity (%)",0,100);
    toggle("feed_commands","Hide !commands");
    toggle("feed_bots","Hide common bots");
    field("feed_ignore","Hide usernames (comma separated)");
    for(int i=0;i<5;++i){
        std::string prefix=widgetKeys[i];
        toggle(widgetKeys[i],widgetTitles[i]);
        slider((prefix+"_size").c_str(),"Size (%)",35,175);
        slider((prefix+"_x").c_str(),"Horizontal position (%)",-50,50);
        slider((prefix+"_y").c_str(),"Vertical position (%)",-50,50);
    }
    field("tw_title","Card heading");
    field("tw_caption","Card text");
    slider("tw_interval","Seconds per card",3,60);
    obs_properties_add_group(props,"twitch","Twitch",OBS_GROUP_NORMAL,p);
}
