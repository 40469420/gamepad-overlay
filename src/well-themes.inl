// Copy a well without moving its physical radius or the independent rim setup.
// Read both sides before writing to support a lossless swap and a single Undo.
void transferTheme(obs_data_t *v,int operation){
    auto transfer=[&](const std::string &a,const std::string &b,bool flag=false){
        auto read=[&](const char *k)->long long{return flag?obs_data_get_bool(v,k):obs_data_get_int(v,k);};
        auto write=[&](const char *k,long long value){
            if(flag)obs_data_set_bool(v,k,value!=0);else obs_data_set_int(v,k,value);
        };
        auto left=read(a.c_str()),right=read(b.c_str());
        if(operation!=0)write(a.c_str(),right);
        if(operation!=1)write(b.c_str(),left);
    };
    transfer("left_void","right_void");
    transfer("well_left_custom","well_right_custom",true);
    transfer("well_left_color","well_right_color");
    for(int i=0;i<=layer_count;i++){
        if(i==rim_impact)continue;
        for(auto &field:tuneFields){
            auto a=tunePrefix(0,i)+field.key,b=tunePrefix(1,i)+field.key;
            if(obs_data_has_user_value(v,a.c_str())||obs_data_has_user_value(v,b.c_str()))transfer(a,b);
        }
        if(i==layer_count)break;
        auto key=layer_keys[i];
        auto side=std::string(key)+"_side";
        if(!obs_data_get_bool(v,key))continue;
        auto mask=obs_data_get_int(v,side.c_str());
        if(mask!=1 && mask!=2)continue;
        if(operation==2)obs_data_set_int(v,side.c_str(),3-mask);
        else{
            obs_data_set_bool(v,key,mask==operation+1);
            obs_data_set_int(v,side.c_str(),0);
        }
    }
}
