// UI preferences are local to OBS, independent of source settings and presets.
Data baseline{nullptr,obs_data_release},candidate{nullptr,obs_data_release};
Data prefs{obs_data_create(),obs_data_release};
std::string configPath,hexKey,sampleKey;
std::vector<Data> redo;
std::vector<Str> headings,folded;
std::vector<DWORD> recent;
Str candidateName,hint;
bool comparing{},sampling{};
std::unique_ptr<Preview> thumbnail;
HWND tip{};
obs_property_t *hovered{};
void remember(){
    if(configPath.empty())return;
    RECT r{};
    if(!IsIconic(hwnd) && !IsZoomed(hwnd) && GetWindowRect(hwnd,&r)){
        obs_data_set_int(prefs.get(),"x",r.left);obs_data_set_int(prefs.get(),"y",r.top);
        obs_data_set_int(prefs.get(),"width",r.right-r.left);obs_data_set_int(prefs.get(),"height",r.bottom-r.top);
    }
    for(size_t i=0;i<recent.size();++i)
        obs_data_set_int(prefs.get(),("recent"+std::to_string(i)).c_str(),recent[i]);
    obs_data_save_json_pretty_safe(prefs.get(),configPath.c_str(),"tmp",nullptr);
}
void restore(RECT &r){
    baseline=copy(draft.get());
    if(!obs_current_module())return;
    char *file=obs_module_config_path("customizer.json");
    if(!file)return;
    configPath=file;bfree(file);
    auto dir=configPath.substr(0,configPath.find_last_of("/\\"));
    CreateDirectoryW(wide_string(dir.c_str()).c_str(),nullptr);
    Data saved(obs_data_create_from_json_file(configPath.c_str()),obs_data_release);
    if(!saved)return;
    prefs=std::move(saved);
    for(int i=0;i<7;i++){
        auto k="recent"+std::to_string(i);
        if(obs_data_has_user_value(prefs.get(),k.c_str()))recent.push_back(DWORD(obs_data_get_int(prefs.get(),k.c_str()))&0xffffff);
    }
    auto val=[&](const char *k){return LONG(std::clamp(obs_data_get_int(prefs.get(),k),-100000LL,100000LL));};
    if(val("width")<890 || val("height")<600)return;
    RECT old{val("x"),val("y"),val("x")+val("width"),val("y")+val("height")};
    MONITORINFO mi{sizeof(mi)};
    auto mon=MonitorFromRect(&old,MONITOR_DEFAULTTONULL);
    if(!mon||!GetMonitorInfoW(mon,&mi))return;
    auto area=mi.rcWork;
    LONG ww=std::min(val("width"),area.right-area.left),hh=std::min(val("height"),area.bottom-area.top);
    r.left=std::clamp(old.left,area.left,area.right-ww);r.top=std::clamp(old.top,area.top,area.bottom-hh);
    r.right=r.left+ww;r.bottom=r.top+hh;
}
bool pinned(const char *key){
    return obs_data_get_bool(prefs.get(),(std::string("pin_")+key).c_str());
}
void pin(obs_property_t *p){
    const char *k=obs_property_name(p);
    obs_data_set_bool(prefs.get(),(std::string("pin_")+k).c_str(),!pinned(k));panelRefresh();
}
void undoStep(bool forward){
    auto &from=forward?redo:history;
    auto &to=forward?history:redo;
    if(from.empty()||candidate)return;
    to.push_back(std::move(draft));draft=std::move(from.back());from.pop_back();
    selectedParts=0;
    changed();refresh(false);
}
void changeColor(const std::string &key,DWORD rgb){
    if(key.empty() || rgb==CLR_INVALID)return;
    snapshot();setNumber(key,rgb);
    recent.erase(std::remove(recent.begin(),recent.end(),rgb),recent.end());
    recent.insert(recent.begin(),rgb);if(recent.size()>7)recent.pop_back();
    changed();
}
bool acceptHex(Str s){
    if(!s.empty() && s.front()==L'#')s.erase(0,1);
    if(s.size()!=6 || s.find_first_not_of(L"0123456789ABCDEFabcdef")!=Str::npos)return false;
    unsigned long n=wcstoul(s.c_str(),nullptr,16);
    changeColor(hexKey,RGB(n>>16,n>>8,n));return true;
}
void inspect(Data preset,const std::string &path){
    thumbnail.reset();candidate=copy(preset.get());
    candidateName=PathFindFileNameW(wide_string(path.c_str()).c_str());
    thumbnail=std::make_unique<Preview>();thumbnail->still=true;
    thumbnail->submit(candidate.get());thumbnail->thread=std::thread(&Preview::run,thumbnail.get());
    scroll=0;panelRefresh();
}
void finishInspect(bool use){
    thumbnail.reset();
    if(use && candidate){snapshot();draft=std::move(candidate);selectedParts=0;changed();}
    else {candidate.reset();panelRefresh();}
}
void compare(bool pressed){
    if(comparing==pressed || !baseline)return;
    comparing=pressed;KillTimer(hwnd,2);pending=false;
    preview.submit(pressed?baseline.get():draft.get());refresh(false);
}
void summary(Graphics &g,float x,float &y,float span){
    auto *v=draft.get();
    auto line=[&](Str label,Str detail,int dest,int target=-1){
        box(g,{x,y,span,38},0xff29292e);
        text(g,label,{x+10,y,span*.61f,38},13,fg);
        text(g,detail,{x+span*.65f,y,span*.34f,38},12,muted,false,true);
        if(y>=56 && y<h-65)hits.push_back({{x,y,span,38},target<0?Nav:FxJump,target<0?dest:target});
        y+=44;
    };
    for(auto k:{"left_void","right_void","lcd_mode"}){
        if(!strcmp(k,"lcd_mode")&&!obs_data_get_bool(v,"lcd_enabled"))continue;
        auto *p=obs_properties_get(props.get(),k);if(!p)continue;
        for(size_t j=0;j<obs_property_list_item_count(p);++j)if(obs_property_list_item_int(p,j)==obs_data_get_int(v,k))
            line(wide_string(obs_property_list_item_name(p,j)),k[1]=='c'?L"LCD":k[0]=='l'?L"Left well":L"Right well",k[1]=='c'?Display:Wells);
    }
    if(!obs_data_get_bool(v,"float_layout")){
        auto s=livingSettings(v);
        if(s.water)line(s.water==1?L"Koi aquarium":L"Liquid",L"Shell",Appearance);
        if(s.weather)line(s.weather==1?L"Rain":L"Snow",L"Weather",Appearance);
        if(s.bounce)line(L"Light from stick wells",std::to_wstring(s.bounce)+L"%",Appearance);
    }
    for(int i:fxKeys){
        int style=fxRead(v,i)[0];
        if(style)line(wide_string(fxStyles[style]),wide_string(fxNames[pads110::isPS(v)][i]),ButtonFx,i);
    }
    for(auto &f:fields){
        auto type=obs_property_get_type(f.prop);auto k=obs_property_name(f.prop);
        if(!f.visible || (type!=OBS_PROPERTY_BOOL && type!=OBS_PROPERTY_GROUP) || !obs_data_get_bool(v,k))continue;
        if(f.page==Floating && type!=OBS_PROPERTY_GROUP)continue;
        Str detail=names[f.page];
        if(f.page==Effects){
            int n=int(obs_data_get_int(v,(std::string(k)+"_side").c_str()));
            detail=n==1?L"Left":n==2?L"Right":L"Both";
        }
        line(wide_string(obs_property_description(f.prop)),detail,f.page);
    }
}
obs_property_t *under(float x,float y){
    if(y<56 || y>h-64 || dropdown)return nullptr;
    for(auto it=hits.rbegin();it!=hits.rend();++it)if(it->prop && it->r.Contains(x,y))return it->prop;
    return nullptr;
}
void hideTip(){
    KillTimer(hwnd,3);hovered=nullptr;
    if(tip)ShowWindow(tip,SW_HIDE);
}
void showTip(){
    KillTimer(hwnd,3);
    POINT pt{};GetCursorPos(&pt);POINT local=pt;ScreenToClient(hwnd,&local);
    if(!hovered||under(local.x/scale,local.y/scale)!=hovered||GetCapture()||!tip)return;
    std::string k=obs_property_name(hovered);
    hint=wide_string(obs_property_description(hovered));
    const auto type=obs_property_get_type(hovered);
    if(k=="animation_fps")hint+=L"\nLimits redraws. Button presses still update immediately.";
    if(k=="effect_budget_ms")hint+=L"\nSlows animated well backgrounds when CPU drawing exceeds the target. Button response stays unchanged.";
    else if(k=="living_water")hint+=L"\nMove either stick to scatter fish or rock the water. Try Clear material for visible hardware.";
    else if(k=="living_level")hint+=L"\nSets the resting waterline. Stick flicks and button presses send waves across it.";
    else if(k=="living_weather")hint+=L"\nRain and snow follow the controller tilt. Weather works with or without water.";
    else if(k=="living_bounce")hint+=L"\nChoose an animated stick style. Its colors and movement light the surrounding shell.";
    else if(k=="living_links")hint+=L"\nPress buttons in sequence to send a traveling pulse between them.";
    else if(k=="studio_mode")hint+=L"\nFloating layouts use Classic. Apply sends your preview settings to OBS.";
    else if(k=="studio_zoom")hint+=L"\nAt 100% the entire shell fits. Higher values may crop the grips.";
    else if(k=="studio_source")hint+=L"\nGame Capture reflects the OBS layers behind the controller. Put it below the overlay. Hidden inputs stay off.";
    else if(k=="studio_spill")hint+=L"\nPerimeter and music colors illuminate the shell and stick wells.";
    else if(k=="well_spread")hint+=L"\nMove a stick toward the rim to send its color across the shell.";
    else if(k=="input_arrows")hint+=L"\nL and R identify the sticks. A plus sign joins simultaneous presses.";
    else if(k=="well_mix")hint+=L"\nStick direction selects the pigment. Faster movement releases more.";
    else if(k=="album_colors")hint+=L"\nUse the current album cover to color the perimeter and stick wells.";
    else if(k=="studio_perspective")hint+=L"\nSet to zero for an orthographic view without perspective distortion.";
    else if(k=="music_on")hint+=L"\nWorks with the LCD off. Floating layouts light the stick wells.";
    else if(k=="music_mix")hint+=L"\nChoose a music-only OBS track to exclude your mic and game.";
    else if(k=="music_band")hint+=L"\nSplit puts bass on the left, mids in the center and treble on the right.";
    else if(k=="music_sensitivity")hint+=L"\nRaise for quiet tracks. Lower if the lights stay bright between beats.";
    else if(k=="music_release")hint+=L"\nShort fades separate beats. Longer fades smooth the glow.";
    else if(k=="trail")hint+=L"\nHow long the stick path stays visible after movement.";
    else if(k=="well_line_width")hint+=L"\nScales Trail, Stick tension and Elastic tether lines on both sticks. 100% keeps the original thickness.";
    else if(k=="lcd_mode")hint+=L"\nUse Custom layers to combine GIFs, music, text and more.";
    else if(k=="tw_clock")hint+=L"\nUses the local Windows clock. Enable the main LCD to show cards.";
    else if(k=="tw_counter_source")hint+=L"\nButton counts belong to this source. Twitch totals are shared for this sign-in.";
    else if(k=="tw_interval")hint+=L"\nRotate enabled LCD cards. Alerts and active chat take priority.";
    else if(k=="tw_fx_bits")hint+=L"\nReconnect Twitch if your previous sign-in lacks Bits access.";
    else if(k=="tw_fx_reward")hint+=L"\nOnly the exact reward title triggers the selected effect.";
    else if(k=="tune_target")hint+=L"\nChoose a layer to edit for the selected stick or both.";
    else if(k=="shell_clarity")hint+=L"\nHigher values reveal more of the internal hardware.";
    else if(k=="ring_radius")hint+=L"\nVisual guide only. Your game deadzone stays unchanged.";
    else if(k=="slot")hint+=L"\nAuto follows the first available gamepad. Select a name to keep this source on one device.";
    else if(type==OBS_PROPERTY_COLOR && page==ButtonFx && query.empty())
        hint+=L"\nSelect a color to edit. Click its swatch to open the picker.";
    else if(type==OBS_PROPERTY_COLOR)hint+=L"\nClick the swatch for the picker or the code to edit HEX.";
    else if(type==OBS_PROPERTY_INT)hint+=L"\nRange  "+std::to_wstring(obs_property_int_min(hovered))+L" to "+std::to_wstring(obs_property_int_max(hovered));
    else if(type==OBS_PROPERTY_LIST)hint+=L"\nOpen to choose from "+std::to_wstring(obs_property_list_item_count(hovered))+L" options.";
    else if(type==OBS_PROPERTY_BOOL)hint+=obs_data_get_bool(draft.get(),k.c_str())?L"\nEnabled. Click to disable.":L"\nDisabled. Click to enable.";
    hint+=pinned(k.c_str())?L"\nRight-click to unpin":L"\nRight-click to pin";
    SetWindowTextW(tip,hint.c_str());
    RECT area{};GetWindowRect(hwnd,&area);
    int tw=int(333*scale),th=int(92*scale);
    SetWindowPos(tip,HWND_TOP,std::min<int>(pt.x+12,area.right-tw-16),pt.y+th+20<area.bottom?pt.y+18:pt.y-th-6,tw,th,SWP_NOACTIVATE|SWP_SHOWWINDOW);
}
