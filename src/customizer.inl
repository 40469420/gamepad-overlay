// Included inside the renderer's anonymous namespace. The preview owns a separate
// Overlay and never writes to the live source until the dialog is accepted.
namespace customizer {
using Str=std::wstring;
using Data=std::unique_ptr<obs_data_t,decltype(&obs_data_release)>;
Data copy(obs_data_t *from=nullptr) {
    Data result(obs_data_create(),obs_data_release);
    defaults(result.get());
    if(from) obs_data_apply(result.get(),from);
    // Open retired standalone presets as a single visible layer.
    auto *v=result.get();
    const auto mode=obs_data_get_int(v,"lcd_mode");
    if(mode==2 || mode==4 || mode==5 || mode==history_mode || mode==album_mode){
        obs_data_set_int(v,"lcd_mode",stack_mode);
        for(int i=0;i<lcd_count;++i){
            obs_data_set_bool(v,lcd_key(i,"on").c_str(),lcd_ids[i]==mode);
            if(lcd_ids[i]!=mode) continue;
            obs_data_set_int(v,"panel_edit",i);
            for(auto key:{"x","y","size","opacity"})
                obs_data_set_int(v,lcd_key(i,key).c_str(),key[0]=='x'||key[0]=='y'?0:100);
        }
    }
    return result;
}
Data shareablePreset(obs_data_t *from) {
    auto result=copy(from);
    if(obs_data_get_int(result.get(),"slot")==padlink::remote)obs_data_unset_user_value(result.get(),"slot");
    for (auto key : {"skin","studio_map","lcd_gif","logo_gif","boot_file","panel_png","lcd_text","tw_on","tw_client","tw_reward","tw_title","tw_caption","tw_custom","feed_ignore","panel_7_on"})
        obs_data_unset_user_value(result.get(),key);
    for (auto key : icon_keys) obs_data_unset_user_value(result.get(),key);
    // Old scenes can also carry paths for retired options.
    for(auto *item=obs_data_first(result.get());item;obs_data_item_next(&item)){
        if(obs_data_item_gettype(item)!=OBS_DATA_STRING)continue;
        const char *value=obs_data_item_get_string(item);
        if(value && (strchr(value,'/') || strchr(value,'\\')))
            obs_data_item_set_string(&item,"");
    }
    return result;
}
std::string utf8(const Str &s) {
    std::string result(WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr),0);
    WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),result.data(),int(result.size()),nullptr,nullptr);
    return result;
}
#include "looks.inl"
#include "well-themes.inl"
constexpr UINT previewReady=WM_APP+151;
struct Preview {
    std::mutex mutex;
    std::condition_variable wake;
    Data pending{nullptr,obs_data_release};
    Point tilt{};
    std::vector<BYTE> pixels;
    bool stop{},connected{},failed{},dirty{},paused{},still{},fresh{};
    HWND target{};
    // Called under mutex. Coalesce frames until the UI consumes the latest one.
    void notify(){
        if(!std::exchange(dirty,true) && target)PostMessageW(target,previewReady,0,0);
    }
    void pause(bool value){
        std::lock_guard guard(mutex);
        paused=value;wake.notify_one();
    }
    std::thread thread;
    void submit(obs_data_t *settings) {
        auto snapshot=copy(settings);
        std::lock_guard guard(mutex);
        pending=std::move(snapshot);
        wake.notify_one();
    }
    void run() {
        using Clock=std::chrono::steady_clock;
        try {
            auto o=std::make_unique<Overlay>();
            o->previewOnly=true;
            auto last=Clock::now(),next=last;
            for (;;) {
                Data changes(nullptr,obs_data_release);
                {
                    std::unique_lock guard(mutex);
                    wake.wait_until(guard,next,[&]{return stop || pending;});
                    if(paused)wake.wait(guard,[&]{return stop || !paused;});
                    if(stop) break;
                    changes=std::move(pending);
                }
                if(changes){
                    update(o.get(),changes.get());
                    if(obs_data_has_user_value(changes.get(),"fx_demo")){
                        o->demoButton=fxSelected(changes.get());
                        o->fxState[o->demoButton]={};
                        o->demoTime=.48f;
                    }
                    int demo=int(obs_data_get_int(changes.get(),"panel_demo"));
                    if(demo==4)beginTransition(*o,true);
                    else if(demo){
                        o->idle_since=o->time-(demo==2?o->settings.panel.delay+1:0);
                        o->sleep_mix=0;o->starting=demo==1;
                        o->boot_gif.started=o->boot_at=o->time;
                    }
                }
                auto now=Clock::now();
                syncLayout(*o);
                advance_overlay(*o,std::min(.1f,std::chrono::duration<float>(now-last).count()));
                last=now;
                next=now+std::chrono::microseconds(33333);
                if(!o->frame_dirty && !o->transformDirty)continue;
                const bool paint=std::exchange(o->frame_dirty,false);
                o->transformDirty=false;
                if(paint){
                    // The UI, producer and pending frame rotate three buffers.
                    // No pixel copy or allocation while holding the UI lock.
                    o->pixels.resize(width*height*4);
                    paint_frame(*o);
                }
                std::lock_guard guard(mutex);
                connected=o->connected;
                tilt=o->tilt;
                if(paint){pixels.swap(o->pixels);fresh=true;}
                notify();
                if(still)return;
            }
        } catch(...) { std::lock_guard guard(mutex); failed=true;notify(); }
    }
    ~Preview() {
        {std::lock_guard guard(mutex); stop=true;}
        wake.notify_one();
        if(thread.joinable()) thread.join();
    }
};

enum Page {Appearance,Buttons,ButtonFx,Wells,Effects,Rim,Display,Lighting,Floating,Idle,Twitch,Presets,Pins,Active,Count};
constexpr const wchar_t *names[]={L"Appearance",L"Buttons",L"Button effects",L"Stick wells",L"Stick effects",L"Rim impact",
    L"LCD displays",L"Lighting",L"Floating components",L"Motion & idle",L"Twitch",L"Presets",L"Favorites",L"Active effects"};
constexpr const wchar_t *icons[]={L"\uE790",L"\uE7FC",L"\uE945",L"\uECCA",L"\uE945",L"\uE81E",L"\uE7F4",
    L"\uE706",L"\uE8FD",L"\uE708",L"\uE714",L"\uE8B7",L"\uE734",L"\uE9D9"};
int category(const std::string &group,const std::string &k) {
    if(k=="key_angle" || k=="tilt_glint")return Lighting;
    if(k=="pad_design" || k=="letter_style" || k=="cap_finish" || k.find("part_")==0)return Buttons;
    if(group=="button_fx")return ButtonFx;
    if(group=="twitch")return Twitch;
    if(group=="display") return Display;
    if(group=="activity") return Idle;
    if(group=="float_layout") return Floating;
    if(group=="stick_rim_impact") return Rim;
    if(group=="sticks") return k=="left"||k=="right"||k=="left_void"||k=="right_void" || k.find("well_left_")==0 || k.find("well_right_")==0 ? Wells:Effects;
    if(k.find("face_")!=std::string::npos || k.find("icon")!=std::string::npos) return Buttons;
    if(k.find("glow")!=std::string::npos || k.find("edge")!=std::string::npos ||
       k=="perimeter_mode" || k=="reactive_shell") return Lighting;
    return Appearance;
}
struct Field { obs_property_t *prop; int page; Str section; bool visible; };
constexpr const wchar_t *linkTargets[]={
    L"https://github.com/40469420/gamepad-overlay",L"https://x.com/Machixo",L"https://stick.adderall.pro"
};
enum Action {TransferTheme,ResetMapping,ShowPairing,ForgetPairing,TwConnect,TwForget,TwTest,TwActivate,TwCopy,TwRenew,TwRegister,TwPaste,TwCancel,FxJump,SelectFxColor,FxPick,FxDemo,FxCopy,FxPaste,FxGroup,FxClear,FxClearGroup,TuneView,TuneReset,OpenLink,ReleasePage,Scope,Nav,LayerRow,LayerSwitch,Demo,FieldClick,Clear,BadApple,Zoom,Background,Undo,Redo,Compare,Fold,Hex,Dropper,Swatch,Builtin,UsePreset,DiscardPreset,Reset,Apply,Cancel,Save,Load,Canvas,Scroll};
struct Hit {RectF r; Action action; int index{}; obs_property_t *prop{};};
constexpr DWORD fg=0xfff2f2f4, muted=0xffaaaab0, border=0xff39393e, dark=0xff171719;
void box(Graphics &g,RectF r,DWORD fill,float radius=6) {
    SolidBrush b{Color(fill)};
    if(radius<=0) g.FillRectangle(&b,r);
    else {GraphicsPath path; lcd_outline(path,r,std::min(radius,std::min(r.Width,r.Height)*.49f));g.FillPath(&b,&path);}
}
struct MenuText {
    std::array<std::array<std::unique_ptr<Font>,128>,3> fonts;
    void text(Graphics &g,const Str &s,RectF r,float size=14,DWORD col=fg,bool bold=false,bool center=false,bool symbol=false) {
    // Align glyphs to physical pixels, including at fractional monitor DPI.
    const auto state=g.Save();
    PointF corners[]={{r.X,r.Y},{r.GetRight(),r.GetBottom()}};
    g.TransformPoints(CoordinateSpaceDevice,CoordinateSpaceWorld,corners,2);
    const float pixels=std::round(size*(corners[1].Y-corners[0].Y)/r.Height);
    g.ResetTransform();
    r.X=std::round(corners[0].X);r.Y=std::round(corners[0].Y);
    r.Width=std::round(corners[1].X)-r.X;r.Height=std::round(corners[1].Y)-r.Y;
    auto &font=fonts[symbol?2:bold?1:0][std::clamp(int(pixels),1,127)];
    if(!font)font=std::make_unique<Font>(symbol?L"Segoe MDL2 Assets":L"Segoe UI",pixels,bold?FontStyleBold:FontStyleRegular,UnitPixel);
    StringFormat fmt;
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetAlignment(center?StringAlignmentCenter:StringAlignmentNear);
    fmt.SetTrimming(StringTrimmingEllipsisCharacter);
    SolidBrush b{Color(col)};
    g.DrawString(s.c_str(),-1,font.get(),r,&fmt,&b);
    g.Restore(state);
}
};
struct Editor : MenuText {
    bool tuning{};
    HWND hwnd{},search{},edit{};
    HFONT font{};
    HBRUSH brush=CreateSolidBrush(RGB(40,40,44));
    Data draft=copy();
    std::vector<Data> history;
    std::unique_ptr<obs_properties_t,decltype(&obs_properties_destroy)> props{customizer_fields(),obs_properties_destroy};
    Preview preview;
    std::vector<BYTE> shown;
    HDC back{};
    HBITMAP buffer{};
    HGDIOBJ original{};
    int bw{},bh{};
    size_t panelStart{},panelEnd{};
    void releaseBuffer(){
        if(back && original)SelectObject(back,original);
        if(buffer)DeleteObject(buffer);
        if(back)DeleteDC(back);
        buffer=nullptr;back=nullptr;original=nullptr;
    }
    void panelRefresh(){
        if(!hwnd)return;
        RECT r{LONG((w-right)*scale),0,LONG(std::ceil(w*scale)),LONG((h-64)*scale)};
        InvalidateRect(hwnd,&r,FALSE);
    }
    void submitLast(){
        if(!pending)return;
        KillTimer(hwnd,2);pending=false;preview.submit(draft.get());
    }
    void schedule(){
        if(!pending && hwnd){pending=true;SetTimer(hwnd,2,16,nullptr);}
    }
    std::vector<Field> fields;
    std::vector<Hit> hits;
    int page=Effects,scope{},background{},moving=-1;
    float scale=1,w=1180,h=740,side=222,right=394,scroll{},limit{},zoom=1;
    RectF viewport,controller;
    Hit drag{};
    int dragRow{-1},dropRow{-1};
    float listY{};
    FxValues clipboard{};
    int copied=-1,fxChannel=2;
    FxValues fxEditorValues(obs_data_t *v,int id){
        auto values=fxRead(v,id);
        if((values[0]==Depress || values[0]==Spring) && !obs_data_has_user_value(v,fxKey(id,fxFields[10]).c_str()))
            values[10]=int(std::clamp(obs_data_get_int(v,"press_depth"),1LL,100LL));
        return values;
    }
    void buttonAction(Action action,int index){
        int id=fxSelected(data());
        if(action==FxPick){
            obs_data_set_int(data(),"fx_selected",index);
            scroll=0;rebuild();refresh(false);return;
        }
        if(action==FxDemo){
            auto v=copy(data());obs_data_set_bool(v.get(),"fx_demo",true);
            KillTimer(hwnd,2);pending=false;preview.submit(v.get());return;
        }
        if(action==FxCopy){
            clipboard=fxEditorValues(data(),id);copied=id;refresh(false);return;
        }
        if(action==FxPaste && copied<0)return;
        snapshot();
        auto source=action==FxPaste?clipboard:fxEditorValues(data(),id);
        for(int i:fxKeys){
            if(i!=id && !((action==FxGroup || action==FxClearGroup) && fxGroup(i)==fxGroup(id)))continue;
            for(size_t j=0;j<source.size();++j){
                auto key=fxKey(i,fxFields[j]);
                if(action==FxClear || action==FxClearGroup)obs_data_unset_user_value(data(),key.c_str());
                else obs_data_set_int(data(),key.c_str(),source[j]);
            }
        }
        changed();
    }
    void reorder(int row,int dest){
        if(row==dest||row<0||dest<0||row>=lcd_count||dest>=lcd_count)return;
        auto order=panel_order(data());
        const int from=lcd_count-1-row,to=lcd_count-1-dest;
        const int id=order[from];
        for(int j=from;j!=to;){
            int next=j+(to>from?1:-1);
            order[j]=order[next];j=next;
        }
        order[to]=id;
        for(int i=0;i<lcd_count;++i)obs_data_set_int(data(),lcd_key(i,"order").c_str(),order[i]);
    }
    PointF offset;
    Str query;
    std::string editing;
    bool pending{};
    float scrollGrab{};
    obs_property_t *dropdown{};
    RectF menuBox{};
    int selected{},cursor{},first{},rows{},total{};
    static constexpr float rowHeight=33.f;
    void closeList(){
        if(!dropdown)return;
        dropdown=nullptr;
        panelRefresh();
    }
    int wheelRemainder{};
    void openList(Hit hit){
        wheelRemainder=0;
        total=int(obs_property_list_item_count(hit.prop));
        if(!total)return;
        dropdown=hit.prop;
        selected=-1;
        const auto value=obs_data_get_int(data(),obs_property_name(dropdown));
        for(int i=0;i<total;++i)
            if(obs_property_list_item_int(dropdown,i)==value)selected=i;
        const float below=h-74-hit.r.GetBottom(),above=hit.r.Y-61;
        const bool up=below<total*rowHeight+14 && above>below;
        rows=std::clamp(int(((up?above:below)-14)/rowHeight),1,total);
        const float height=rows*rowHeight+10;
        float width=page==ButtonFx && query.empty()?std::max(224.f,hit.r.Width):hit.r.Width;
        menuBox={std::min(hit.r.X,w-18-width),up?hit.r.Y-height-4:hit.r.GetBottom()+4,width,height};
        cursor=std::max(0,selected);
        first=std::clamp(cursor-rows/2,0,total-rows);
        panelRefresh();
    }
    int optionAt(float x,float y) const {
        float local=y-menuBox.Y-5;
        if(!menuBox.Contains(x,y)||local<0||local>=rows*rowHeight)return -1;
        return first+int(local/rowHeight);
    }
    int tuneId(){
        int n=int(obs_data_get_int(data(),"tune_target"));
        return n>=0 && n<=layer_count && n!=rim_impact?n:int(layer_count);
    }
    void setNumber(std::string key,long long value){
        obs_data_set_int(data(),key.c_str(),value);
        if(!scope && key.find("tune_0_")==0){
            key[5]='1';obs_data_set_int(data(),key.c_str(),value);
        }
    }
    bool showTune(const std::string &key){
        if(key.find("tune_")!=0 || key=="tune_target")return true;
        const int id=tuneId(),side=scope==2;
        auto prefix=tunePrefix(side,id);
        if(key.find(prefix)!=0)return false;
        auto field=key.substr(prefix.size());
        if(field=="a" || field=="b")return obs_data_get_int(data(),(prefix+"palette").c_str())!=0;
        if(field=="rate")return id==layer_count||id==radar||id==shockwaves||id==satellites||id==motion_blur||id==elastic||id==shedding;
        if(field=="density")return id==layer_count||id==chromatic||id==shockwaves||id==motion_blur||id==shedding||id==elastic||id==satellites||id==edge_light||id==trail_layer;
        if(field=="life")return id==layer_count||id==trail_layer||id==afterimage||id==shockwaves||id==motion_blur||id==elastic||id==shedding||id==satellites;
        if(field=="sense")return id==layer_count||id==tension||(id>=chromatic && id<trail_layer);
        if(field=="blend" && id==velocity_color)return false;
        return true;
    }
    void choose(int index){
        auto *p=dropdown;
        closeList();
        if(!p||index<0||index>=total||index==selected)return;
        snapshot();
        auto option=obs_property_list_item_int(p,index);
        int id=fxSelected(data());
        if(fxKey(id,fxFields[0])==obs_property_name(p) && (option==Depress || option==Spring)){
            auto depth=fxKey(id,fxFields[10]);
            if(!obs_data_has_user_value(data(),depth.c_str()))
                obs_data_set_int(data(),depth.c_str(),obs_data_get_int(data(),"press_depth"));
        }
        setNumber(obs_property_name(p),option);
        changed();
    }
    void scrollList(int delta,float x,float y){
        // Move the viewport directly. Keyboard navigation instead follows the cursor.
        wheelRemainder+=delta;
        const int steps=wheelRemainder/WHEEL_DELTA;
        wheelRemainder%=WHEEL_DELTA;
        if(!steps)return;
        const int next=std::clamp(first-steps,0,total-rows);
        if(next==first)return;
        first=next;
        const int hovered=optionAt(x,y);
        cursor=hovered>=0?hovered:std::clamp(cursor,first,first+rows-1);
        panelRefresh();
    }
    void navigate(int n){
        cursor=std::clamp(n,0,total-1);
        first=std::clamp(first,std::max(0,cursor-rows+1),std::min(cursor,total-rows));
        panelRefresh();
    }
    void drawList(Graphics &g){
        const float x=menuBox.X,y=menuBox.Y,width=menuBox.Width;
        box(g,{x-2,y+3,width+4,menuBox.Height+3},0x66000000,10);
        box(g,menuBox,0xff535359,8);
        box(g,{x+1,y+1,width-2,menuBox.Height-2},0xff27272b,7);
        Pen mark(Color(fg),1.7f);
        mark.SetStartCap(LineCapRound);mark.SetEndCap(LineCapRound);
        for(int j=0;j<rows;++j){
            int i=first+j;
            float top=y+5+j*rowHeight;
            if(i==cursor||i==selected)
                box(g,{x+5,top+1,width-12,rowHeight-2},i==cursor?0xff45454b:0xff35353a,5);
            text(g,wide_string(obs_property_list_item_name(dropdown,i)),
                 {x+16,top,width-54,rowHeight},14,i==selected?fg:0xffe0e0e3,i==selected);
            if(i==selected){
                float a=x+width-30,b=top+rowHeight/2;
                g.DrawLine(&mark,a,b,a+4,b+4);
                g.DrawLine(&mark,a+4,b+4,a+11,b-4);
            }
        }
        if(total>rows)box(g,{x+width-6,y+5+first*rows*rowHeight/total,3,rows*rows*rowHeight/total},0xff909096,1);
    }
    ~Editor(){releaseBuffer();if(font)DeleteObject(font);DeleteObject(brush);}
    auto data(){return draft.get();}
    #include "editor-tools.inl"
    void snapshot() {
        redo.clear();
        if(history.size()>=40) history.erase(history.begin());
        history.push_back(copy(data()));
    }
    void refresh(bool send=true) {
        if(send){schedule();panelRefresh();return;}
        if(hwnd)InvalidateRect(hwnd,nullptr,FALSE);
    }
    void collect(obs_properties_t *list,std::string group={},Str section={},bool visible=true) {
        for(auto *p=obs_properties_first(list);p;obs_property_next(&p)) {
            std::string k=obs_property_name(p);
            bool show=visible && obs_property_visible(p);
            auto type=obs_property_get_type(p);
            if(type==OBS_PROPERTY_GROUP) {
                const auto root=group.empty()?k:group;
                if(obs_property_group_type(p)==OBS_GROUP_CHECKABLE) {
                    fields.push_back({p,category(root,k),L"",show});
                    show=show && obs_data_get_bool(data(),k.c_str());
                }
                collect(obs_property_group_content(p),root,group.empty()?L"":wide_string(obs_property_description(p)),show);
            } else if(type!=OBS_PROPERTY_BUTTON) fields.push_back({p,category(group,k),section,show});
        }
    }
    unsigned deviceRevision{};
    #include "twitch-panel.inl"
    int deviceSelection=-2;
    void rebuild(){
        closeList();
        unsigned revision=pads110::revision.load();
        int selectedDevice=int(obs_data_get_int(data(),"slot"));
        if(deviceRevision!=revision || selectedDevice!=deviceSelection){
            deviceRevision=revision;deviceSelection=selectedDevice;
            auto *group=obs_properties_get(props.get(),"controller");
            if(group)pads110::populate(obs_properties_get(obs_property_group_content(group),"slot"),selectedDevice);
        }
        update_property_visibility(props.get(),nullptr,data());
        fields.clear();collect(props.get());
        const auto prefix=tunePrefix(scope==2,tuneId());
        fields.erase(std::remove_if(fields.begin(),fields.end(),[&](const Field &f){
            std::string k=obs_property_name(f.prop);
            return k.find("tune_")==0 && k!="tune_target" && k.find(prefix)!=0;
        }),fields.end());
        std::stable_partition(fields.begin(),fields.end(),[](const Field &field){
            return field.page==Effects && obs_property_get_type(field.prop)==OBS_PROPERTY_BOOL;
        });
    }
    void button(Graphics &g,RectF r,const Str &s,Action a,int i=0,bool primary=false) {
        box(g,r,primary?fg:0xff303035);
        text(g,s,r,14,primary?dark:fg,primary,true);
        hits.push_back({r,a,i});
    }
    std::vector<RectF> pattern;
    void drawPreview(Graphics &g) {
        const float mid=w-side-right;
        viewport={side,0,mid,h-64};
        const auto state=g.Save();
        g.SetClip(viewport);
        box(g,viewport,background==1?0xffd3d3d6:0xff131315,0);
        if(background==2) {
            SolidBrush b(Color(255,46,46,50));
            pattern.clear();
            for(int j=0;j<h/16;++j)for(int i=j%2;i<mid/16;i+=2)pattern.emplace_back(side+i*16.f,j*16.f,16.f,16.f);
            if(!pattern.empty())g.FillRectangles(&b,pattern.data(),int(pattern.size()));
        } else if(!background) {
            SolidBrush dot(Color(255,61,61,65));
            pattern.clear();
            for(float y=68;y<h-125;y+=17)for(float x=side+12;x<w-right;x+=17)pattern.emplace_back(x,y,1.2f,1.2f);
            if(!pattern.empty())g.FillRectangles(&dot,pattern.data(),int(pattern.size()));
        }
        float factor=std::min((mid-28)/800,(h-208)/520)*zoom;
        controller={side+(mid-800*factor)/2,(h-64-520*factor)/2,800*factor,520*factor};
        const DWORD ink=background==1?dark:fg;
        {
            Point t;bool failed,connected;
            {
                std::lock_guard guard(preview.mutex);
                if(std::exchange(preview.fresh,false))shown.swap(preview.pixels);
                preview.dirty=false;
                t=preview.tilt;failed=preview.failed;connected=preview.connected;
            }
            if(!shown.empty()) {
                Bitmap image(800,520,3200,PixelFormat32bppARGB,shown.data());
                auto saved=g.Save();
                g.ResetTransform();
                g.SetInterpolationMode(InterpolationModeBilinear);
                g.SetPixelOffsetMode(PixelOffsetModeHalf);
                Rect target(int(std::round(controller.X*scale)),int(std::round(controller.Y*scale)),
                            int(std::round(controller.Width*scale)),int(std::round(controller.Height*scale)));

                if (t.x || t.y) {
                    const float cx=target.X+target.Width*.5f, cy=target.Y+target.Height*.5f;
                    g.TranslateTransform(cx+7*t.x*target.Width/800,cy+9*t.y*target.Height/520);
                    g.RotateTransform(4*t.x);
                    g.TranslateTransform(-cx,-cy);
                }
                g.DrawImage(&image,target,0,0,800,520,UnitPixel);
                g.Restore(saved);
            } else text(g,failed?L"Preview unavailable":L"Preparing preview…",viewport,15,ink,false,true);
            box(g,{w-right-126,26,8,8},connected?0xff7cdaae:0xff888891,4);
            text(g,connected?L"Connected":L"Disconnected",{w-right-110,14,108,31},13,ink);
        }
        text(g,comparing?L"Original":L"Live preview",{side+19,13,171,34},19,ink,true);
        hits.push_back({viewport,Canvas});
        button(g,{side+mid/2-65,h-162,130,32},comparing?L"Original":L"Hold to compare",Compare,0,comparing);
        float x=side+mid/2-106;
        button(g,{x,h-119,38,34},L"−",Zoom,-1);
        button(g,{x+42,h-119,66,34},std::to_wstring(int(zoom*100+.5f))+L"%",Zoom,0);
        button(g,{x+112,h-119,38,34},L"+",Zoom,1);
        button(g,{x+154,h-119,58,34},background==1?L"Light":background==2?L"Grid":L"Dark",Background);
        g.Restore(state);
    }
    Str lanText;
    Str linkStatus(){
        auto s=pads110::remoteInput::readStatus();
        if(!s.paired)return L"Pair with Gamepad Sender on the gaming PC.";
        if(s.error)return L"UDP 47652 unavailable. Check other OBS copies.";
        if(!s.linked)return L"Waiting for Gamepad Sender on this network…";
        if(!s.pad)return L"Paired  ·  Waiting for a controller";
        wchar_t msg[128];
        swprintf_s(msg,L"Live   ·   %u ms RTT   ·   %u.%u%% loss",s.rtt,s.loss/10,s.loss%10);
        return msg;
    }
    #include "button-panel.inl"
    void drawPanel(Graphics &g) {
        const float x=w-right+18, span=right-36;
        text(g,query.empty()?names[page]:L"Search results",{x,10,span,39},21,fg,true);
        if(page==ButtonFx && query.empty()){
            int edited=0;
            for(int i:fxKeys)edited+=obs_data_get_int(data(),fxKey(i,fxFields[0]).c_str())!=0;
            if(edited){
                box(g,{x+span-88,28,5,5},fg,2.5f);
                text(g,std::to_wstring(edited)+L" custom",{x+span-78,14,78,32},13,muted);
            }
        }
        auto state=g.Save();
        g.SetClip(RectF(w-right,56,right,h-122));
        float y=61-scroll;
        Str previous;
        bool half=false;
        int count=0;
        auto visibleHit=[&](RectF r,obs_property_t *p,Action a=FieldClick){
            if(r.GetBottom()>56 && r.Y<h-66)hits.push_back({r,a,0,p});
        };
        headings.clear();
        bool collapsed=false;
        auto heading=[&](const Str &s){
            if(half){half=false;y+=43;}
            if(count)y+=9;
            Str id=std::to_wstring(page)+L"/"+s;
            collapsed=query.empty() && std::find(folded.begin(),folded.end(),id)!=folded.end();
            if(query.empty()){
                headings.push_back(id);
                hits.push_back({{x,y,span,28},Fold,int(headings.size()-1)});
                text(g,collapsed?L"+":L"\u2212",{x+span-30,y,30,28},15,muted,false,true);
            }
            text(g,s,{x,y,span-31,28},13,muted,true);y+=34;
        };
        const bool compactFx=page==ButtonFx && query.empty();
        if(compactFx){drawButtonPanel(g,x,y,span);++count;}
        if(page==Active && query.empty()){summary(g,x,y,span);++count;}
        if(page==Pins && query.empty()){
            text(g,L"Right-click a setting to pin or unpin it.",{x,y,span,31},13,muted);y+=40;
        }
        const auto twState=twitch::read();
        if(page==Twitch && query.empty())drawTwitch(g,twState,x,y,span);
        if(page==Presets && query.empty()) {
            text(g,L"Choose a look to preview",{x,y,span,26},15,fg,true);y+=31;
            float cell=(span-8)*.5f;
            for(int i=0;i<int(std::size(looks));++i){
                const auto &look=looks[i];
                RectF r(x+(i%2)*(cell+8),y+(i/2)*44,cell,38);
                auto name=wide_string(look.name);
                bool selected=candidate && candidateName==name;
                box(g,r,selected?0xff484850:0xff2b2b30,7);
                box(g,{r.X+9,r.Y+10,18,18},color(look.shell).GetValue(),9);
                box(g,{r.X+21,r.Y+19,10,10},color(look.accent).GetValue(),5);
                text(g,name,{r.X+38,r.Y,cell-39,38},13,fg,selected);
                if(r.GetBottom()>56 && r.Y<h-64)hits.push_back({r,Builtin,i});
            }
            y+=182;
            button(g,{x,y,cell,36},L"Save JSON",Save);
            button(g,{x+cell+8,y,cell,36},L"Browse JSON",Load);
            y+=46;
            if(candidate && thumbnail){
                text(g,candidateName,{x,y,span,30},14,fg,true);y+=34;
                float ht=span*.65f;
                box(g,{x,y,span,ht},0xff141418);
                {
                    std::lock_guard guard(thumbnail->mutex);
                    if(!thumbnail->pixels.empty()){
                        Bitmap pic(800,520,3200,PixelFormat32bppARGB,thumbnail->pixels.data());
                        g.DrawImage(&pic,RectF(x,y,span,ht));
                    }else text(g,thumbnail->failed?L"Preview unavailable":L"Preparing preview",{x,y,span,ht},14,muted,false,true);
                }
                y+=ht+10;
                button(g,{x,y,span*.48f,36},L"Dismiss",DiscardPreset);
                button(g,{x+span*.51f,y,span*.49f,36},L"Load preset",UsePreset,0,true);y+=44;
            }
            ++count;
        }
        if(page==Wells && query.empty()){
            const float cell=(span-8)/3;
            text(g,L"Copy style, effects and colors",{x,y,span,24},14,fg,true);y+=29;
            button(g,{x,y,cell,33},L"Left to right",TransferTheme,0);
            button(g,{x+cell+4,y,cell,33},L"Right to left",TransferTheme,1);
            button(g,{x+2*cell+8,y,cell,33},L"Swap",TransferTheme,2);
            y+=39;
            text(g,L"Size and rim settings stay in place.",{x,y,span,23},12,muted);y+=30;
        }
        if(page==Effects && query.empty()){
            const wchar_t *titles[]={L"Both sticks",L"Left",L"Right"};
            const float cell=(span-8)/3;
            for(int i=0;i<3;++i)
                button(g,{x+i*(cell+4),y,cell,34},titles[i],Scope,i,scope==i);
            y+=44;
            const float halfWidth=(span-4)/2;
            button(g,{x,y,halfWidth,32},L"Layers",TuneView,0,!tuning);
            button(g,{x+halfWidth+4,y,halfWidth,32},L"Customize",TuneView,1,tuning);
            y+=44;
        }
        if(!compactFx)for(auto &f:fields) {
            if(f.page==Twitch && twState.login.empty())continue;
            if(!f.visible || (query.empty() && page!=Pins && f.page!=page)) continue;
            if(query.empty() && page==Pins && !pinned(obs_property_name(f.prop)))continue;
            auto *p=f.prop;
            const char *key=obs_property_name(p);
            if(f.page==Twitch){
                bool hide=false;
                for(auto prefix:widgetKeys){
                    const std::string start=std::string(prefix)+"_";
                    if(!strncmp(key,start.c_str(),start.size())&&!obs_data_get_bool(data(),prefix))hide=true;
                }
                if(!strncmp(key,"feed_",5)&&!obs_data_get_bool(data(),"panel_7_on"))hide=true;
                if((!strcmp(key,"tw_title")||!strcmp(key,"tw_caption"))&&!obs_data_get_bool(data(),"tw_custom"))hide=true;
                if(hide)continue;
            }
            if(query.empty() && page==Effects && tuning!=(std::strncmp(key,"tune_",5)==0))continue;
            if(!showTune(key))continue;
            Str name=wide_string(obs_property_description(p));
            auto type=obs_property_get_type(p);
            Str group=f.section;
            if(!query.empty() || page==Pins){
                Str term=Str(names[f.page])+L" "+name;
                if(!query.empty() && !StrStrIW(term.c_str(),query.c_str()))continue;
                group=names[f.page];
            } else if(f.page==Effects) group=type==OBS_PROPERTY_BOOL || tuning?L"":L"Shared trail and radius";
            else if(f.page==Twitch){
                if(!strcmp(key,"tw_on"))group=L"Connection";
                else if(!strcmp(key,"tw_chat"))group=L"Viewer effects";
                else if(!strcmp(key,"panel_7_on"))group=L"LCD chat";
                else if(!strcmp(key,"tw_viewers"))group=L"LCD rotation";
                else group=previous;
            }
            else if(f.page==Idle){
                if(!strcmp(key,"studio_mode"))group=L"Studio rendering";
                else if(!strcmp(key,"animation_fps"))group=L"Performance";
                else if(!strcmp(key,"press_travel"))group=L"Button travel";
                else if(!strcmp(key,"gyro_tilt"))group=L"Controller tilt";
                else if(!strcmp(key,"well_light"))group=L"Stick reflections";
                else if(!strcmp(key,"auto_fade"))group=L"Idle behavior";
                else if(!strcmp(key,"input_heat"))group=L"Heatmap";
                else group=previous;
            }
            else if(f.page==Appearance)group=std::string(key)=="layout" || std::string(key)=="slot" || std::string(key)=="hide"?L"Controller":L"Shell";
            if(f.page==Display && query.empty() && page!=Pins){
                if(!strcmp(key,"panel_boot"))group=L"Startup and idle";
                else if(!strcmp(key,"logo_lcd"))group=L"Controller logo";
                else group=previous.empty()?L"LCD content":previous;
            }
            if(group!=previous){collapsed=false;if(!group.empty())heading(group);previous=group;}
            if(collapsed){++count;continue;}
            if(pinned(key) && page!=Pins)name=L"\u2605 "+name;
            ++count;
            if(!strcmp(key,"skin_map")){
                text(g,L"Shell texture",{x,y,span-106,30},14,fg,true);
                button(g,{x+span-104,y,104,30},L"Reset map",ResetMapping);
                y+=37;
            }
            if(std::string(key)=="tune_target"){
                const auto label=scope==1?L"Left stick":scope==2?L"Right stick":L"Both sticks";
                text(g,label,{x,y,span-140,31},14,fg,true);
                button(g,{x+span-128,y,128,31},L"Reset controls",TuneReset);
                y+=40;
            }
            if(std::string(key)=="panel_edit"){
                text(g,L"Layers   /   Front to back",{x,y,span,24},14,fg,true);y+=24;
                text(g,L"Drag to reorder. Select a row to edit.",{x,y,span,22},13,muted);y+=28;
                const auto order=panel_order(data());
                listY=y;
                for(int row=0;row<lcd_count;++row){
                    const int id=order[lcd_count-row-1];
                    const bool active=obs_data_get_int(data(),key)==id;
                    const bool on=obs_data_get_bool(data(),lcd_key(id,"on").c_str());
                    box(g,{x,y,span,33},active?0xff404047:0xff2a2a2f,5);
                    if(dropRow==row && dragRow!=row)box(g,{x,y+(row>dragRow?31.f:0.f),span,2},fg,1);
                    for(int j=0;j<3;++j)box(g,{x+10,y+12+j*4,12,1},muted,0);
                    text(g,wide_string(lcd_names[id]),{x+32,y,span-85,33},14,on?fg:muted,active);
                    box(g,{x+span-43,y+8,34,17},on?fg:0xff55555c,9);
                    box(g,{x+span-(on?24:41),y+10,13,13},on?dark:fg,7);
                    hits.push_back({{x,y,span-50,33},LayerRow,row});
                    hits.push_back({{x+span-50,y,50,33},LayerSwitch,id});
                    y+=37;
                }
                const int selected=std::clamp(int(obs_data_get_int(data(),key)),0,lcd_count-1);
                text(g,wide_string(lcd_names[selected])+L"  /  Transform",{x,y,span,28},13,muted,true);y+=34;
                continue;
            }

            if(!strcmp(key,"lcd_transition_ms")){
                button(g,{x,y,span,30},L"Preview transition",Demo,4);y+=37;
            }
            if(std::string(key)=="boot_ms"||std::string(key)=="saver_seconds"){
                const bool boot=std::string(key)=="boot_ms";
                button(g,{x,y,span-94,30},boot?L"Preview boot":L"Preview screensaver",Demo,boot?1:2);
                button(g,{x+span-88,y,88,30},L"Wake",Demo,3);
                y+=37;
            }
            const bool toggle=type==OBS_PROPERTY_BOOL || type==OBS_PROPERTY_GROUP;
            bool pair=toggle && page==Effects && f.page==Effects && query.empty();
            if(!pair && half){y+=43;half=false;}
            if(toggle){
                if(y>h-65 || y+40<56){half=pair && !half;if(!half)y+=43;continue;}
                float col=pair?span/2-8:span;
                float start=x+(half?span/2+8:0);
                bool on=obs_data_get_bool(data(),key);
                int selected=0;
                if(f.page==Effects && on) {
                    selected=int(obs_data_get_int(data(),(std::string(key)+"_side").c_str()));
                    if(scope && selected && scope!=selected)on=false;
                }
                text(g,name,{start,y,col-42,39},pair?13:14);
                box(g,{start+col-36,y+10,36,19},on?fg:0xff505055,10);
                if(selected && !scope)text(g,selected==1?L"L":L"R",{start+col-36,y+10,36,19},12,dark,true,true);
                else box(g,{start+col-(on?18:34),y+12,15,15},on?dark:0xffbabac1,8);
                visibleHit({start,y,col,40},p);
                half=pair && !half;
                if(!half)y+=43;
                continue;
            }
            if(type==OBS_PROPERTY_FLOAT || type==OBS_PROPERTY_INT) {
                if(y>h-65 || y+56<56){y+=64;continue;}
                bool real=type==OBS_PROPERTY_FLOAT;
                double v=real?obs_data_get_double(data(),key):double(obs_data_get_int(data(),key));
                double lo=real?obs_property_float_min(p):obs_property_int_min(p);
                double hi=real?obs_property_float_max(p):obs_property_int_max(p);
                wchar_t buf[40];swprintf_s(buf,real?L"%.1f":L"%.0f",v);
                text(g,name,{x,y,span-58,26},13);
                text(g,buf,{x+span-54,y,54,26},13,fg,true,true);
                float pos=float(std::clamp((v-lo)/(hi-lo),0.,1.))*(span-14);
                box(g,{x+7,y+38,span-14,4},0xff505055,2);
                if(pos>0)box(g,{x+7,y+38,pos,4},fg,2);
                box(g,{x+pos,y+33,14,14},fg,7);
                visibleHit({x+7,y+26,span-14,29},p);y+=64;
                continue;
            }
            if(type==OBS_PROPERTY_COLOR){
                if(y>h-65 || y+80<56){y+=84;continue;}
                auto c=DWORD(obs_data_get_int(data(),key));
                wchar_t hex[10];swprintf_s(hex,L"#%02X%02X%02X",GetRValue(c),GetGValue(c),GetBValue(c));
                text(g,name,{x,y,span-128,44});
                box(g,{x+span-124,y+4,124,36},0xff303034);
                box(g,{x+span-116,y+11,22,22},color(c).GetValue(),4);
                text(g,hex,{x+span-84,y,84,44},14);
                visibleHit({x,y,span-90,44},p);
                visibleHit({x+span-88,y+4,86,36},p,Hex);
                visibleHit({x,y+47,96,28},p,Dropper);
                box(g,{x,y+47,96,28},0xff333338);
                text(g,sampling && sampleKey==key?L"Pick a pixel":L"Eyedropper",{x,y+47,96,28},12,fg,false,true);
                for(size_t j=0;j<recent.size();++j){
                    RectF chip(x+106+j*29,y+49,24,24);
                    box(g,chip,color(recent[j]).GetValue(),5);
                    hits.push_back({chip,Swatch,int(j),p});
                }
                y+=84;continue;
            }
            if (type==OBS_PROPERTY_PATH && std::string(key)=="lcd_gif") {
                RectF preset(x+65,y,90,23);
                box(g,preset,0xff414147,5);
                text(g,L"Bad Apple",preset,13,0xffffffff,false,true);
                visibleHit(preset,p,BadApple);
            }
            text(g,name,{x,y,span,25},13,muted);
            y+=27;
            RectF r(x,y,span,36);box(g,r,0xff2b2b30);
            Str value;
            if(type==OBS_PROPERTY_LIST) {
                for(size_t j=0;j<obs_property_list_item_count(p);++j)
                    if(obs_property_list_item_int(p,j)==obs_data_get_int(data(),key))value=wide_string(obs_property_list_item_name(p,j));
                const bool opened=dropdown==p;
                if(opened){
                    box(g,r,0xff898990);
                    box(g,{x+1,y+1,span-2,34},0xff333338,5);
                }
                const float tx=x+span-19,ty=y+18,d=opened?-2.f:2.f;
                Pen chevron(Color(0xffdedee2),1.5f);
                g.DrawLine(&chevron,tx-5,ty-d,tx,ty+d);
                g.DrawLine(&chevron,tx,ty+d,tx+5,ty-d);
            } else {
                value=wide_string(obs_data_get_string(data(),key));
                if(type==OBS_PROPERTY_PATH){
                    value=value.empty()?L"Choose file…":PathFindFileNameW(value.c_str());
                    text(g,L"×",{x+span-35,y,35,36},19,muted,false,true);
                    visibleHit({x+span-35,y,35,36},p,Clear);
                    r.Width-=35;
                }
            }
            text(g,value,{x+11,y,span-49,36});
            visibleHit(r,p);y+=49;
            if(!strcmp(key,"slot") && obs_data_get_int(data(),key)==padlink::remote){
                lanText=linkStatus();
                text(g,lanText,{x,y,span,23},13,fg,true);y+=29;
                bool paired=pads110::remoteInput::readStatus().paired;
                button(g,{x,y,paired?span-98:span,32},paired?L"Show pairing code":L"Create pairing code",ShowPairing,0,true);
                if(paired)button(g,{x+span-90,y,90,32},L"Forget",ForgetPairing);
                y+=40;
                text(g,L"One pairing per Windows account. Apply to use in OBS.",{x,y,span,21},12,muted);
                y+=29;
            }
        }
        if(!count && (page!=Twitch || !query.empty()))text(g,page==Pins && query.empty()?L"No favorites visible in this configuration.":L"No matching settings",{x,y,span,32},14,muted);
        if(half)y+=43;
        limit=std::max(0.f,y+scroll-h+83);
        if(limit>0) {
            float track=h-139,thumb=track*track/(track+limit);
            box(g,{w-7,60+(track-thumb)*scroll/limit,4,thumb},0xff77777d,2);
            hits.push_back({{w-13,60,13,track},Scroll});
        }
        g.Restore(state);
    }
    void draw(Graphics &g) {
        g.ScaleTransform(scale,scale);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.Clear(Color(0xff1d1d20));
        hits.clear();
        box(g,{0,0,side,h},dark,0);
        box(g,{15,15,side-30,36},0xff28282c);
        text(g,L"⌕",{21,13,23,36},21,muted);
        const bool updateAvailable=has_overlay_update();
        const float spacing=std::min(48.f,(h-(updateAvailable?185:140))/Count);
        for(int i=0;i<Count;++i) {
            float y=66+i*spacing;
            RectF r(10,y,side-20,std::min(40.f,spacing-1));
            bool active=query.empty() && page==i;
            if(active){
                box(g,r,0xff37373b,7);
                box(g,{10,y+(r.Height-20)*.5f,3,20},fg,1.5f);
            }
            text(g,icons[i],{20,y,25,r.Height},16,active?fg:muted,false,true,true);
            text(g,names[i],{52,y,side-58,r.Height},15,active?fg:0xffccccd0,active);
            hits.push_back({r,Nav,i});
        }
        drawPreview(g);
        panelStart=hits.size();
        drawPanel(g);
        panelEnd=hits.size();
        if(updateAvailable)button(g,{13,h-110,side-26,33},L"Update available",ReleasePage);
        box(g,{0,h-64,w,64},dark,0);
        box(g,{0,h-64,w,1},border,0);
        if(page<Presets && query.empty() && (page!=Twitch || !twitch::read().login.empty()))button(g,{16,h-49,125,35},page==ButtonFx?L"Reset button FX":L"Reset section",Reset);
        else text(g,L"Gamepad Overlay",{17,h-49,130,35},13,muted,true);
        button(g,{151,h-49,73,35},L"Undo",Undo);
        button(g,{231,h-49,73,35},L"Redo",Redo);
        const float linkX=(w-304)/2;
        button(g,{linkX,h-49,99,35},L"GitHub  ↗",OpenLink,0);
        button(g,{linkX+107,h-49,85,35},L"X  ↗",OpenLink,1);
        button(g,{linkX+200,h-49,104,35},L"Website  ↗",OpenLink,2);
        button(g,{w-222,h-49,94,35},L"Cancel",Cancel);
        button(g,{w-115,h-49,98,35},L"Apply",Apply,0,true);
        if(dropdown)drawList(g);
    }
    std::string file(bool save=false,bool preset=false,bool png=false) {
        wchar_t path[4096]{};
        OPENFILENAMEW of{sizeof(of)};
        of.hwndOwner=hwnd;
        of.lpstrFile=path;of.nMaxFile=4096;
        of.lpstrFilter=preset?L"Settings (*.json)\0*.json\0":png?L"PNG\0*.png\0":L"GIF\0*.gif\0";
        of.lpstrDefExt=preset?L"json":nullptr;
        of.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
        return (save?GetSaveFileNameW(&of):GetOpenFileNameW(&of))?utf8(path):"";
    }
    void commitEdit() {
        if(!hexKey.empty()){
            wchar_t buf[32]{};GetWindowTextW(edit,buf,32);
            if(!acceptHex(buf))MessageBeep(MB_ICONWARNING);
            hexKey.clear();ShowWindow(edit,SW_HIDE);panelRefresh();return;
        }
        if(editing.empty())return;
        wchar_t buf[2048]{};
        GetWindowTextW(edit,buf,2048);
        snapshot();obs_data_set_string(data(),editing.c_str(),utf8(buf).c_str());
        editing.clear();ShowWindow(edit,SW_HIDE);refresh();
    }
    void changed(){
        rebuild();refresh();
    }
    void slider(obs_property_t *p,float x) {
        const char *key=obs_property_name(p);
        bool real=obs_property_get_type(p)==OBS_PROPERTY_FLOAT;
        double lo=real?obs_property_float_min(p):obs_property_int_min(p);
        double hi=real?obs_property_float_max(p):obs_property_int_max(p);
        double step=real?obs_property_float_step(p):obs_property_int_step(p);
        double v=std::clamp(lo+step*std::round((x-drag.r.X)/drag.r.Width*(hi-lo)/step),lo,hi);
        if(real?obs_data_get_double(data(),key)==v:obs_data_get_int(data(),key)==int(v))return;
        if(real)obs_data_set_double(data(),key,v);else setNumber(key,int(v));
        for(int i=0;i<5;++i){
            const auto prefix=std::string(widgetKeys[i])+"_";
            if(!strncmp(key,prefix.c_str(),prefix.size())){
                widgetPreview=i;widgetPreviewUntil=GetTickCount64()+3500;break;
            }
        }
        schedule();panelRefresh();
    }
    void field(Hit hit,float x){
        auto *p=hit.prop;
        const char *k=obs_property_name(p);
        switch(obs_property_get_type(p)){
        case OBS_PROPERTY_BOOL:case OBS_PROPERTY_GROUP:
            snapshot();
            if(std::string(k).find("stick_")==0 && std::string(k)!="stick_rim_impact") {
                const auto side=std::string(k)+"_side";
                const int old=int(obs_data_get_int(data(),side.c_str()));
                const bool active=obs_data_get_bool(data(),k);
                int mask=active ? (old ? old:3) : 0;
                mask=scope ? (mask^scope) : (mask==3 ? 0:3);
                obs_data_set_bool(data(),k,mask!=0);
                obs_data_set_int(data(),side.c_str(),mask==3?0:mask);
            } else obs_data_set_bool(data(),k,!obs_data_get_bool(data(),k));
            break;
        case OBS_PROPERTY_FLOAT:case OBS_PROPERTY_INT:
            snapshot();drag=hit;SetCapture(hwnd);slider(p,x);return;
        case OBS_PROPERTY_COLOR:{
            static COLORREF custom[16]{};
            CHOOSECOLORW c{sizeof(c)};c.hwndOwner=hwnd;c.lpCustColors=custom;
            c.rgbResult=COLORREF(obs_data_get_int(data(),k))&0xffffff;
            c.Flags=CC_RGBINIT|CC_FULLOPEN;
            if(!ChooseColorW(&c))return;
            changeColor(k,c.rgbResult);return;}
        case OBS_PROPERTY_LIST:openList(hit);return;
        case OBS_PROPERTY_PATH:{
            std::string path;
            if(hit.action==BadApple) {
                char *asset=obs_module_file("bad-apple.gif");
                if(!asset){
                    MessageBoxW(hwnd,L"Copy bad-apple.gif into the gamepad-overlay data folder.",L"Bad Apple",MB_OK|MB_ICONWARNING);
                    return;
                }
                snapshot();
                obs_data_set_string(data(),k,asset);
                bfree(asset);
                obs_data_set_bool(data(),"lcd_enabled",true);
                if(obs_data_get_int(data(),"lcd_mode")==stack_mode)obs_data_set_bool(data(),"panel_0_on",true);
                else if(obs_data_get_int(data(),"lcd_mode")!=6)obs_data_set_int(data(),"lcd_mode",1);
                for(auto name:{"lcd_fit","lcd_pan_x","lcd_pan_y"})obs_data_set_int(data(),name,0);
                break;
            }
            if(hit.action!=Clear) {
                if(std::string(k)=="skin"){
                    wchar_t buf[4096]{};
                    OPENFILENAMEW of{sizeof(of)};of.hwndOwner=hwnd;of.lpstrFile=buf;of.nMaxFile=4096;
                    of.lpstrFilter=L"Shell images\0*.png;*.gif\0";of.Flags=OFN_NOCHANGEDIR|OFN_FILEMUSTEXIST;
                    if(GetOpenFileNameW(&of))path=utf8(buf);
                }else path=file(false,false,std::string(k).find("icon_")==0 || std::string(k)=="panel_png" || std::string(k)=="studio_map");
                if(path.empty())return;
            }
            snapshot();obs_data_set_string(data(),k,path.c_str());if(!strcmp(k,"skin"))obs_data_set_bool(data(),"skin_enabled",true);break;}
        case OBS_PROPERTY_TEXT:
            editing=k;
            MoveWindow(edit,int(hit.r.X*scale),int(hit.r.Y*scale),int(hit.r.Width*scale),int(hit.r.Height*scale),TRUE);
            SetWindowTextW(edit,wide_string(obs_data_get_string(data(),k)).c_str());
            ShowWindow(edit,SW_SHOW);SetFocus(edit);return;
        default:return;
        }
        changed();
    }
    void pickPage(int next) {
        if(candidate && next!=Presets)finishInspect(false);
        if(next==Twitch)twitch::restore();
        page=next;scroll=0;query.clear();SetWindowTextW(search,L"");refresh(false);
    }
    void canvas(float x,float y) {
        const float u=(x-controller.X)*800/controller.Width,v=(y-controller.Y)*520/controller.Height;
        if(page==ButtonFx && query.empty()){
            const bool ps=pads110::isPS(data());
            const bool floating=obs_data_get_bool(data(),"float_layout");
            int best=-1;float distance=1;
            auto target=[&](int id,int part,float x,float y,float dx,float dy,float rx,float ry){
                if(floating){
                    auto key=std::string("float_")+parts[part].id;
                    if(!obs_data_get_bool(data(),key.c_str()))return;
                    x=float(obs_data_get_int(data(),(key+"_x").c_str()));
                    y=float(obs_data_get_int(data(),(key+"_y").c_str()));
                }
                float d=std::hypot((u-x-dx)/rx,(v-y-dy)/ry);
                if(d<=distance){distance=d;best=id;}
            };
            for(int j=0;j<4;++j){
                float dx=j==1?1.f:j==2?-1.f:0.f,dy=j==0?1.f:j==3?-1.f:0.f;
                target(12+j,2,ps?623:589,ps?193:196,dx*(ps?55:50),dy*(ps?52:47),31,31);
                target(j==0?1:j==1?3:j==2?2:0,3,ps?179:304,ps?195:308,dx*(ps?40:41),dy*40,29,29);
            }
            for(int j=0;j<2;++j){
                target(6+j,j,ps?(j?520:279):(j?499:212),ps?298:(j?305:197),0,0,57,57);
                float cx=j?600:200;
                target(16+j,4+j,cx,ps?60:56,0,floating?-19:0,65,floating?17:10);
                target(8+j,6+j,cx,ps?77:78,0,floating?15:0,69,floating?17:14);
            }
            if(best>=0)buttonAction(FxPick,best);
            return;
        }
        if(obs_data_get_bool(data(),"float_layout")) {
            for(int i=int(std::size(parts))-1;i>=0;--i) {
                const auto k=std::string("float_")+parts[i].id;
                if(!obs_data_get_bool(data(),k.c_str()))continue;
                const float dx=u-float(obs_data_get_int(data(),(k+"_x").c_str()));
                const float dy=v-float(obs_data_get_int(data(),(k+"_y").c_str()));
                if(i==8 && !obs_data_get_bool(data(),"lcd_enabled"))continue;
                if(i==9 && !obs_data_get_bool(data(),"logo_lcd"))continue;
                bool shoulder=i>=4 && i<=7;
                if(std::abs(dx)>(i==8?120:shoulder?64:i>=9?30:79) ||
                   std::abs(dy-(shoulder?(i<6?-19:15):0))>(i==8?67:shoulder?17:i>=9?30:79))continue;
                snapshot();moving=i;offset={dx,dy};
                obs_data_set_int(data(),"edit_part",i);pickPage(Floating);rebuild();SetCapture(hwnd);return;
            }
        } else {
            bool ps=pads110::isPS(data());
            auto nearby=[&](float a,float b){return std::hypot(u-a,v-b)<74;};
            if(nearby(ps?279:212,ps?298:197)||nearby(ps?520:499,ps?298:305))pickPage(Wells);
            else if(std::abs(u-400)<115 && v<256)pickPage(Display);
            else if(nearby(ps?623:589,194))pickPage(Buttons);
            else pickPage(Appearance);
        }
    }
    void click(float x,float y) {
        if(dropdown){choose(optionAt(x,y));return;}
        commitEdit();
        SetFocus(hwnd);
        for(auto it=hits.rbegin();it!=hits.rend();++it) {
            Hit hit=*it;
            if(!hit.r.Contains(x,y))continue;
            if(((hit.action>=TwConnect && hit.action<=TwCancel)||hit.action==LayerRow||hit.action==LayerSwitch||hit.action==Demo||hit.action==FieldClick||hit.action==BadApple||hit.action==Clear)&&(y<56||y>h-64))continue;
            switch(hit.action){
            case FxJump:
                if(y>=56 && y<h-66){pickPage(ButtonFx);buttonAction(FxPick,hit.index);}
                return;
            case SelectFxColor:
                if(y>=56 && y<h-66){fxChannel=hit.index;panelRefresh();}
                return;
            case FxPick:case FxDemo:case FxCopy:case FxPaste:case FxGroup:case FxClear:case FxClearGroup:
                if(y>=56 && y<h-64)buttonAction(hit.action,hit.index);
                return;
            case Demo:{
                auto v=copy(data());
                obs_data_set_int(v.get(),"panel_demo",hit.index);
                KillTimer(hwnd,2);pending=false;preview.submit(v.get());return;
            }
            case LayerSwitch:{
                snapshot();
                auto key=lcd_key(hit.index,"on");
                obs_data_set_bool(data(),key.c_str(),!obs_data_get_bool(data(),key.c_str()));
                obs_data_set_int(data(),"panel_edit",hit.index);
                changed();return;
            }
            case LayerRow:
                dragRow=dropRow=hit.index;
                SetCapture(hwnd);return;
            case Hex:{
                if(y<56||y>=h-64)return;
                hexKey=obs_property_name(hit.prop);
                DWORD c=DWORD(obs_data_get_int(data(),hexKey.c_str()));
                wchar_t hex[12];swprintf_s(hex,L"#%02X%02X%02X",GetRValue(c),GetGValue(c),GetBValue(c));
                MoveWindow(edit,int(hit.r.X*scale),int(hit.r.Y*scale),int(hit.r.Width*scale),int(hit.r.Height*scale),TRUE);
                SetWindowTextW(edit,hex);ShowWindow(edit,SW_SHOW);SetFocus(edit);SendMessageW(edit,EM_SETSEL,0,-1);return;
            }
            case Swatch:
                if(y>=56 && y<h-64 && hit.index<int(recent.size()))changeColor(obs_property_name(hit.prop),recent[hit.index]);
                return;
            case Dropper:
                if(y>=56 && y<h-64){
                    sampleKey=obs_property_name(hit.prop);sampling=true;SetCapture(hwnd);
                    SetCursor(LoadCursorW(nullptr,MAKEINTRESOURCEW(32515)));panelRefresh();
                }
                return;
            case FieldClick:case BadApple:case Clear:
                if(page==ButtonFx && query.empty() && hit.action==FieldClick &&
                   obs_property_get_type(hit.prop)==OBS_PROPERTY_COLOR && hit.index>=2 && hit.index<=4){
                    fxChannel=hit.index;panelRefresh();
                }
                field(hit,x);return;
            case ShowPairing:{
                if(y<56 || y>h-64)return;
                auto k=pads110::remoteInput::pairing(true);
                if(k==padlink::Key{})MessageBoxW(hwnd,L"Could not save pairing for this Windows account.",L"Gamepad Overlay",MB_ICONERROR);
                else {
                    auto info=L"Open Gamepad Sender on the gaming PC and enter this private code.\n\n"+padlink::format(k)+
                        L"\n\nClick Start sending. Use the same private network on both PCs.\nIf discovery fails, enter the local IPv4 address of the streaming PC.\n\nKeep this code off stream. Pairing is shared across LAN sources.";
                    MessageBoxW(hwnd,info.c_str(),L"Gamepad Overlay  |  Pair a gaming PC",MB_OK);
                }
                panelRefresh();return;
            }
            case ForgetPairing:
                if(y<56 || y>h-64)return;
                if(MessageBoxW(hwnd,L"Disconnect the gaming PC for all LAN sources on this account? This takes effect immediately.",L"Forget pairing",MB_YESNO|MB_DEFBUTTON2)==IDYES){
                    if(!pads110::remoteInput::forget())MessageBoxW(hwnd,L"Could not remove this pairing.",L"Gamepad Overlay",MB_ICONERROR);
                    panelRefresh();
                }
                return;
            case TwConnect:
                setupOpen=true;twNotice.clear();scroll=0;panelRefresh();return;
            case TwRegister:openTwitch(L"https://dev.twitch.tv/console/apps/create");return;
            case TwActivate:openTwitch(twitch::read().activation);return;
            case TwCopy:copyCode(twitch::read().code);return;
            case TwRenew:if(!publicId.empty())requestCode();return;
            case TwPaste:pasteClient();return;
            case TwCancel:
                if(awaitingLogin)twitch::cancel();
                awaitingLogin=setupOpen=false;twNotice.clear();scroll=0;panelRefresh();return;
            case TwTest:widgetPreviewUntil=0;sampleStream=GetTickCount64();notice(L"Preview started");return;
            case TwForget:twitch::disconnect();scroll=0;panelRefresh();return;
            case OpenLink:
                if(INT_PTR(ShellExecuteW(hwnd,L"open",linkTargets[hit.index],nullptr,nullptr,SW_SHOWNORMAL))<=32)
                    MessageBoxW(hwnd,linkTargets[hit.index],L"Could not open link",MB_ICONWARNING);
                return;
            case ReleasePage:open_overlay_release();return;
            case TuneView:
                if(y>=56 && y<h-64){tuning=hit.index!=0;scroll=0;panelRefresh();}
                return;
            case TuneReset:
                if(y>=56 && y<h-64){
                    snapshot();
                    for(int side=0;side<2;side++)if(!scope || scope==side+1)
                        for(auto &f:tuneFields)obs_data_unset_user_value(data(),(tunePrefix(side,tuneId())+f.key).c_str());
                    changed();
                }
                return;
            case Scope:
                if(y>=56 && y<h-64){scope=hit.index;rebuild();panelRefresh();}
                return;
            case Nav:pickPage(hit.index);return;
            case Zoom:zoom=hit.index?std::clamp(zoom+hit.index*.1f,.5f,2.f):1.f;break;
            case Background:background=(background+1)%3;break;
            case Apply:EndDialog(hwnd,IDOK);return;
            case Cancel:EndDialog(hwnd,IDCANCEL);return;
            case Compare:compare(true);SetCapture(hwnd);return;
            case Builtin:
                if(y>=56 && y<h-64 && hit.index>=0 && hit.index<int(std::size(looks)))
                    inspect(makeLook(data(),hit.index),looks[hit.index].name);
                return;
            case UsePreset:case DiscardPreset:
                if(y>=56 && y<h-64)finishInspect(hit.action==UsePreset);
                return;
            case Fold:{
                if(y<56||y>=h-64||hit.index>=int(headings.size()))return;
                auto &id=headings[hit.index];auto it=std::find(folded.begin(),folded.end(),id);
                if(it==folded.end())folded.push_back(id);else folded.erase(it);
                panelRefresh();return;
            }
            case TransferTheme:case ResetMapping:
                if(y<56||y>=h-64)return;
                snapshot();
                if(hit.action==TransferTheme)transferTheme(data(),hit.index);
                else{
                    obs_data_unset_user_value(data(),"skin_map");
                    for(auto &c:mapControls)obs_data_unset_user_value(data(),c.key);
                }
                changed();return;
            case Undo:case Redo:undoStep(hit.action==Redo);return;
            case Reset:
                if(page>=Presets || !query.empty())return;
                snapshot();
                for(auto &f:fields)if(f.page==page){
                    const char *key=obs_property_name(f.prop);
                    obs_data_unset_user_value(data(),key);
                    if(page==Effects && obs_property_get_type(f.prop)==OBS_PROPERTY_BOOL)obs_data_unset_user_value(data(),(std::string(key)+"_side").c_str());
                }
                if(page==Effects)for(int s=0;s<2;s++)for(int id=0;id<=layer_count;id++)
                    for(auto &f:tuneFields)obs_data_unset_user_value(data(),(tunePrefix(s,id)+f.key).c_str());
                if(page==Display)for(int i=0;i<lcd_count;++i)for(auto suffix:{"on","order"})obs_data_unset_user_value(data(),lcd_key(i,suffix).c_str());
                scroll=0;changed();return;
            case Save:case Load:{
                bool save=hit.action==Save;
                auto path=file(save,true);if(path.empty())return;
                if(save) {
                    int choice=MessageBoxW(hwnd,L"Save a shareable preset?\n\nYes: omit local media paths and scrolling text.\nNo: keep them for a personal backup.",
                        L"Save preset",MB_YESNOCANCEL|MB_ICONQUESTION);
                    if(choice==IDCANCEL)return;
                    auto saved=choice==IDYES?shareablePreset(data()):copy(data());
                    if(obs_data_save_json_pretty_safe(saved.get(),path.c_str(),"tmp",nullptr))return;
                } else {
                    Data preset(obs_data_create_from_json_file(path.c_str()),obs_data_release);
                    if(preset) {
                        inspect(std::move(preset),path);return;
                    }
                }
                MessageBoxW(hwnd,L"Could not read or write this preset.",L"Controller Customizer",MB_ICONERROR);return;}
            case Canvas:canvas(x,y);return;
            case Scroll:{
                const float thumb=hit.r.Height*hit.r.Height/(hit.r.Height+limit);
                const float top=hit.r.Y+(hit.r.Height-thumb)*scroll/std::max(limit,.01f);
                scrollGrab=y>=top && y<=top+thumb?y-top:thumb/2;
                drag=hit;drag.r.Height-=thumb;SetCapture(hwnd);move(x,y);return;
            }
            }
            refresh(false);return;
        }
    }
    void move(float x,float y) {
        if(dragRow>=0){
            const int row=std::clamp(int((y-listY)/37),0,lcd_count-1);
            if(row!=dropRow){dropRow=row;panelRefresh();}
            return;
        }
        if(moving>=0){
            auto k=std::string("float_")+parts[moving].id;
            const int u=int(std::round((x-controller.X)*800/controller.Width-offset.X));
            const int v=int(std::round((y-controller.Y)*520/controller.Height-offset.Y));
            obs_data_set_int(data(),(k+"_x").c_str(),std::clamp(u,0,800));
            obs_data_set_int(data(),(k+"_y").c_str(),std::clamp(v,0,520));
            schedule();panelRefresh();
        }else if(drag.action==Scroll){
            scroll=limit*std::clamp((y-drag.r.Y-scrollGrab)/std::max(.01f,drag.r.Height),0.f,1.f);panelRefresh();
        }else if(drag.prop)slider(drag.prop,x);
    }
    void size(){
        RECT bounds{};GetClientRect(hwnd,&bounds);
        if(!bounds.right || !bounds.bottom)return;
        scale=std::min({GetDpiForWindow(hwnd)/96.f,bounds.right/984.f,bounds.bottom/624.f});
        w=bounds.right/scale;h=bounds.bottom/scale;
        right=std::clamp(w*.33f,358.f,460.f);
        MoveWindow(search,int(47*scale),int(21*scale),int((side-70)*scale),int(24*scale),TRUE);
        HFONT next=CreateFontW(-int(15*scale),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        SendMessageW(search,WM_SETFONT,WPARAM(next),TRUE);
        SendMessageW(edit,WM_SETFONT,WPARAM(next),TRUE);
        if(tip)SendMessageW(tip,WM_SETFONT,WPARAM(next),TRUE);
        if(font)DeleteObject(font);font=next;
        refresh(false);
    }
    void init(HWND window) {
        hwnd=window;
        search=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,1,1,hwnd,(HMENU)11,nullptr,nullptr);
        edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL,0,0,1,1,hwnd,(HMENU)12,nullptr,nullptr);
        SendMessageW(search,0x1501,TRUE,LPARAM(L"Search settings"));
        RECT area{};SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
        MONITORINFO mi{sizeof(mi)};
        if(GetMonitorInfoW(MonitorFromWindow(GetParent(hwnd),MONITOR_DEFAULTTONEAREST),&mi))area=mi.rcWork;
        int ww=std::min(int(area.right-area.left-20),MulDiv(1210,GetDpiForWindow(hwnd),96));
        int hh=std::min(int(area.bottom-area.top-20),MulDiv(780,GetDpiForWindow(hwnd),96));
        RECT r{(area.right+area.left-ww)/2,(area.top+area.bottom-hh)/2};
        r.right=r.left+ww;r.bottom=r.top+hh;restore(r);
        tip=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT,L"STATIC",L"",WS_POPUP|WS_BORDER|SS_LEFT,0,0,0,0,hwnd,nullptr,nullptr,nullptr);
        MoveWindow(hwnd,r.left,r.top,r.right-r.left,r.bottom-r.top,TRUE);
        size();rebuild();
        preview.target=hwnd;
        preview.submit(data());
        preview.thread=std::thread(&Preview::run,&preview);
        SetTimer(hwnd,1,125,nullptr);
    }
    void paint(){
        PAINTSTRUCT ps{};
        HDC dc=BeginPaint(hwnd,&ps);
        RECT r{};GetClientRect(hwnd,&r);
        if(r.right && r.bottom) {
            bool resized=!back || bw!=r.right || bh!=r.bottom;
            if(resized){
                releaseBuffer();
                bw=r.right;bh=r.bottom;
                back=CreateCompatibleDC(dc);buffer=CreateCompatibleBitmap(dc,bw,bh);
                if(!back || !buffer){releaseBuffer();EndPaint(hwnd,&ps);return;}
                original=SelectObject(back,buffer);
            }
            {Graphics g(back);
                g.SetPageUnit(UnitPixel);
                if(!resized && panelEnd && ps.rcPaint.left>=int((w-right)*scale) && ps.rcPaint.bottom<=int((h-64)*scale)){
                    g.ScaleTransform(scale,scale);
                    g.SetSmoothingMode(SmoothingModeAntiAlias);
                    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
                    box(g,{w-right,0,right,h-64},0xff1d1d20,0);
                    std::vector<Hit> footer(hits.begin()+panelEnd,hits.end());
                    hits.resize(panelStart);
                    drawPanel(g);
                    panelEnd=hits.size();
                    hits.insert(hits.end(),footer.begin(),footer.end());
                    if(dropdown)drawList(g);
                }else if(!resized && ps.rcPaint.left>=int(side*scale) && ps.rcPaint.right<=int((w-right)*scale) &&
                   ps.rcPaint.bottom<=int((h-64)*scale) && !hits.empty()) {
                    const auto n=hits.size();
                    g.ScaleTransform(scale,scale);
                    g.SetSmoothingMode(SmoothingModeAntiAlias);
                    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
                    drawPreview(g);
                    hits.resize(n);
                } else draw(g);
            }
            const auto &clip=ps.rcPaint;
            BitBlt(dc,clip.left,clip.top,clip.right-clip.left,clip.bottom-clip.top,back,clip.left,clip.top,SRCCOPY);

            if(scroll>limit){scroll=limit;panelRefresh();}
        }
        EndPaint(hwnd,&ps);
    }
};
INT_PTR CALLBACK dialog(HWND wnd,UINT msg,WPARAM wp,LPARAM lp) {
    auto *e=reinterpret_cast<Editor*>(GetWindowLongPtrW(wnd,DWLP_USER));
    try {
        if(msg==WM_INITDIALOG) {
            e=reinterpret_cast<Editor*>(lp);
            SetWindowLongPtrW(wnd,DWLP_USER,lp);
            e->init(wnd);return TRUE;
        }
        if(!e)return FALSE;
        const float x=short(LOWORD(lp))/e->scale,y=short(HIWORD(lp))/e->scale;
        switch(msg){
        case WM_DPICHANGED:{
            const auto *r=reinterpret_cast<const RECT*>(lp);
            SetWindowPos(wnd,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
            e->size();return TRUE;}
        case WM_GETMINMAXINFO:reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={890,600};return TRUE;
        case WM_ACTIVATE:if(LOWORD(wp)==WA_INACTIVE){e->hideTip();e->closeList();}return FALSE;
        case WM_SIZE:e->hideTip();e->preview.pause(wp==SIZE_MINIMIZED);e->closeList();if(e->search){e->commitEdit();e->size();}return TRUE;
        case WM_ERASEBKGND:return TRUE;
        case WM_PAINT:e->paint();return TRUE;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT:
            SetTextColor(HDC(wp),RGB(243,243,245));SetBkColor(HDC(wp),RGB(40,40,44));return INT_PTR(e->brush);
        case WM_GETDLGCODE:
            if(e->dropdown){SetWindowLongPtrW(wnd,DWLP_MSGRESULT,DLGC_WANTARROWS|DLGC_WANTALLKEYS);return TRUE;}
            return FALSE;
        case WM_KEYDOWN:
            if(wp==VK_ESCAPE && e->sampling){ReleaseCapture();return TRUE;}
            if(!e->dropdown && (GetKeyState(VK_CONTROL)&0x8000) && (wp=='Z'||wp=='Y')){
                e->undoStep(wp=='Y'||(GetKeyState(VK_SHIFT)&0x8000));return TRUE;
            }
            if(!e->dropdown)return FALSE;
            switch(wp){
            case VK_UP:e->navigate(e->cursor-1);break;
            case VK_DOWN:e->navigate(e->cursor+1);break;
            case VK_HOME:e->navigate(0);break;
            case VK_END:e->navigate(e->total-1);break;
            case VK_ESCAPE:case VK_TAB:e->closeList();break;
            case VK_RETURN:case VK_SPACE:e->choose(e->cursor);break;
            default:return FALSE;
            }
            return TRUE;
        case WM_COMMAND:
            if(e->dropdown){
                if(LOWORD(wp)==IDOK)e->choose(e->cursor);
                else e->closeList();
                if(LOWORD(wp)==IDOK || LOWORD(wp)==IDCANCEL)return TRUE;
            }
            if(LOWORD(wp)==IDCANCEL && e->sampling){ReleaseCapture();return TRUE;}
            if(LOWORD(wp)==IDCANCEL && !e->hexKey.empty()){
                e->hexKey.clear();ShowWindow(e->edit,SW_HIDE);SetFocus(wnd);return TRUE;
            }
            if(LOWORD(wp)==IDCANCEL){EndDialog(wnd,IDCANCEL);return TRUE;}
            if(LOWORD(wp)==IDOK){e->commitEdit();SetFocus(wnd);return TRUE;}
            if(LOWORD(wp)==11 && HIWORD(wp)==EN_CHANGE){
                if(e->candidate)e->finishInspect(false);
                wchar_t buf[256]{};GetWindowTextW(e->search,buf,256);e->query=buf;e->scroll=0;e->refresh(false);
            }
            if(LOWORD(wp)==12 && HIWORD(wp)==EN_KILLFOCUS)e->commitEdit();
            return TRUE;
        case previewReady:{
            if(IsIconic(wnd))return TRUE;
            RECT r{LONG(e->side*e->scale),0,LONG((e->w-e->right)*e->scale),LONG((e->h-64)*e->scale)};
            InvalidateRect(wnd,&r,FALSE);
            return TRUE;
        }
        case WM_TIMER:
            if(wp==1 && !e->dropdown && obs_data_get_int(e->data(),"slot")==padlink::remote &&
               (e->page==Appearance || e->page==Pins || !e->query.empty()) && e->lanText!=e->linkStatus()){
                e->lanText=e->linkStatus();e->panelRefresh();
            }
            if(wp==1 && (e->page==Twitch || e->awaitingLogin))e->twitchTick();
            if(wp==1 && e->deviceRevision!=pads110::revision.load() && !e->dropdown){e->rebuild();e->panelRefresh();}
            if(wp==3){e->showTip();return TRUE;}
            if(wp==2)e->submitLast();
            else {
                if(e->thumbnail){
                    std::lock_guard lock(e->thumbnail->mutex);
                    if(std::exchange(e->thumbnail->dirty,false))e->panelRefresh();
                }
                // Also recover a missed notification after minimize or queue pressure.
                std::lock_guard guard(e->preview.mutex);
                if(e->preview.dirty && !IsIconic(wnd))PostMessageW(wnd,previewReady,0,0);
            }
            return TRUE;
        case WM_RBUTTONDOWN:
            e->hideTip();
            if(e->sampling){ReleaseCapture();return TRUE;}
            if(auto *p=e->under(x,y))e->pin(p);
            return TRUE;
        case WM_LBUTTONDOWN:
            e->hideTip();
            if(e->sampling){
                POINT cursor{};GetCursorPos(&cursor);
                HDC desktop=GetDC(nullptr);auto rgb=GetPixel(desktop,cursor.x,cursor.y);ReleaseDC(nullptr,desktop);
                ReleaseCapture();e->changeColor(e->sampleKey,rgb);return TRUE;
            }
            e->click(x,y);return TRUE;
        case WM_MOUSELEAVE:e->hideTip();return TRUE;
        case WM_MOUSEMOVE:
            if(e->sampling){SetCursor(LoadCursorW(nullptr,MAKEINTRESOURCEW(32515)));return TRUE;}
            if(!GetCapture()){
                auto *p=e->under(x,y);
                if(p!=e->hovered){
                    e->hideTip();e->hovered=p;
                    if(p){
                        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,wnd,0};TrackMouseEvent(&track);
                        SetTimer(wnd,3,600,nullptr);
                    }
                }
            }
            if(e->dropdown){
                const int index=e->optionAt(x,y);
                if(index>=0 && index!=e->cursor)e->navigate(index);
            }else if(GetCapture()==wnd)e->move(x,y);
            return TRUE;
        case WM_LBUTTONUP:
            if(e->sampling)return TRUE;
            if(GetCapture()==wnd){
                if(e->dragRow>=0){
                    const int id=panel_order(e->data())[lcd_count-1-e->dragRow];
                    if(e->dragRow!=e->dropRow)e->snapshot();
                    e->reorder(e->dragRow,e->dropRow);
                    obs_data_set_int(e->data(),"panel_edit",id);
                    e->changed();
                }
                ReleaseCapture();
            }
            return TRUE;
        case WM_CAPTURECHANGED:if(e->sampling){e->sampling=false;e->panelRefresh();}e->compare(false);e->submitLast();e->dragRow=e->dropRow=-1;e->moving=-1;e->drag={};return TRUE;
        case WM_MOUSEWHEEL:{
            e->hideTip();
            POINT at{short(LOWORD(lp)),short(HIWORD(lp))};ScreenToClient(wnd,&at);
            float delta=short(HIWORD(wp))/120.f;
            if(e->dropdown){
                e->scrollList(short(HIWORD(wp)),at.x/e->scale,at.y/e->scale);
                return TRUE;
            }
            if(e->viewport.Contains(at.x/e->scale,at.y/e->scale))e->zoom=std::clamp(e->zoom+.1f*delta,.5f,2.f);
            else {
                float next=std::clamp(e->scroll-58*delta,0.f,e->limit);
                if(next!=e->scroll){e->scroll=next;e->panelRefresh();}
                return TRUE;
            }
            e->refresh(false);return TRUE;}
        case WM_DESTROY:
            {std::lock_guard guard(e->preview.mutex);e->preview.target=nullptr;}
            e->remember();
            if(e->tip && IsWindow(e->tip))DestroyWindow(e->tip);
            e->tip=nullptr;return FALSE;
        case WM_CLOSE:EndDialog(wnd,IDCANCEL);return TRUE;
        }
    }catch(...){EndDialog(wnd,-1);return TRUE;}
    return FALSE;
}
bool open(obs_properties_t *,obs_property_t *,void *context) {
    auto *source=obs_source_get_ref(static_cast<obs_source_t*>(context));
    if(!source)return false;
    bool applied=false;
    try {
        Editor editor;
        Data current(obs_source_get_settings(source),obs_data_release);
        editor.draft=copy(current.get());
        struct alignas(4) Template { DLGTEMPLATE dlg; WORD menu,cls; wchar_t title[32]; };
        Template layout{{WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_MAXIMIZEBOX|WS_CLIPCHILDREN|DS_MODALFRAME,
                         0,0,0,0,640,390},0,0,L"Controller Customizer"};
        HWND parent=GetActiveWindow();
        auto ret=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&layout.dlg,parent,dialog,LPARAM(&editor));
        if(ret==IDOK){obs_source_reset_settings(source,editor.data());applied=true;}
        if(ret==-1)MessageBoxW(parent,L"Could not open the customizer. The standard properties remain available.",L"Gamepad Overlay",MB_ICONERROR);
    }catch(...){blog(LOG_ERROR,"[gamepad-overlay] Customizer failed");}
    obs_source_release(source);
    return applied;
}
} // namespace customizer






