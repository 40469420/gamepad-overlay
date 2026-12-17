// The bezel and glass are drawn once, after compositing all content.
RectF readable_panel(RectF r,bool notch){
    if(notch){r.Height=r.GetBottom()-163.f;r.Y=163.f;}
    return r;
}
void panel_text(Graphics &g,const wchar_t *s,RectF r,float h,Color c){
    FontFamily family(L"Segoe UI");
    Font font(&family,h,FontStyleBold,UnitPixel);
    SolidBrush brush(c);
    StringFormat format;
    format.SetAlignment(StringAlignmentCenter);
    format.SetLineAlignment(StringAlignmentCenter);
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    g.DrawString(s,-1,&font,r,&format,&brush);
}
// Keep every mark centered by its visible outline. Symbol font fallback and
// baseline differences are particularly noticeable on the small Xbox glass.
void historyMark(Graphics &g,int key,bool ps,float x,float y,float size,Color ink){
    const auto saved=g.Save();
    g.TranslateTransform(x,y);
    g.ScaleTransform(size,size);
    Pen pen(ink,.075f);
    pen.SetLineJoin(LineJoinRound);
    pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    const auto line=[&](float a,float b,float c,float d){g.DrawLine(&pen,a,b,c,d);};
    if(key<4){
        constexpr float rotation[]={0,180,-90,90};
        g.RotateTransform(rotation[key]);
        pen.SetWidth(.092f);
        line(0,.24f,0,-.23f);line(-.2f,-.03f,0,-.23f);line(.2f,-.03f,0,-.23f);
    }else if(key==4){
        for(float h:{-.18f,0.f,.18f})line(-.23f,h,.23f,h);
    }else if(key==5 && ps){
        line(-.23f,-.07f,-.14f,.09f);line(0,-.22f,0,.02f);line(.23f,-.07f,.14f,.09f);
        line(-.08f,.21f,.08f,.21f);
    }else if(key==5){
        pen.SetWidth(.058f);
        g.DrawRectangle(&pen,-.26f,-.21f,.34f,.28f);
        SolidBrush bg(Color(255,21,25,33));
        g.FillRectangle(&bg,-.08f,-.07f,.34f,.28f);
        g.DrawRectangle(&pen,-.08f,-.07f,.34f,.28f);
    }else if(ps && key>=12 && key<=15){
        switch(key){
        case 12:line(-.195f,-.195f,.195f,.195f);line(.195f,-.195f,-.195f,.195f);break;
        case 13:g.DrawEllipse(&pen,-.238f,-.238f,.476f,.476f);break;
        case 14:g.DrawRectangle(&pen,-.208f,-.208f,.416f,.416f);break;
        case 15:{
            PointF triangle[]={{0,-.257f},{.256f,.19f},{-.256f,.19f}};
            g.DrawPolygon(&pen,triangle,3);break;
        }}
    }else{
        const wchar_t *xbox[]={L"LS",L"RS",L"LB",L"RB",L"",L"",L"A",L"B",L"X",L"Y",L"LT",L"RT"};
        const wchar_t *sony[]={L"L3",L"R3",L"L1",L"R1",L"",L"",L"",L"",L"",L"",L"L2",L"R2"};
        const auto *s=(ps?sony:xbox)[key-6];
        static const wchar_t familyName[]=L"Segoe UI";
        FontFamily family(familyName);
        GraphicsPath outline;
        outline.AddString(s,-1,&family,FontStyleBold,64.f,PointF(0,0),StringFormat::GenericTypographic());
        RectF b;outline.GetBounds(&b);
        if(b.Width>0 && b.Height>0){
            const float k=std::min(.72f/b.Width,(key>=12 && key<16?.52f:.42f)/b.Height);
            Matrix m(k,0,0,k,-(b.X+b.Width*.5f)*k,-(b.Y+b.Height*.5f)*k);
            outline.Transform(&m);
            SolidBrush fill(ink);
            g.FillPath(&fill,&outline);
        }
    }
    g.Restore(saved);
}
void draw_inputs(Graphics &g,const Overlay &o,RectF r){
    const auto &cfg=o.settings;
    const int n=std::clamp(cfg.panel.history_size,3,10);
    const int count=std::min(n,int(o.presses.size()));
    if(!count)return;
    const int rows=n>=8?2:1,cols=(n+rows-1)/rows;
    const float pitch=std::min((r.Width-10)/cols,(r.Height-6)/rows);
    const float d=pitch*.86f;
    const float pulse=std::clamp(1.f-float(o.time-o.last_press)/.15f,0.f,1.f);
    const auto save=g.Save();
    g.SetClip(r,CombineModeIntersect);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    for(int j=0;j<count;++j){
        const int age=count-1-j,key=o.presses[o.presses.size()-1-age];
        if(key<0 || key>=18 || key==10 || key==11)continue;
        const int row=j/cols,slots=std::min(cols,count-row*cols);
        const float x=r.X+r.Width*.5f+pitch*(j%cols-(slots-1)*.5f);
        const float y=r.Y+r.Height*.5f+pitch*(row-(count>cols?.5f:0.f));
        const bool face=key>=12 && key<16;
        const Color base=face?cfg.face_colors[key-12]:cfg.lcd_color;
        const float fade=1.f-.30f*age/n;
        const float diam=d*(age?1.f:1.f-.16f*pulse*pulse);
        auto channel=[&](BYTE c){return BYTE(std::max(68,int(c))*fade);};
        Color tint(255,channel(base.GetR()),channel(base.GetG()),channel(base.GetB()));
        if(tint.GetR()+tint.GetG()+tint.GetB()<225)tint=Color(255,226,231,241);
        GraphicsPath cap;
        lcd_outline(cap,{x-diam/2,y-diam/2,diam,diam},diam*(face?.49f:.235f));
        SolidBrush pad(Color(249,18,22,30));
        SolidBrush accent(Color(BYTE(age?16:42),tint.GetR(),tint.GetG(),tint.GetB()));
        Pen rim(Color(BYTE(age?132:245),tint.GetR(),tint.GetG(),tint.GetB()),std::max(1.f,diam*.048f));
        g.FillPath(&pad,&cap);g.FillPath(&accent,&cap);g.DrawPath(&rim,&cap);
        historyMark(g,key,cfg.playstation,x,y,diam,tint);
    }
    g.Restore(save);
}
void album_panel(Graphics &g,const Overlay &o,RectF glass,RectF safe){
    if(!o.cover){
        if(o.settings.lcd_mode!=stack_mode)
            panel_text(g,o.track.title.empty()?o.track.status.c_str():L"No artwork",safe,14,o.settings.lcd_color);
        return;
    }
    const float w=float(o.cover->GetWidth()),h=float(o.cover->GetHeight());
    const float factor=std::max(glass.Width/w,glass.Height/h);
    const float sw=glass.Width/factor,sh=glass.Height/factor;
    g.DrawImage(o.cover.get(),glass,(w-sw)/2,(h-sh)/2,sw,sh,UnitPixel);
    if(o.settings.panel.bar && o.track.duration>0){
        const float y=safe.GetBottom()-9;
        SolidBrush bg(Color(175,0,0,0)),bar(o.settings.lcd_color);
        g.FillRectangle(&bg,safe.X+8,y-1,safe.Width-16,5.f);
        g.FillRectangle(&bar,safe.X+9,y,(safe.Width-18)*std::clamp(float(o.track.progress),0.f,1.f),3.f);
    }
}
void panel_logo(Graphics &g,Overlay &o,float x,float y,float d){
    if(o.panel_mark){
        auto &mark=*o.panel_mark;
        const float f=d/std::max(mark.GetWidth(),mark.GetHeight());
        const float w=f*mark.GetWidth(),h=f*mark.GetHeight();
        const auto save=g.Save();
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        g.DrawImage(&mark,RectF(x-w/2,y-h/2,w,h),0.f,0.f,float(mark.GetWidth()),float(mark.GetHeight()),UnitPixel);
        g.Restore(save);
    }
}
void panel_animation(Graphics &g,Overlay &o,RectF full,RectF safe){
    const auto &p=o.settings.panel;
    const auto c=o.settings.lcd_color;
    const float t=float(o.time);
    const float cx=safe.X+safe.Width/2,cy=safe.Y+safe.Height/2;
    SolidBrush bg(Color(255,5,7,10)),ink(c);
    g.FillRectangle(&bg,full);
    if(o.starting){
        if(o.boot_gif.image){draw_gif(g,o.boot_gif,safe,false,0,0);return;}
        const float progress=std::clamp(float(o.time-o.boot_at)/p.duration,0.f,1.f);
        const float ease=1-std::pow(1-progress,3.f);
        panel_logo(g,o,cx,cy-3,safe.Height*(.38f+.32f*ease));
        g.FillRectangle(&ink,cx-safe.Width*.29f,safe.GetBottom()-6,safe.Width*.58f*ease,1.6f);
    }else if(p.saver==1){
        const auto bounce=[](float x){return 1-std::abs(std::fmod(x,2.f)-1);};
        const float d=safe.Height*.49f;
        panel_logo(g,o,safe.X+4+d/2+(safe.Width-d-8)*bounce(t*.33f),
                   safe.Y+3+d/2+(safe.Height-d-6)*bounce(t*.53f),d);
    }else if(p.saver==2){
        FontFamily family(L"Consolas");
        Font font(&family,10,FontStyleRegular,UnitPixel);
        for(int col=0;col*10<full.Width;++col){
            const float y=std::fmod(t*(25+(col*17)%46)+col*73,full.Height+70);
            for(int j=0;j<7;++j){
                const float row=y-j*10;
                if(row<-10||row>full.Height)continue;
                wchar_t str[]={wchar_t(L'0'+(col*23+j*13+int(t*6))%10),0};
                SolidBrush digit(j?Color(BYTE(200-28*j),c.GetR(),c.GetG(),c.GetB()):Color(255,246,254,255));
                g.DrawString(str,1,&font,PointF(full.X+col*10,full.Y+row),&digit);
            }
        }
    }else if(p.saver==3){
        SYSTEMTIME now;GetLocalTime(&now);
        wchar_t s[16];swprintf_s(s,L"%02d:%02d:%02d",now.wHour,now.wMinute,now.wSecond);
        panel_text(g,s,safe,std::min(safe.Height*.56f,safe.Width*.19f),c);
    }else panel_logo(g,o,cx,cy,safe.Height*(.66f+.12f*std::sin(t*2)));
}
// Reuse a small transparent surface per source for layer opacity and scaling.
template<class Draw>
void composite_panel(Graphics &g,Overlay &o,RectF full,const LcdLayer &layer,Draw draw){
    if(layer.alpha<=0)return;
    if(layer.alpha>=1 && !layer.x && !layer.y && layer.scale==1){draw(g);return;}
    const int w=int(full.Width),h=int(full.Height);
    auto &bmp=o.layer_surface;
    if(!bmp || bmp->GetWidth()!=UINT(w)||bmp->GetHeight()!=UINT(h))
        bmp=std::make_unique<Bitmap>(w,h,PixelFormat32bppPARGB);
    {
        Graphics out(bmp.get());
        out.Clear(Color(0,0,0,0));
        out.SetSmoothingMode(SmoothingModeAntiAlias);
        out.SetInterpolationMode(InterpolationModeHighQualityBilinear);
        out.TranslateTransform(-full.X,-full.Y);
        draw(out);
    }
    ColorMatrix m={{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,layer.alpha,0},{0,0,0,0,1}}};
    ImageAttributes attr;attr.SetColorMatrix(&m);
    const float shift=(1-layer.scale)*.5f;
    RectF dst(full.X+(shift+layer.x)*w,full.Y+(shift+layer.y)*h,w*layer.scale,h*layer.scale);
    g.DrawImage(bmp.get(),dst,0,0,w,h,UnitPixel,&attr);
}
