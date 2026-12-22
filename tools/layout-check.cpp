#include <obs-module.h>
#include <string>
#undef obs_module_file
#define obs_module_file(x) bstrdup((std::string("data/obs-plugins/gamepad-overlay/")+(x)).c_str())
#include "../src/plugin.cpp"
void start_update_check(){}
void stop_update_check(){}
bool has_overlay_update(){return false;}
void open_overlay_release(){}

namespace {
void require(bool condition,const char *name){
    if(!condition){fprintf(stderr,"FAIL %s\n",name);exit(1);}
}
void png(Bitmap &bmp,const wchar_t *file){
    const CLSID encoder={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    require(bmp.Save(file,&encoder)==Ok,"PNG");
}
void historyPreview(bool chords=false){
    Bitmap sheet(1272,862,PixelFormat32bppARGB);
    {
        Graphics g(&sheet);
        g.Clear(Color(255,17,20,27));
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        const Color white(255,241,244,250),muted(255,165,180,201);
        for(int ps=0;ps<=1;++ps){
            float x=324.f+624*ps;
            panel_text(g,ps?L"PlayStation":L"Xbox",{x-290,20,580,50},27,white);
            auto holder=std::make_unique<Overlay>();
            auto &o=*holder;o.previewOnly=true;
            auto data=customizer::copy();
            auto *v=data.get();
            obs_data_set_int(v,"layout",ps);
            obs_data_set_bool(v,"panel_boot",false);
            obs_data_set_bool(v,"lcd_enabled",true);
            obs_data_set_int(v,"lcd_mode",stack_mode);
            obs_data_set_int(v,"lcd_transition",0);
            for(int i=0;i<lcd_count;++i)obs_data_set_bool(v,lcd_key(i,"on").c_str(),lcd_ids[i]==history_mode);
            for(int row=0;row<2;++row){
                const int n=chords?10:row?10:6;
                obs_data_set_bool(v,"input_time",chords);
                obs_data_set_int(v,"input_count",n);
                update(&o,v);
                o.presses.clear();
                int six[]={12,13,14,15,0,17},ten[]={2,16,8,6,4,5,7,9,17,12};
                auto push=[&](XINPUT_GAMEPAD pad){
                    panel_tick(o,pad,true,.18f);o.connected=true;o.pad=pad;o.time+=.18;
                };
                if(chords){
                    for(int i=0;i<4;i++){XINPUT_GAMEPAD p{};p.wButtons=WORD(1u<<i);push(p);push({});}
                    XINPUT_GAMEPAD p{};p.wButtons=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_B;push(p);push({});
                    for(int i=0;i<(row?4:3);i++){p.wButtons=WORD(1u<<(6+i));push(p);push({});}
                    require(historyBreak(o.presses,int(o.presses.size()),5)==(row?5:4),"chord wrap");
                }else for(int i=0;i<n;++i){
                    XINPUT_GAMEPAD p{};
                    int k=row?ten[i]:six[i];
                    if(k==16)p.bLeftTrigger=220;else if(k==17)p.bRightTrigger=220;
                    else p.wButtons=WORD(1u<<k);
                    push(p);push({});
                }
                require(int(o.presses.size())==(chords&&!row?9:n) && o.settings.panel.history_size==n,"input edges");
                if(!chords)for(int i=0;i<n;++i)require(o.presses[i]==(row?ten[i]:six[i]),"history order");
                const float y=80.f+row*390.f;
                panel_text(g,chords?(row?L"Full history with a wrapped chord":L"Simultaneous inputs kept together"):row?L"10 inputs":L"6 inputs",{x-260,y,520,30},18,muted);
                const auto saved=g.Save();
                const float scale=ps?2.28f:3.12f;
                g.TranslateTransform(x,y+202.f);
                g.ScaleTransform(scale,scale);
                g.TranslateTransform(-400.f,ps?-153.5f:o.settings.deep_notch?-167.f:-174.5f);
                draw_lcd(g,o);
                g.Restore(saved);
                paint_frame(o);
                if(!row && !chords){
                    Bitmap full(width,height,width*4,PixelFormat32bppARGB,o.pixels.data());
                    png(full,ps?L"history-ps.png":L"history-xbox.png");
                }
            }
        }
    }
    png(sheet,chords?L"input-chords.png":L"input-history.png");
}
void editorCheck(){
    using namespace customizer;
    Editor e;
    e.page=Floating;e.w=1340;e.h=910;
    auto v=e.data();
    obs_data_set_int(v,"layout",1);
    obs_data_set_bool(v,"panel_boot",false);
    obs_data_set_bool(v,"lcd_enabled",true);
    obs_data_set_int(v,"lcd_mode",stack_mode);
    for(int i=0;i<lcd_count;++i)obs_data_set_bool(v,lcd_key(i,"on").c_str(),lcd_ids[i]==history_mode);
    obs_data_set_int(v,"left_void",17);obs_data_set_int(v,"right_void",17);
    e.layoutAction({{},LayoutToggle},0,0);
    auto l=readComponents(v);
    require(e.editingLayout() && l.order==stockOrder && l.centers[4].y==63 && l.centers[7].y==101,"legacy positions");
    e.controller={0,0,800,520};
    e.selectPart(l,0,false);e.selectPart(l,1,true);
    e.layoutAction({{},LayoutGroup},0,0);
    l=readComponents(v);
    require(l.members(0)==3,"grouped sticks");
    e.startLayout({140,246});
    e.move(141,259);e.endLayout();
    l=readComponents(v);
    printf("Stick group Y %.1f %.1f\n",l.centers[0].y,l.centers[1].y);
    require(l.centers[0].y==260 && l.centers[1].y==260,"group and center snap");
    e.layoutAction({{},LayoutLock,1},0,0);
    e.layoutKey(VK_RIGHT);
    require(readComponents(v).centers[0].x==l.centers[0].x,"lock protects group");
    e.layoutAction({{},LayoutLock,1},0,0);
    e.layoutAction({{},LayoutSplit},0,0);
    require(readComponents(v).members(0)==1,"ungroup");
    e.selectPart(readComponents(v),2,false);
    e.writePosition(2,{400,180});
    e.startLayout({400,180});require(e.moving==8,"front LCD hit");e.endLayout();
    e.layoutAction({{},LayoutLower},0,0);
    e.sortParts(readComponents(v),1u<<2,partCount-1);
    e.startLayout({400,180});require(e.moving==2,"reordered hit");e.endLayout();
    e.beginLayout(readComponents(v),Editor::TurnPart,2,{400,110});
    e.move(470,180);e.endLayout();
    require(readComponents(v).degrees[2]==90,"quarter turn");
    e.beginLayout(readComponents(v),Editor::ScalePart,2,{470,180});
    e.move(505,180);e.endLayout();
    require(readComponents(v).percent[2]==150,"resize");
    e.undoStep(false);v=e.data();require(readComponents(v).percent[2]==100,"undo transform");
    e.undoStep(true);v=e.data();require(readComponents(v).percent[2]==150,"redo transform");
    auto preset=shareablePreset(v);
    Data parsed(obs_data_create_from_json(obs_data_get_json(preset.get())),obs_data_release);
    auto restored=copy(parsed.get());
    auto r=readComponents(restored.get());
    require(r.order.back()==2 && r.percent[2]==150 && r.degrees[2]==90,"JSON round trip");
    obs_data_set_int(restored.get(),partKey(0,"_order").c_str(),99);
    require(readComponents(restored.get()).order==stockOrder,"recover invalid order");
    auto source=std::make_unique<Overlay>();auto &o=*source;o.previewOnly=true;
    auto render=[&]{
        update(&o,v);o.presses={12,13,14,15,0,17};o.time=2;
        paint_frame(o);
        return o.pixels;
    };
    auto upper=render();
    e.sortParts(readComponents(v),1u<<2,0);
    auto lower=render();
    require(upper!=lower,"paint order affects overlap");
    e.layoutAction({{},LayoutShow,2},0,0);
    require(!readComponents(v).visible[2] && render()!=lower,"hidden layer");
    e.resetLayout();e.rebuild();
    e.selectedParts=3;e.layoutAction({{},LayoutGroup},0,0);
    e.writeTransform(2,110,-12);
    e.selectedParts=1u<<2;
    e.layoutAction({{},LayoutLock,8},0,0);
    e.shown=render();e.preview.connected=true;
    Bitmap screen(int(e.w),int(e.h),PixelFormat32bppARGB);
    {Graphics g(&screen);e.draw(g);}
    png(screen,L"canvas-and-layers.png");
}
}
// Model a saved 1.5.1 source, editing a copy and then reloading its JSON.
// No media or service is opened while checking retired LCD modes.
static void migrationCheck(){
    for(int ps:{0,1})for(bool floating:{false,true})for(int mode:{2,4,5,7,8,9}){
        auto src=customizer::copy();
        auto *s=src.get();
        obs_data_set_int(s,"layout",ps);
        obs_data_set_bool(s,"float_layout",floating);
        obs_data_set_bool(s,"lcd_enabled",true);
        obs_data_set_int(s,"lcd_mode",mode);
        obs_data_set_string(s,"lcd_gif","Z:/absent/overlay.gif");
        obs_data_set_int(s,partKey(2,"_x").c_str(),377);
        obs_data_set_int(s,partKey(2,"_angle").c_str(),-19);
        obs_data_set_int(s,partKey(2,"_size").c_str(),142);
        obs_data_set_bool(s,partKey(2,"_locked").c_str(),true);
        obs_data_set_int(s,"panel_5_x",-11);
        obs_data_set_bool(s,"tw_points",true);
        const std::string original=obs_data_get_json(s);
        customizer::Data saved(obs_data_create_from_json(original.c_str()),obs_data_release);
        auto draft=customizer::copy(saved.get());
        customizer::Data reopened(obs_data_create_from_json(obs_data_get_json(draft.get())),obs_data_release);
        auto again=customizer::copy(reopened.get());
        auto *v=again.get();
        require(original==obs_data_get_json(saved.get()),"rollback copy preserved");
        require(obs_data_get_int(v,"layout")==ps && obs_data_get_bool(v,"float_layout")==floating,"layout migration");
        auto parts=readComponents(v);
        require(parts.centers[2].x==377 && parts.degrees[2]==-19 && parts.percent[2]==142 &&
            obs_data_get_bool(v,partKey(2,"_locked").c_str()),"floating placement");
        require(obs_data_get_int(v,"lcd_mode")==stack_mode,"LCD stack migration");
        if(mode==stack_mode)require(obs_data_get_int(v,"panel_5_x")==-11,"preserve LCD placement");
        else for(int i=0;i<lcd_count;++i)
            require(obs_data_get_bool(v,lcd_key(i,"on").c_str())==(lcd_ids[i]==mode),"single legacy LCD layer");
        require(!strcmp(obs_data_get_string(v,"lcd_gif"),"Z:/absent/overlay.gif"),"missing asset path preserved");
        require(obs_data_get_bool(v,"tw_points") && obs_data_get_int(v,"tw_fx_reward")==4,"legacy reward glow");
        for(auto key:{"tw_fx_sub","tw_fx_bits","tw_fx_raid"})
            require(!obs_data_get_int(v,key) && !obs_data_get_bool(v,key),"new features opt in");
        auto shared=customizer::shareablePreset(v);
        require(!obs_data_has_user_value(shared.get(),"lcd_gif"),"private media path excluded");
    }
    puts("24 migration fixtures passed");
}
static int controllerResources(){
    auto handles=[](){DWORD n=0;GetProcessHandleCount(GetCurrentProcess(),&n);return int(n);};
    if(!SDL_InitSubSystem(SDL_INIT_GAMEPAD))return 2;
    pads110::configurePolling();
    for(int phase=0;phase<4;phase++){
        int start=handles();
        for(int i=0;i<25;i++){
            if(phase==1)SDL_UpdateJoysticks();
            if(phase==2)pads110::discover();
            if(phase==3)pads110::collect(true,false);
            Sleep(40);
        }
        printf("phase %d devices %zu handles delta %d\n",phase,pads110::opened.size(),handles()-start);
    }
    pads110::order.clear();pads110::opened.clear();
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    return 0;
}
int main(int argc,char **argv){
    require(customizer::matchesSetting(L"Motion & idle Studio yaw",customizer::searchWords(L"  YaW  motion ")),"unordered search");
    require(!customizer::matchesSetting(L"Motion & idle Studio yaw",customizer::searchWords(L"yaw zoom")),"require every term");
    require(customizer::cameraAngle(-12,0,30,false)==-12,"preserve free camera");
    require(customizer::cameraAngle(-12,0,30,true)==-10,"camera snap");
    require(customizer::cameraAngle(20,500,40,true)==40,"camera bounds");
    if(argc==2 && !strcmp(argv[1],"--resources"))return controllerResources();
    require(SDL_InitSubSystem(SDL_INIT_EVENTS),"start isolated SDL events");
    pads110::configurePolling();
    for(auto type:{SDL_EVENT_JOYSTICK_AXIS_MOTION,SDL_EVENT_GAMEPAD_BUTTON_DOWN,
                   SDL_EVENT_JOYSTICK_UPDATE_COMPLETE,SDL_EVENT_GAMEPAD_UPDATE_COMPLETE,
                   SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED})
        require(!SDL_EventEnabled(type),"polling must not queue controller events");
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
    puts("SDL polling event checks passed");
    GdiplusStartupInput init;
    GdiplusStartup(&gdiplus_token,&init,nullptr);
    migrationCheck();
    historyPreview();
    historyPreview(true);
    {
        auto media=customizer::copy();
        auto *v=media.get();
        obs_data_set_string(v,"skin","input-chords.png");
        obs_data_set_string(v,"icon_y","missing-test-asset-02.png");
        obs_data_set_string(v,"studio_map","data");
        auto missing=customizer::missingMedia(v);
        require(missing.size()==2 && missing[0]==L"Reflection environment" && missing[1]==L"Y / Triangle icon","missing media labels");
        obs_data_set_string(v,"obsolete_label","private-test-message");
        auto nested=customizer::copy();
        obs_data_set_string(nested.get(),"account","private-test-message");
        obs_data_set_obj(v,"obsolete_profile",nested.get());
        auto share=customizer::shareablePreset(v);
        require(!strstr(obs_data_get_json(share.get()),"private-test-message"),"omit retired text and nested profile");
        require(obs_data_has_user_value(v,"obsolete_profile") && !strcmp(obs_data_get_string(v,"skin"),"input-chords.png"),"personal backup unchanged");
        const auto folder=L"test-pack-"+std::to_wstring(GetTickCount64())+L".gpopack";
        require(customizer::exportPack(v,folder,1),"export selected PNG");
        require(!customizer::exportPack(v,folder,0),"existing pack protected");
        auto path=customizer::utf8(folder+L"\\preset.json");
        customizer::Data pack(obs_data_create_from_json_file(path.c_str()),obs_data_release);
        require(pack && !strstr(obs_data_get_json(pack.get()),"input-chords") &&
            !strstr(obs_data_get_json(pack.get()),"private-test-message"),"pack privacy");
        obs_data_set_string(pack.get(),"icon_y","../unselected.png");
        auto restored=customizer::unpackPreset(std::move(pack),path);
        require(restored && !obs_data_has_user_value(restored.get(),"icon_y") &&
            !strcmp(obs_data_get_string(restored.get(),"skin"),customizer::utf8(folder+L"\\media-0.png").c_str()) &&
            customizer::missingMedia(restored.get()).empty(),"portable paths");
        require(DeleteFileW((folder+L"\\media-0.png").c_str()) && customizer::missingMedia(restored.get()).size()==1,"missing pack file");
        require(DeleteFileW((folder+L"\\preset.json").c_str()) && RemoveDirectoryW(folder.c_str()),"pack cleanup");
    }
    editorCheck();
    GdiplusShutdown(gdiplus_token);
    puts("Layout checks passed");
}
