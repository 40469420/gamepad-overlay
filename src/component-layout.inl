constexpr int partCount=int(std::size(parts));
using PartOrder=std::array<int,partCount>;
// Painter's order in legacy presets, back to front. The UI lists the reverse.
constexpr PartOrder stockOrder={4,5,6,7,2,3,10,11,8,9,0,1};
std::string partKey(int i,const char *suffix=""){
    return std::string("float_")+parts[i].id+suffix;
}
// Old presets store the shoulder pair around a shared baseline.
float shoulderOffset(int i){return i==4 || i==5?-19.f:i==6 || i==7?15.f:0.f;}
struct ComponentLayout {
    PartOrder order=stockOrder;
    std::array<Point,partCount> centers{};
    std::array<bool,partCount> visible{},locked{};
    std::array<int,partCount> percent{},degrees{},group{};
    unsigned members(int i)const{
        unsigned mask=1u<<i;
        if(group[i])for(int j=0;j<partCount;j++)if(group[j]==group[i])mask|=1u<<j;
        return mask;
    }
    void place(Graphics &g,int i,Point origin)const{
        g.ResetTransform();
        g.TranslateTransform(centers[i].x,centers[i].y);
        if(degrees[i])g.RotateTransform(float(degrees[i]));
        if(percent[i]!=100)g.ScaleTransform(percent[i]*.01f,percent[i]*.01f);
        g.TranslateTransform(-origin.x,-origin.y);
    }
};
void componentDefaults(obs_data_t *v){
    obs_data_set_default_bool(v,"float_snap",true);
    for(int i=0;i<partCount;i++){
        obs_data_set_default_bool(v,partKey(i).c_str(),true);
        obs_data_set_default_int(v,partKey(i,"_x").c_str(),parts[i].x);
        obs_data_set_default_int(v,partKey(i,"_y").c_str(),parts[i].y);
        obs_data_set_default_int(v,partKey(i,"_size").c_str(),100);
        obs_data_set_default_int(v,partKey(i,"_order").c_str(),stockOrder[i]);
        obs_data_set_default_int(v,partKey(i,"_angle").c_str(),0);
        obs_data_set_default_int(v,partKey(i,"_group").c_str(),0);
        obs_data_set_default_bool(v,partKey(i,"_locked").c_str(),false);
    }
}
ComponentLayout readComponents(obs_data_t *v){
    ComponentLayout result;
    unsigned seen=0;
    for(int i=0;i<partCount;i++){
        const auto key=partKey(i);
        auto read=[&](const char *suffix,int lo,int hi){
            return int(std::clamp<long long>(obs_data_get_int(v,(key+suffix).c_str()),lo,hi));
        };
        result.visible[i]=obs_data_get_bool(v,key.c_str());
        result.centers[i]={float(read("_x",0,width)),read("_y",-15,height+19)+shoulderOffset(i)};
        result.percent[i]=read("_size",25,300);
        result.degrees[i]=read("_angle",-180,180);
        result.group[i]=read("_group",0,partCount);
        result.locked[i]=obs_data_get_bool(v,(key+"_locked").c_str());
        result.order[i]=read("_order",-1,partCount);
        if(result.order[i]>=0 && result.order[i]<partCount)seen|=1u<<result.order[i];
    }
    if(seen!=(1u<<partCount)-1)result.order=stockOrder;
    return result;
}
