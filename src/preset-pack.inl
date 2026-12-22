// A pack is a directory. The manifest records slot numbers and types only.
// Never use a filename supplied by the manifest to locate media.
Str packFile(size_t slot,int type){
    return L"media-"+std::to_wstring(slot)+(type==1?L".png":L".gif");
}
bool exportPack(obs_data_t *source,const Str &folder,unsigned selected){
    auto manifest=shareablePreset(source);
    obs_data_set_int(manifest.get(),"overlay_pack",1);
    unsigned media=0;
    if(!CreateDirectoryW(folder.c_str(),nullptr))return false;
    std::vector<Str> written;
    auto fail=[&]{
        for(auto &file:written)DeleteFileW(file.c_str());
        RemoveDirectoryW(folder.c_str());
        return false;
    };
    for(size_t i=0;i<std::size(presetAssets);++i){
        if(!(selected&(1u<<i)))continue;
        auto src=wide_string(obs_data_get_string(source,presetAssets[i].key));
        auto ext=PathFindExtensionW(src.c_str());
        unsigned type=!_wcsicmp(ext,L".png")?1:!_wcsicmp(ext,L".gif")?2:0;
        if(!type)return fail();
        auto dest=folder+L"\\"+packFile(i,type);
        if(!CopyFileW(src.c_str(),dest.c_str(),TRUE))return fail();
        written.push_back(dest);
        media|=type<<(2*i);
    }
    obs_data_set_int(manifest.get(),"overlay_media",media);
    if(!obs_data_save_json_pretty_safe(manifest.get(),utf8(folder+L"\\preset.json").c_str(),"tmp",nullptr))
        return fail();
    return true;
}
Data unpackPreset(Data input,const std::string &path){
    if(!input || !obs_data_has_user_value(input.get(),"overlay_pack"))return input;
    auto raw=obs_data_get_int(input.get(),"overlay_media");
    constexpr size_t slots=std::size(presetAssets);
    static_assert(slots<=16,"Two bits per portable media slot");
    if(obs_data_get_int(input.get(),"overlay_pack")!=1 || raw<0 || (raw>>(slots*2))!=0)
        return Data(nullptr,obs_data_release);
    auto out=shareablePreset(input.get());
    obs_data_unset_user_value(out.get(),"overlay_pack");
    obs_data_unset_user_value(out.get(),"overlay_media");
    auto folder=wide_string(path.c_str());
    folder.resize(folder.find_last_of(L"\\/")+1);
    for(size_t i=0;i<std::size(presetAssets);++i){
        int type=(raw>>(2*i))&3;
        if(!type)continue;
        if(type==3)return Data(nullptr,obs_data_release);
        auto file=folder+packFile(i,type);
        auto attrs=GetFileAttributesW(file.c_str());
        if(attrs!=INVALID_FILE_ATTRIBUTES && (attrs&FILE_ATTRIBUTE_REPARSE_POINT))
            return Data(nullptr,obs_data_release);
        obs_data_set_string(out.get(),presetAssets[i].key,utf8(file).c_str());
    }
    return out;
}
