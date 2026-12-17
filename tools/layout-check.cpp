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
void historyPreview(){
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
                const int n=row?10:6;
                obs_data_set_int(v,"input_count",n);
                update(&o,v);
                o.presses.clear();
                int six[]={12,13,14,15,0,17},ten[]={2,16,8,6,4,5,7,9,17,12};
                auto push=[&](XINPUT_GAMEPAD pad){
                    panel_tick(o,pad,true,.18f);o.connected=true;o.pad=pad;o.time+=.18;
                };
                for(int i=0;i<n;++i){
                    XINPUT_GAMEPAD p{};
                    int k=row?ten[i]:six[i];
                    if(k==16)p.bLeftTrigger=220;else if(k==17)p.bRightTrigger=220;
                    else p.wButtons=WORD(1u<<k);
                    push(p);push({});
                }
                require(int(o.presses.size())==n && o.settings.panel.history_size==n,"input edges");
                for(int i=0;i<n;++i)require(o.presses[i]==(row?ten[i]:six[i]),"history order");
                const float y=80.f+row*390.f;
                panel_text(g,row?L"10 inputs":L"6 inputs",{x-260,y,520,30},18,muted);
                const auto saved=g.Save();
                const float scale=ps?2.28f:3.12f;
                g.TranslateTransform(x,y+202.f);
                g.ScaleTransform(scale,scale);
                g.TranslateTransform(-400.f,ps?-153.5f:o.settings.deep_notch?-167.f:-174.5f);
                draw_lcd(g,o);
                g.Restore(saved);
                paint_frame(o);
                if(!row){
                    Bitmap full(width,height,width*4,PixelFormat32bppARGB,o.pixels.data());
                    png(full,ps?L"history-ps.png":L"history-xbox.png");
                }
            }
        }
    }
    png(sheet,L"input-history.png");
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
int main(){
    GdiplusStartupInput init;
    GdiplusStartup(&gdiplus_token,&init,nullptr);
    historyPreview();
    editorCheck();
    GdiplusShutdown(gdiplus_token);
    puts("Layout checks passed");
}
