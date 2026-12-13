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
void draw_inputs(Graphics &g,const Overlay &o,RectF r){
    const auto &cfg=o.settings;
    const int n=cfg.panel.history_size;
    const float pitch=(r.Width-8)/n,d=std::min(pitch-2,r.Height*.71f);
    const float shift=pitch*std::pow(std::max(0.f,1-float(o.time-o.last_press)/.15f),3.f);
    const wchar_t *xbox[]={L"\u2191",L"\u2193",L"\u2190",L"\u2192",L"Menu",L"View",L"LS",L"RS",L"LB",L"RB",L"",L"",L"A",L"B",L"X",L"Y",L"LT",L"RT"};
    const wchar_t *sony[]={L"\u2191",L"\u2193",L"\u2190",L"\u2192",L"Opt",L"Share",L"L3",L"R3",L"L1",L"R1",L"",L"",L"\u00d7",L"\u25cb",L"\u25a1",L"\u25b3",L"L2",L"R2"};
    int i=0;
    for(auto it=o.presses.rbegin();it!=o.presses.rend() && i<=n;++it,++i){
        const int key=*it;
        const float x=r.GetRight()-4-pitch*(i+.5f)+shift,y=r.Y+r.Height*.5f;
        const float age=1.f-.55f*i/n;
        const bool face=key>=12&&key<16;
        const Color base=face?cfg.face_colors[key-12]:cfg.lcd_color;
        const Color c(BYTE(255*age),base.GetR(),base.GetG(),base.GetB());
        const wchar_t *s=cfg.playstation?sony[key]:xbox[key];
        GraphicsPath cap;
        lcd_outline(cap,{x-d/2,y-d/2,d,d},face?d*.49f:d*.24f);
        SolidBrush pad(Color(BYTE(208*age),9,12,17));
        Pen rim(c,1.f);
        g.FillPath(&pad,&cap);g.DrawPath(&rim,&cap);
        panel_text(g,s,{x-pitch/2,y-d*.65f,pitch,d*1.3f},d*std::min(.61f,1.36f/wcslen(s)),c);
    }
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
