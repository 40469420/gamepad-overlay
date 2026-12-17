// The compact editor uses the existing OBS properties and hit routing. Search,
// favorites, undo and the live preview therefore edit the same source values.
void drawButtonPanel(Graphics &g,float x,float &y,float span){
    const int selectedId=fxSelected(data());
    const bool ps=pads110::isPS(data());
    const auto label=[&](int i){return wide_string(fxNames[ps][i]);};
    const auto values=fxEditorValues(data(),selectedId);
    const auto field=[&](int i){
        return obs_properties_get(props.get(),fxKey(selectedId,fxFields[i]).c_str());
    };
    auto hit=[&](RectF r,Action a,int index=0,obs_property_t *p=nullptr){
        if(r.Y<h-66 && r.GetBottom()>56)hits.push_back({r,a,index,p});
    };
    auto rule=[&](){box(g,{x,y,span,1},border,0);};
    auto action=[&](RectF r,const Str &caption,Action a,bool enabled=true){
        box(g,r,enabled?0xff303035:0xff26262a);
        text(g,caption,r,13,enabled?fg:0xff84848b,false,true);
        if(enabled)hit(r,a);
    };
    // Two rows keep every control one click away. The glyphs are paths so
    // the PlayStation shapes and arrows don't depend on installed fonts.
    auto selector=[&](int i,float left,float width){
        const bool current=i==selectedId;
        const bool custom=obs_data_get_int(data(),fxKey(i,fxFields[0]).c_str())!=0;
        RectF r(left,y,width,33);
        box(g,r,current?fg:0xff303035,7);hit(r,FxPick,i);
        const float a=left+width*.5f,b=y+16.5f;
        DWORD ink=current?dark:fg;
        Pen pen(Color(ink),1.7f);pen.SetLineJoin(LineJoinRound);
        pen.SetStartCap(LineCapRound);pen.SetEndCap(LineCapRound);
        if(i<4){
            const float u=i==2?-1.f:i==3?1.f:0.f,v=i==0?-1.f:i==1?1.f:0.f;
            g.DrawLine(&pen,a-u*6,b-v*6,a+u*6,b+v*6);
            for(float s:{-1.f,1.f})g.DrawLine(&pen,a+u*6,b+v*6,a+u+v*s*5,b+v-u*s*5);
        }else if(ps && i>=12 && i<=15){
            if(i==12){
                g.DrawLine(&pen,a-5,b-5,a+5,b+5);
                g.DrawLine(&pen,a+5,b-5,a-5,b+5);
            }else if(i==13)g.DrawEllipse(&pen,a-6,b-6,12.f,12.f);
            else if(i==14)g.DrawRectangle(&pen,a-5.5f,b-5.5f,11.f,11.f);
            else{
                PointF p[]={{a,b-6.5f},{a-7,b+5.5f},{a+7,b+5.5f}};
                g.DrawPolygon(&pen,p,3);
            }
        }else text(g,label(i),r,14,ink,true,true);
        if(custom){
            box(g,{r.GetRight()-8,y+4,4,4},ink,2);
        }
    };
    text(g,L"Pick a button here or on the controller.",{x,y,span,19},13,muted);
    y+=27;
    const float block=(span-14)/2;
    for(int k=0;k<8;++k){
        constexpr int keys[]={12,13,14,15,0,1,2,3};
        const float cell=(block-12)/4;
        selector(keys[k],x+(k/4)*(block+14)+(k%4)*(cell+4),cell);
    }
    y+=39;
    for(int k=0;k<6;++k){
        constexpr int keys[]={8,9,16,17,6,7};
        const float pair=(span-28)/3,cell=(pair-4)/2;
        selector(keys[k],x+(k/2)*(pair+14)+(k%2)*(cell+4),cell);
    }
    y+=48;
    rule();y+=10;
    const auto group=wide_string(fxGroups[fxGroup(selectedId)]);
    text(g,label(selectedId),{x,y,span-116,23},17,fg,true);
    text(g,group,{x,y+22,span-116,20},12,muted);
    RectF demo(x+span-105,y+3,105,35);
    box(g,demo,fg,7);hit(demo,FxDemo);
    PointF play[]={{demo.X+15,y+15},{demo.X+15,y+26},{demo.X+24,y+20.5f}};
    SolidBrush triangle{Color(dark)};g.FillPolygon(&triangle,play,3);
    text(g,L"Preview",{demo.X+30,demo.Y,73,35},14,dark,true);
    y+=51;
    auto menu=[&](int i,float start,float width,const wchar_t *name){
        auto *p=field(i);
        text(g,name,{start,y,width,20},13,muted);
        RectF r(start,y+24,width,35);
        box(g,r,dropdown==p?0xff44444b:0xff303035);
        const auto caption=wide_string(obs_property_list_item_name(p,values[i]));
        text(g,caption,{start+9,r.Y,width-33,35},13);
        const float cx=r.GetRight()-16,cy=r.Y+17,d=dropdown==p?-2.f:2.f;
        Pen pen(Color(fg),1.25f);
        g.DrawLine(&pen,cx-4,cy-d,cx,cy+d);g.DrawLine(&pen,cx,cy+d,cx+4,cy-d);
        hit(r,FieldClick,0,p);
    };
    const bool custom=values[0]!=Normal;
    menu(0,x,custom?span*.57f:span,L"Press animation");
    if(custom)menu(1,x+span*.57f+10,span*.43f-10,L"On release");
    y+=70;
    if(custom){
        // Share one palette between the three channels. Swatch and HEX
        // still route to the same native editors as other color fields.
        const float tab=(span-12)/3;
        for(int i=2;i<=4;++i){
            bool active=i==fxChannel;
            RectF r(x+(i-2)*(tab+6),y,tab,34);
            box(g,r,active?0xffa5a5ae:0xff303035,6);
            if(active)box(g,{r.X+1,y+1,tab-2,32},0xff3b3b42,5);
            box(g,{r.X+9,y+10,14,14},color(values[i]).GetValue(),4);
            text(g,wide_string(fxFields[i].title),{r.X+28,y,tab-30,34},13,fg,active);
            hit(r,SelectFxColor,i,field(i));
            hit({r.X+5,y+5,22,24},FieldClick,i,field(i));
        }
        y+=42;
        auto *p=field(fxChannel);
        const DWORD c=values[fxChannel];
        box(g,{x,y,116,34},0xff303035);
        box(g,{x+6,y+6,22,22},color(c).GetValue(),4);
        wchar_t hex[10];swprintf_s(hex,L"#%02X%02X%02X",GetRValue(c),GetGValue(c),GetBValue(c));
        text(g,hex,{x+34,y,81,34},14,fg);
        hit({x,y,32,34},FieldClick,0,p);
        hit({x+32,y,84,34},Hex,0,p);
        RectF drop(x+122,y,34,34);
        bool picking=sampling && sampleKey==obs_property_name(p);
        box(g,drop,picking?fg:0xff303035);
        auto saved=g.Save();g.TranslateTransform(drop.X+17,y+17);g.RotateTransform(45.f);
        Pen tip(Color(picking?dark:fg),1.5f);
        tip.SetLineJoin(LineJoinRound);
        PointF tube[]={{-2.3f,-3},{-2.3f,5},{0,9},{2.3f,5},{2.3f,-3}};
        g.DrawLines(&tip,tube,5);g.DrawLine(&tip,-4.5f,-3.f,4.5f,-3.f);
        g.DrawRectangle(&tip,-1.8f,-8.f,3.6f,5.f);g.Restore(saved);
        hit(drop,Dropper,0,p);
        float step=std::min(28.f,(span-164)/7.f);
        for(size_t k=0;k<recent.size();++k){
            const float size=step-5;
            RectF sw(x+span-(recent.size()-k)*step+5,y+(34-size)*.5f,size,size);
            box(g,sw,color(recent[k]).GetValue(),5);
            hit(sw,Swatch,int(k),p);
        }
        y+=49;rule();y+=10;
        auto range=[&](int i,int column,const wchar_t *title){
            auto *p=field(i);
            const float left=x+column*(block+14);
            int v=values[i];
            const float t=float(v-fxFields[i].lo)/float(fxFields[i].hi-fxFields[i].lo);
            const auto label=std::to_wstring(v)+(i==7?L" ms":L"%");
            text(g,title,{left,y,block-58,21},13);
            text(g,label,{left+block-61,y,65,21},12,fg,true,true);
            box(g,{left+6,y+32,block-12,4},0xff53535b,2);
            float len=t*(block-12);
            if(len>0)box(g,{left+6,y+32,len,4},fg,2);
            box(g,{left+len,y+28,12,12},fg,6);
            hit({left+6,y+21,block-12,26},FieldClick,0,p);
        };
        range(6,0,L"Speed");range(7,1,L"Duration");y+=49;
        range(8,0,L"Size");range(9,1,L"Opacity");y+=49;
        range(5,0,L"Glow power");range(10,1,L"Press depth");y+=49;
    }else{
        text(g,L"Choose an animation to edit colors, timing and depth.",{x,y,span,22},12,muted);
        y+=30;
    }
    y+=6;rule();y+=13;
    float third=(span-12)/3;
    action({x,y,third-12,33},L"Copy",FxCopy);
    action({x+third-6,y,third+4,33},copied<0?L"Paste":L"Paste "+label(copied),FxPaste,copied>=0);
    action({x+2*third+4,y,third+8,33},L"Apply to group",FxGroup);
    y+=39;
    for(int j=0;j<2;++j){
        RectF r(x+j*(block+14),y,block,29);
        text(g,j?L"Reset group":L"Reset button",r,13,muted,false,true);
        hit(r,j?FxClearGroup:FxClear);
    }
    y+=29;
}
