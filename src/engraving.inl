// Composite the recessed lettering into the artwork before the Studio
// projection so the grip, surface detail and reflection stay registered.
void engraveGrip(Graphics &g,Overlay &o){
    const bool sub=!o.stream.engraving.empty();
    const bool studio=o.settings.studio.mode==2;
    if(o.settings.floating || (!sub && (!studio || (o.engraving.empty() && !o.emblem))))return;
    const auto &name=sub?o.stream.engraving:o.engraving;
    auto state=g.Save();
    g.TranslateTransform(129.f,360.f);
    g.RotateTransform(11.f);
    if(sub)g.SetClip(RectF(-82,-45,164*o.stream.reveal,90),CombineModeIntersect);
    if(studio && o.emblem){
        const float top=name.empty()?-24.f:-39.f;
        for(int edge:{1,-1,0}){
            float value=edge>0?1.f:0.f;
            ColorMatrix tint{};
            tint.m[3][3]=edge?.78f:.53f;
            tint.m[4][0]=tint.m[4][1]=tint.m[4][2]=value;
            tint.m[4][4]=1.f;
            ImageAttributes attr;
            attr.SetColorMatrix(&tint);
            g.DrawImage(o.emblem.get(),RectF(-24,top+edge,48,48),0.f,0.f,48.f,48.f,UnitPixel,&attr);
        }
    }
    if(!name.empty()){
        const float y=studio && o.emblem?18.f:0.f;
        FontFamily family(L"Segoe UI");
        StringFormat fmt(StringFormat::GenericTypographic());
        fmt.SetAlignment(StringAlignmentCenter);fmt.SetLineAlignment(StringAlignmentCenter);
        GraphicsPath path;
        path.AddString(name.c_str(),-1,&family,FontStyleBold,22.f,PointF(0,0),&fmt);
        RectF box;path.GetBounds(&box);
        float fit=std::min(1.f,150.f/std::max(1.f,box.Width));
        g.TranslateTransform(0,y);
        g.ScaleTransform(fit,fit);
        SolidBrush highlight(Color(192,255,255,255)),shadow(Color(207,2,6,10)),base(Color(122,18,19,25));
        g.TranslateTransform(0.f,1.35f);g.FillPath(&highlight,&path);
        g.TranslateTransform(0.f,-2.35f);g.FillPath(&shadow,&path);
        g.TranslateTransform(0.f,1.f);g.FillPath(&base,&path);
    }
    g.Restore(state);
}
