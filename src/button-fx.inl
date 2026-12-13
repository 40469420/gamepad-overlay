// Indices match XInput bits, with analog triggers in slots 16 and 17.
constexpr int fxKeys[]={12,13,14,15,0,1,2,3,8,9,16,17,6,7};
constexpr const char *fxNames[][18]={
 {"Up","Down","Left","Right","","","LS","RS","LB","RB","","","A","B","X","Y","LT","RT"},
 {"Up","Down","Left","Right","","","L3","R3","L1","R1","","","Cross","Circle","Square","Triangle","L2","R2"}};
constexpr const char *fxGroups[]={"D-pad","Stick clicks","Bumpers","Face buttons","Triggers"};
int fxGroup(int i){return i<4?0:i<8?1:i<12?2:i<16?3:4;}
int fxSelected(obs_data_t *v){
    auto id=obs_data_get_int(v,"fx_selected");
    for(int i:fxKeys)if(i==id)return i;
    return 12;
}
enum FxStyle {Normal,Depress,Ripple,Pulse,Afterglow,Shockwave,Spring,Sparks,Trace,Breathe,BuildHeat};
constexpr const char *fxStyles[]={"Default","Physical depression","Ripple","Pulse","Afterglow","Shockwave","Spring","Spark","Neon trace","Breathing","Heat buildup"};
constexpr const char *fxEnds[]={"Fade","Instant","Echo","Rebound"};
struct FxField {const char *key,*title;int value,lo,hi;};
constexpr FxField fxFields[]={
 {"style","Press animation",0,0,10},{"end","On release",0,0,3},
 {"primary","Primary",0xffdd87,0,0xffffff},{"secondary","Secondary",0xff83db,0,0xffffff},
 {"glow","Glow",0xffc184,0,0xffffff},{"power","Glow intensity (%)",45,0,100},
 {"speed","Speed (%)",100,25,300},{"duration","Duration (ms)",550,100,2500},
 {"size","Size (%)",100,20,200},{"opacity","Opacity (%)",100,0,100},
 {"depth","Press depth (%)",0,0,100}};
std::string fxKey(int i,const FxField &f){return "button_"+std::to_string(i)+"_"+f.key;}
using FxValues=std::array<int,std::size(fxFields)>;
FxValues fxRead(obs_data_t *v,int i){
    FxValues a{};
    for(size_t j=0;j<a.size();++j){
        auto &f=fxFields[j];
        auto n=obs_data_get_int(v,fxKey(i,f).c_str());
        if(f.hi==0xffffff)n&=0xffffff;
        a[j]=std::clamp(int(n),f.lo,f.hi);
    }
    return a;
}
void fxDefaults(obs_data_t *v){
    obs_data_set_default_int(v,"fx_selected",12);
    for(int i:fxKeys)for(auto &f:fxFields)
        obs_data_set_default_int(v,fxKey(i,f).c_str(),f.value);
}
void fxProperties(obs_properties_t *root){
    auto *list=obs_properties_create();
    for(int i:fxKeys)for(auto &f:fxFields){
        auto k=fxKey(i,f);
        if(f.hi==0xffffff)obs_properties_add_color(list,k.c_str(),f.title);
        else if(&f==fxFields || &f==fxFields+1){
            auto *p=obs_properties_add_list(list,k.c_str(),f.title,OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
            for(int j=0;j<=f.hi;++j)obs_property_list_add_int(p,&f==fxFields?fxStyles[j]:fxEnds[j],j);
        }else obs_properties_add_int_slider(list,k.c_str(),f.title,f.lo,f.hi,f.hi>300?10:1);
    }
    obs_properties_add_group(root,"button_fx","Button effects",OBS_GROUP_NORMAL,list);
}
struct FxConfig {
    int style{},release{};
    Color primary,secondary,glow;
    float intensity{},speed{},duration{.55f},size{},opacity{},depth{};
};
struct FxState {
    float clock{},tail{},pressure{},energy{},travel{};
    bool held{};
};
int bitIndex(unsigned bit){int i=0;while(bit>>=1)++i;return i;}
