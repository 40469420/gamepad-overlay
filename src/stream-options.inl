constexpr const char *widgetKeys[]={"tw_viewers","tw_uptime","tw_follower","tw_sub","tw_custom","tw_clock","tw_counter"};
constexpr const char *widgetTitles[]={"Live viewers","Stream uptime","Latest follower","Latest subscriber","Custom message","Local clock","Counter"};
constexpr int widgetCount=int(std::size(widgetKeys));
constexpr const char *reactionKeys[]={"tw_fx_sub","tw_fx_raid","tw_fx_bits","tw_fx_reward"};
constexpr const char *priorityKeys[]={"tw_priority_sub","tw_priority_raid","tw_priority_bits","tw_priority_reward"};
static_assert(std::size(priorityKeys)==twitch::ReactionCount);
static_assert(std::size(reactionKeys)==twitch::ReactionCount);
struct StreamOptions {
    LcdLayer placement[widgetCount];
    int mode{},font{13},durationChat{20},idle{15},shade{65};
    bool hideCommands{},hideBots{};
    std::wstring ignored;
    bool enabled{},alerts{},chat{},points{},engrave{};
    bool widgets[widgetCount]{};
    int reactions[twitch::ReactionCount]{};
    int priority[twitch::ReactionCount]{};
    int minRaid{},minBits{},clockStyle{},counterSource{},counterStart{};
    std::wstring counterLabel;
    bool reacts()const{return enabled && (chat || points || reactions[0] || reactions[1] || reactions[2]);}
    bool localCards()const{return widgets[4] || widgets[5] || widgets[6];}
    int interval{},duration{},cooldown{},rewardCooldown{};
    std::wstring reward,title,caption;
    Color color;
};
struct StreamView {
    uint64_t rotationOffset{};
    int card{-1};
    twitch::Chat feed;
    unsigned imageVersion{};
    uint64_t arrived{};
    double chatStart{};
    std::vector<std::pair<std::wstring,std::unique_ptr<Bitmap>>> icons;
    uint64_t chat{},serial{},chatReady{},rewardReady{},end{},next{},presses{};
    Color takeover;
    std::wstring engraving;
    float reveal{};
    int effect{},origin{-1};
    std::vector<twitch::Trigger> waiting;
    std::wstring title,value;
};
std::atomic<uint64_t> sampleStream{},widgetPreviewUntil{};
std::atomic<int> widgetPreview{-1};
void streamDefaults(obs_data_t *v){
    for(auto key:priorityKeys)obs_data_set_default_int(v,key,1);
    obs_data_set_default_int(v,"tw_interval",8);
    obs_data_set_default_int(v,"tw_fx_reward",4);
    obs_data_set_default_int(v,"tw_min_raid",1);
    obs_data_set_default_int(v,"tw_min_bits",1);
    obs_data_set_default_string(v,"tw_counter_label","COUNT");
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
    auto menu=[&](const char *key,const char *name,std::initializer_list<const char *> labels){
        auto m=obs_properties_add_list(p,key,name,OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
        int id=0;for(auto label:labels)obs_property_list_add_int(m,label,id++);
    };
    auto effect=[&](twitch::Reaction kind,const char *label){
        menu(reactionKeys[kind],label,{"Off","Pulse","Rainbow","Ice","Custom glow"});
    };
    effect(twitch::Subscription,"New subscription");
    toggle("tw_engrave","Engrave subscriber name on left grip");
    effect(twitch::Raid,"Incoming raid");
    slider("tw_min_raid","Minimum raid viewers",1,500);
    effect(twitch::Bits,"Bits");
    slider("tw_min_bits","Minimum Bits",1,1000);
    toggle("tw_points","Channel point reactions");
    field("tw_reward","Exact reward title");
    menu("tw_fx_reward","Reward effect",{"Off","Pulse","Rainbow","Ice","Custom glow","Color takeover (#RRGGBB)"});
    slider("tw_reward_wait","Reward cooldown (s)",0,300);
    obs_properties_add_color(p,"tw_color","Custom glow and fallback color");
    slider("tw_duration","Effect and alert duration (s)",2,30);
    const char *labels[]={"Subscription priority","Raid priority","Bits priority","Reward priority"};
    for(int i=0;i<twitch::ReactionCount;++i)menu(priorityKeys[i],labels[i],{"Low","Normal","High"});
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
    for(int i=0;i<widgetCount;++i){
        std::string prefix=widgetKeys[i];
        toggle(widgetKeys[i],widgetTitles[i]);
        if(i==4){field("tw_title","Card heading");field("tw_caption","Card text");}
        if(i==5)menu("tw_clock_style","Clock format",{"24 hour","24 hour with seconds","12 hour","12 hour with seconds"});
        if(i==6){
            field("tw_counter_label","Counter label");
            menu("tw_counter_source","Count",{"Manual","A / Cross presses","Face button presses",
                "Subscriptions","Incoming raids","Bits received","Reward redemptions"});
            slider("tw_counter_start","Starting value",0,999);
        }
        slider((prefix+"_size").c_str(),"Size (%)",35,175);
        slider((prefix+"_x").c_str(),"Horizontal position (%)",-50,50);
        slider((prefix+"_y").c_str(),"Vertical position (%)",-50,50);
    }
    slider("tw_interval","Seconds per card",3,60);
    obs_properties_add_group(props,"twitch","Twitch",OBS_GROUP_NORMAL,p);
}
