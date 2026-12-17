// Canvas coordinates stay in the source's 800 x 520 space. Editor zoom and
// monitor DPI only affect how big the handles and snap radius appear.
unsigned selectedParts{};
enum Gesture {TranslatePart,ScalePart,TurnPart,SortPart,SlideSize,SlideAngle};
Gesture gesture{};
ComponentLayout initial;
Point grab{},pivot{};
RectF originBox{};
float snapX=-1,snapY=-1,rowsTop{};
int targetRow=-1;
bool recorded{};
static constexpr DWORD cyan=0xff82d8ff;
bool editingLayout(){
    return page==Floating && query.empty() && !comparing && !candidate && obs_data_get_bool(data(),"float_layout");
}
bool enabledPart(int i){
    return i==8?obs_data_get_bool(data(),"lcd_enabled"):i==9?obs_data_get_bool(data(),"logo_lcd"):true;
}
static bool modifier(int key){return (GetKeyState(key)&0x8000)!=0;}
static bool multi(unsigned mask){return (mask&(mask-1))!=0;}
static int firstPart(unsigned mask){
    for(int i=0;i<partCount;i++)if(mask&(1u<<i))return i;
    return -1;
}
static Point spin(Point p,float degrees){
    const float a=degrees*.017453293f,c=std::cos(a),s=std::sin(a);
    return {p.x*c-p.y*s,p.x*s+p.y*c};
}
static Point localPoint(const ComponentLayout &l,int i,Point p){
    auto c=l.centers[i];
    auto q=spin({p.x-c.x,p.y-c.y},-float(l.degrees[i]));
    return {q.x*100/l.percent[i],q.y*100/l.percent[i]};
}
Point halfSize(int i){
    bool ps=pads110::isPS(data());
    if(i<2){
        float r=52.f+.4f*(std::clamp(int(obs_data_get_int(data(),i?"right":"left")),30,76)-30);
        return {r,r};
    }
    if(i==2)return ps?Point{81,78}:Point{74,71};
    if(i==3)return {65,65};
    if(i<8)return {i<6?46.f:61.f,15};
    if(i==8)return ps?Point{120,67.5f}:Point{87,33};
    if(i==9)return ps?Point{25,25}:Point{30,30};
    return ps?Point{12,19}:Point{17,16};
}
RectF partBounds(const ComponentLayout &l,unsigned mask){
    float left=1e5f,right=-1e5f,top=1e5f,bottom=-1e5f;
    for(int i=0;i<partCount;i++)if(mask&(1u<<i)){
        auto h=halfSize(i),c=l.centers[i];
        auto a=spin({l.percent[i]*.01f,0},float(l.degrees[i]));
        float rx=std::abs(a.x)*h.x+std::abs(a.y)*h.y;
        float ry=std::abs(a.y)*h.x+std::abs(a.x)*h.y;
        if(i<2 || i==9)rx=ry=l.percent[i]*.01f*h.x;
        left=std::min(left,c.x-rx);right=std::max(right,c.x+rx);
        top=std::min(top,c.y-ry);bottom=std::max(bottom,c.y+ry);
    }
    return mask?RectF(left,top,right-left,bottom-top):RectF();
}
bool frozen(const ComponentLayout &l,unsigned mask){
    for(int i=0;i<partCount;i++)if((mask&(1u<<i)) && l.locked[i])return true;
    return false;
}
void resetLayout(){
    for(int i=0;i<partCount;i++)for(auto suffix:{"","_size","_angle","_x","_y","_locked","_group","_order"})
        obs_data_unset_user_value(data(),partKey(i,suffix).c_str());
    obs_data_unset_user_value(data(),"float_snap");
    selectedParts=0;
}
void writePosition(int i,Point p){
    obs_data_set_int(data(),partKey(i,"_x").c_str(),std::clamp(std::lround(p.x),0L,800L));
    obs_data_set_int(data(),partKey(i,"_y").c_str(),std::clamp(std::lround(p.y),0L,520L)-int(shoulderOffset(i)));
}
void writeTransform(int i,int size,int angle){
    obs_data_set_int(data(),partKey(i,"_size").c_str(),std::clamp(size,25,300));
    obs_data_set_int(data(),partKey(i,"_angle").c_str(),angle>180?angle-360:angle< -180?angle+360:angle);
}
void relocate(const ComponentLayout &l,float dx,float dy){
    for(int i=0;i<partCount;i++)if(selectedParts&(1u<<i)){
        auto c=l.centers[i];
        dx=std::clamp(dx,-c.x,width-c.x);dy=std::clamp(dy,-c.y,height-c.y);
    }
    for(int i=0;i<partCount;i++)if(selectedParts&(1u<<i)){
        auto c=l.centers[i];writePosition(i,{c.x+dx,c.y+dy});
    }
}
void alignLayers(const ComponentLayout &l,int mode){
    const bool horizontal=mode<3;
    const auto anchor=[&](RectF r){return horizontal?r.X+r.Width*(mode%3)*.5f:r.Y+r.Height*(mode%3)*.5f;};
    // Treat each group as one object. A single object aligns to the canvas.
    unsigned pending=selectedParts;
    bool one=l.members(firstPart(pending))==pending;
    const float goal=anchor(one?RectF(0,0,width,height):partBounds(l,pending));
    while(pending){
        unsigned unit=l.members(firstPart(pending))&pending;
        float delta=goal-anchor(partBounds(l,unit));
        for(int i=0;i<partCount;i++)if(unit&(1u<<i)){
            auto c=l.centers[i];writePosition(i,{c.x+(horizontal?delta:0),c.y+(horizontal?0:delta)});
        }
        pending&=~unit;
    }
}
void selectPart(const ComponentLayout &l,int i,bool extend){
    unsigned members=l.members(i);
    selectedParts=extend?selectedParts^members:members;
    if(selectedParts)obs_data_set_int(data(),"edit_part",firstPart(selectedParts));
}
void beginLayout(const ComponentLayout &l,Gesture kind,int id,Point p){
    if(!selectedParts || frozen(l,selectedParts))return;
    moving=id;gesture=kind;initial=l;grab=p;recorded=false;
    snapX=snapY=-1;targetRow=-1;
    originBox=partBounds(l,selectedParts);
    pivot={originBox.X+originBox.Width*.5f,originBox.Y+originBox.Height*.5f};
    if(hwnd)SetCapture(hwnd);
}
void startLayout(Point p){
    auto l=readComponents(data());
    const bool extend=modifier(VK_CONTROL)||modifier(VK_SHIFT);
    if(editingLayout() && selectedParts && !extend && !frozen(l,selectedParts)){
        auto r=partBounds(l,selectedParts);
        const float unit=800/controller.Width;
        if(std::hypot(p.x-r.X-r.Width/2,p.y-r.Y+22*unit)<9*unit){
            beginLayout(l,TurnPart,firstPart(selectedParts),p);return;
        }
        for(float x:{r.X,r.GetRight()})for(float y:{r.Y,r.GetBottom()})
            if(std::hypot(p.x-x,p.y-y)<8*unit){
                beginLayout(l,ScalePart,firstPart(selectedParts),p);return;
            }
    }
    for(auto it=l.order.rbegin();it!=l.order.rend();++it){
        int i=*it;
        if(!l.visible[i] || !enabledPart(i) || frozen(l,l.members(i)))continue;
        auto q=localPoint(l,i,p),h=halfSize(i);
        if(std::abs(q.x)>h.x || std::abs(q.y)>h.y)continue;
        if((i<2 || i==9) && std::hypot(q.x,q.y)>h.x)continue;
        if(page!=Floating || !query.empty())pickPage(Floating);
        if(extend || !(selectedParts&(1u<<i)))selectPart(l,i,extend);
        if(!extend)beginLayout(l,TranslatePart,i,p);
        refresh(false);return;
    }
    selectedParts=0;refresh(false);
}
void snapTranslation(float &dx,float &dy){
    snapX=snapY=-1;
    if(!obs_data_get_bool(data(),"float_snap") || modifier(VK_MENU))return;
    const float limit=5*800/controller.Width;
    float bestX=limit,bestY=limit,deltaX=0,deltaY=0;
    auto compare=[&](const RectF &r){
        for(float a:{0.f,.5f,1.f})for(float b:{0.f,.5f,1.f}){
            float x=r.X+b*r.Width,y=r.Y+b*r.Height;
            float tx=x-(originBox.X+a*originBox.Width+dx),ty=y-(originBox.Y+a*originBox.Height+dy);
            if(std::abs(tx)<bestX){bestX=std::abs(tx);deltaX=tx;snapX=x;}
            if(std::abs(ty)<bestY){bestY=std::abs(ty);deltaY=ty;snapY=y;}
        }
    };
    compare({0,0,width,height});
    // Prioritize a deliberate center alignment over a nearby control edge.
    if(snapX==width/2 && bestX<limit*.5f)bestX=0;
    if(snapY==height/2 && bestY<limit*.5f)bestY=0;
    for(int i=0;i<partCount;i++)if(!(selectedParts&(1u<<i)) && initial.visible[i] && enabledPart(i))
        compare(partBounds(initial,1u<<i));
    dx+=deltaX;dy+=deltaY;
}
void moveLayout(float x,float y){
    if(gesture==SortPart){
        if(std::abs(y-grab.y)<4 && targetRow<0)return;
        targetRow=std::clamp(int((y-rowsTop)/32),0,partCount-1);
        panelRefresh();return;
    }
    Point p{(x-controller.X)*800/controller.Width,(y-controller.Y)*520/controller.Height};
    bool slider=gesture==SlideAngle || gesture==SlideSize;
    if(!slider && !recorded && std::hypot(p.x-grab.x,p.y-grab.y)<1.5f)return;
    if(!recorded){snapshot();recorded=true;}
    if(gesture==TranslatePart){
        float dx=p.x-grab.x,dy=p.y-grab.y;
        snapTranslation(dx,dy);
        relocate(initial,dx,dy);
    }else{
        float ratio=1,angle=0;
        const float f=slider?std::clamp((x-drag.r.X)/drag.r.Width,0.f,1.f):0.f;
        if(gesture==ScalePart)ratio=std::hypot(p.x-pivot.x,p.y-pivot.y)/std::max(1.f,std::hypot(grab.x-pivot.x,grab.y-pivot.y));
        if(gesture==SlideSize)ratio=(25+275*f)/initial.percent[moving];
        if(gesture==SlideAngle)angle=360*f-180-initial.degrees[moving];
        if(gesture==TurnPart){
            angle=(std::atan2(p.y-pivot.y,p.x-pivot.x)-std::atan2(grab.y-pivot.y,grab.x-pivot.x))*57.29578f;
            float target=angle+initial.degrees[moving];
            float snap=std::round(target/15)*15-target;
            if(modifier(VK_SHIFT) || (obs_data_get_bool(data(),"float_snap") && !modifier(VK_MENU) && std::abs(snap)<3))angle+=snap;
        }
        for(int i=0;i<partCount;i++)if(selectedParts&(1u<<i))
            ratio=std::clamp(ratio,25.f/initial.percent[i],300.f/initial.percent[i]);
        for(int i=0;i<partCount;i++)if(selectedParts&(1u<<i)){
            auto c=initial.centers[i],delta=spin({c.x-pivot.x,c.y-pivot.y},angle);
            writePosition(i,{pivot.x+ratio*delta.x,pivot.y+ratio*delta.y});
            writeTransform(i,int(std::round(ratio*initial.percent[i])),initial.degrees[i]+int(std::round(angle)));
        }
    }
    schedule();refresh(false);
}
void sortParts(const ComponentLayout &l,unsigned mask,int to){
    // Stable block move, from the back towards the front.
    PartOrder order{};
    int n=0;
    for(int i:l.order)if(!(mask&(1u<<i)))order[n++]=i;
    int pos=std::clamp(to,0,n);
    std::move_backward(order.begin()+pos,order.begin()+n,order.end());
    for(int i:l.order)if(mask&(1u<<i))order[pos++]=i;
    if(l.order==order)return;
    snapshot();
    for(int i=0;i<partCount;i++)obs_data_set_int(data(),partKey(i,"_order").c_str(),order[i]);
    schedule();refresh(false);
}
void endLayout(){
    if(gesture==SortPart && targetRow>=0){
        int old=partCount-1-int(std::find(initial.order.begin(),initial.order.end(),moving)-initial.order.begin());
        if(old!=targetRow)sortParts(initial,selectedParts,partCount-1-targetRow);
    }
    moving=-1;snapX=snapY=-1;targetRow=-1;refresh(false);
}
bool layoutKey(WPARAM key){
    if(!selectedParts || moving>=0 || key<VK_LEFT || key>VK_DOWN)return false;
    auto l=readComponents(data());
    if(frozen(l,selectedParts))return true;
    snapshot();
    float n=modifier(VK_SHIFT)?10.f:1.f;
    relocate(l,key==VK_LEFT?-n:key==VK_RIGHT?n:0,key==VK_UP?-n:key==VK_DOWN?n:0);
    schedule();refresh(false);return true;
}
void layoutAction(Hit hit,float x,float y){
    auto l=readComponents(data());
    int i=hit.index;
    auto flip=[&](const std::string &k){obs_data_set_bool(data(),k.c_str(),!obs_data_get_bool(data(),k.c_str()));};
    switch(hit.action){
    case LayoutToggle:
        snapshot();flip("float_layout");selectedParts=0;scroll=0;break;
    case LayoutSnap:
        snapshot();flip("float_snap");break;
    case LayoutRow:{
        bool extend=modifier(VK_SHIFT)||modifier(VK_CONTROL);
        selectPart(l,i,extend);
        if(!extend)beginLayout(l,SortPart,i,{x,y});
        refresh(false);return;
    }
    case LayoutLock:
        snapshot();flip(partKey(i,"_locked"));break;
    case LayoutShow:
        if(l.locked[i])return;
        snapshot();
        if(!enabledPart(i)){
            obs_data_set_bool(data(),i==8?"lcd_enabled":"logo_lcd",true);
            obs_data_set_bool(data(),partKey(i).c_str(),true);
        }else flip(partKey(i));
        break;
    default:{
        if(!selectedParts || frozen(l,selectedParts))return;
        int focus=firstPart(selectedParts);
        if(hit.action==LayoutSize || hit.action==LayoutAngle){
            drag=hit;
            beginLayout(l,hit.action==LayoutSize?SlideSize:SlideAngle,focus,{x,y});
            moveLayout(x,y);return;
        }
        if(hit.action==LayoutRaise || hit.action==LayoutLower){
            int pos=0,below=0;
            for(int id:l.order){
                if(selectedParts&(1u<<id)){
                    pos=below;
                    if(hit.action==LayoutLower)break;
                }else ++below;
            }
            sortParts(l,selectedParts,pos+(hit.action==LayoutRaise?1:-1));return;
        }
        snapshot();
        if(hit.action==LayoutAlign)alignLayers(l,i);
        if(hit.action==LayoutGroup || hit.action==LayoutSplit){
            unsigned used=0;
            for(int j=0;j<partCount;j++)if(!(selectedParts&(1u<<j)))used|=1u<<l.group[j];
            int group=0;
            if(hit.action==LayoutGroup && multi(selectedParts)){
                group=1;while(used&(1u<<group))++group;
            }
            for(int j=0;j<partCount;j++)if(selectedParts&(1u<<j))
                obs_data_set_int(data(),partKey(j,"_group").c_str(),group);
        }
        if(hit.action==LayoutReset)for(int j=0;j<partCount;j++)if(selectedParts&(1u<<j)){
            writeTransform(j,100,0);
            writePosition(j,{float(parts[j].x),parts[j].y+shoulderOffset(j)});
        }
        break;
    }}
    changed();refresh(false);
}
void drawLayout(Graphics &g){
    const auto l=readComponents(data());
    const float s=controller.Width/800.f;
    Pen borderLine(Color(124,136,157,182),1.f);
    borderLine.SetDashStyle(DashStyleDash);
    g.DrawRectangle(&borderLine,controller);
    if(!selectedParts)return;
    const bool locked=frozen(l,selectedParts);
    auto frame=[&](unsigned mask){
        auto r=partBounds(l,mask);
        return RectF(controller.X+s*r.X,controller.Y+s*r.Y,s*r.Width,s*r.Height);
    };
    auto r=frame(selectedParts);
    Pen edge(Color(locked?0xffdfa776:cyan),1.4f);
    if(multi(selectedParts))for(int i=0;i<partCount;i++)if(selectedParts&(1u<<i))g.DrawRectangle(&borderLine,frame(1u<<i));
    g.DrawRectangle(&edge,r);
    if(locked)return;
    Pen guide(Color(255,241,126,192),1.f);
    if(moving>=0 && snapX>=0)g.DrawLine(&guide,controller.X+snapX*s,controller.Y,controller.X+snapX*s,controller.GetBottom());
    if(moving>=0 && snapY>=0)g.DrawLine(&guide,controller.X,controller.Y+snapY*s,controller.GetRight(),controller.Y+snapY*s);
    float cx=r.X+r.Width/2;
    g.DrawLine(&edge,cx,r.Y,cx,r.Y-18);
    for(float x:{r.X,r.GetRight()})for(float y:{r.Y,r.GetBottom()}){
        box(g,{x-4,y-4,8,8},cyan,1);
        box(g,{x-2.5f,y-2.5f,5,5},dark,1);
    }
    box(g,{cx-5,r.Y-27,10,10},cyan,5);
    box(g,{cx-2.5f,r.Y-24.5f,5,5},dark,3);
}
void drawLayersPanel(Graphics &g,float x,float &y,float span){
    bool on=obs_data_get_bool(data(),"float_layout"),snap=obs_data_get_bool(data(),"float_snap");
    button(g,{x,y,span-111,32},on?L"Floating layout  ·  On":L"Enable floating layout",LayoutToggle,0,on);
    if(!on){
        y+=46;
        text(g,L"Arrange components without the shell.",{x,y,span,27},14,fg,true);y+=30;
        text(g,L"Move, scale and rotate controls on the canvas.",{x,y,span,25},13,muted);y+=26;
        text(g,L"Switch back anytime to restore the shell.",{x,y,span,25},13,muted);y+=36;
        return;
    }
    button(g,{x+span-103,y,103,32},snap?L"Snap  ·  On":L"Snap  ·  Off",LayoutSnap,0,snap);
    y+=42;
    auto l=readComponents(data());
    const bool locked=frozen(l,selectedParts);
    int selected=firstPart(selectedParts);
    float listStart=y+161;
    if(selected>=0){
        auto r=partBounds(l,selectedParts);
        auto label=multi(selectedParts)?Str(L"Selection"):wide_string(parts[selected].label);
        text(g,label,{x,y,span-158,25},14,fg,true);
        auto coords=L"X  "+std::to_wstring(std::lround(r.X+r.Width/2))+L"     Y  "+std::to_wstring(std::lround(r.Y+r.Height/2));
        text(g,coords,{x+span-154,y,154,25},13,muted,false,true);
        y+=29;
        if(!locked){
            auto slider=[&](Action action,Str label,int v,int lo,int hi,const wchar_t *unit){
                text(g,label,{x,y,61,25},13,muted);
                RectF slot(x+64,y,span-126,25);
                box(g,{slot.X,y+11,slot.Width,3},0xff494950,1.5f);
                float a=slot.Width*(v-lo)/(hi-lo);
                if(a>1)box(g,{slot.X,y+11,a,3},cyan,1.5f);
                box(g,{slot.X+a-5,y+7.5f,10,10},fg,5);
                hits.push_back({slot,action});
                text(g,std::to_wstring(v)+unit,{x+span-58,y,58,25},13,fg,false,true);y+=27;
            };
            slider(LayoutSize,L"Size",l.percent[selected],25,300,L"%");
            slider(LayoutAngle,L"Angle",l.degrees[selected],-180,180,L"°");
            y+=5;
            const float cell=(span-15)/6;
            const wchar_t *labels[]={L"Left",L"Mid X",L"Right",L"Top",L"Mid Y",L"Bottom"};
            for(int j=0;j<6;++j)button(g,{x+j*(cell+3),y,cell,29},labels[j],LayoutAlign,j);
            y+=35;
            const float bw=(span-15)/4;
            button(g,{x,y,bw,29},L"Raise",LayoutRaise);
            button(g,{x+bw+5,y,bw,29},L"Lower",LayoutLower);
            bool grouped=l.members(selected)==selectedParts && l.group[selected];
            RectF groupSlot(x+2*(bw+5),y,bw,29);
            if(multi(selectedParts))button(g,groupSlot,grouped?L"Ungroup":L"Group",grouped?LayoutSplit:LayoutGroup);
            else{box(g,groupSlot,0xff28282d);text(g,L"Group",groupSlot,14,0xff85858d,false,true);}
            button(g,{x+3*(bw+5),y,bw,29},L"Reset",LayoutReset);
            y+=38;
        }else{
            text(g,L"Unlock the selected layers to edit them.",{x,y,span,26},13,muted);y+=32;
        }
    }
    if(selected<0){
        text(g,L"Select a layer on the canvas or in the list.",{x,y,span,26},14,fg,true);y+=30;
        text(g,L"Drag a corner to resize. Use the top dot to rotate.",{x,y,span,25},13,muted);y+=26;
        text(g,L"Ctrl-click multiple layers to group or align them.",{x,y,span,25},13,muted);y+=26;
    }
    y=std::max(y,listStart);
    text(g,L"Layers",{x,y,73,27},14,fg,true);
    text(g,L"Drag to reorder  ·  Ctrl-click to select more",{x+70,y,span-70,27},12,muted);
    y+=30;rowsTop=y;
    for(int row=0;row<partCount;++row){
        int id=l.order[partCount-1-row];
        bool chosen=(selectedParts&(1u<<id))!=0;
        bool active=l.visible[id] && enabledPart(id);
        RectF rect(x,y,span,30);
        box(g,rect,chosen?0xff293e4c:0xff28282d,5);
        if(chosen)box(g,{x,y+6,3,18},cyan,1.5f);
        text(g,L"≡",{x+5,y,26,30},16,muted,false,true);
        text(g,wide_string(parts[id].label),{x+35,y,span-160,30},14,active?fg:muted,chosen);
        if(l.group[id])text(g,L"G"+std::to_wstring(l.group[id]),{x+span-122,y,43,30},12,cyan,false,true);
        if(y+30>56 && y<h-66){
            hits.push_back({rect,LayoutRow,id});
            hits.push_back({{x+span-77,y,37,30},LayoutShow,id});
            hits.push_back({{x+span-39,y,37,30},LayoutLock,id});
        }
        text(g,active?L"\uE7B3":L"\uED1A",{x+span-77,y,37,30},15,active?fg:muted,false,true,true);
        text(g,l.locked[id]?L"\uE72E":L"\uE785",{x+span-39,y,37,30},14,l.locked[id]?0xffffc389:muted,false,true,true);
        if(moving>=0 && gesture==SortPart && row==targetRow)
            box(g,{x,y+(row>partCount-1-int(std::find(l.order.begin(),l.order.end(),moving)-l.order.begin())?30.f:0.f),span,2},cyan,0);
        y+=32;
    }
    y+=6;
    text(g,L"Drag corners to resize and the top dot to rotate.",{x,y,span,23},13,muted);y+=23;
    text(g,L"Arrow keys nudge. Hold Alt to bypass snapping.",{x,y,span,23},13,muted);y+=27;
}
