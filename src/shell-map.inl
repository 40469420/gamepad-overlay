// Work in the 800 x 520 overlay canvas for both baked PNG and live GIF skins.
// The last projection into the source artwork is the inverse of the shell blit.
struct ShellMap {
    int fit{},scale=100,x{},y{},angle{},opacity=100;
    bool operator==(const ShellMap &b)const{
        return fit==b.fit && scale==b.scale && x==b.x && y==b.y && angle==b.angle && opacity==b.opacity;
    }
};
struct MapControl {const char *key,*name;int initial,lo,hi;};
constexpr MapControl mapControls[]={
    {"skin_zoom","Texture scale (%)",100,10,400},
    {"skin_x","Horizontal offset (%)",0,-100,100},
    {"skin_y","Vertical offset (%)",0,-100,100},
    {"skin_angle","Texture rotation (degrees)",0,-180,180},
    {"skin_opacity","Texture opacity (%)",100,0,100}
};
ShellMap readMap(obs_data_t *v){
    auto get=[&](int i){
        const auto &c=mapControls[i];
        return int(std::clamp<long long>(obs_data_get_int(v,c.key),c.lo,c.hi));
    };
    return {int(std::clamp(obs_data_get_int(v,"skin_map"),0LL,4LL)),get(0),get(1),get(2),get(3),get(4)};
}
void mapProperties(obs_properties_t *props){
    auto *fit=obs_properties_add_list(props,"skin_map","Texture mapping",OBS_COMBO_TYPE_LIST,OBS_COMBO_FORMAT_INT);
    int i=0;
    for(auto name:{"Stretch","Fill","Fit","Tile","Mirror tile"})obs_property_list_add_int(fit,name,i++);
    for(auto &c:mapControls)obs_properties_add_int_slider(props,c.key,c.name,c.lo,c.hi,1);
}
void mapSkin(Graphics &g,Image &image,const ShellMap &m,bool baked){
    if(!m.opacity || !image.GetWidth() || !image.GetHeight())return;
    const Rect rect=baked?Rect(-21,-47,842,559):Rect(0,0,800,520);
    if(!m.fit && m.scale==100 && !m.x && !m.y && !m.angle){
        g.DrawImage(&image,rect);
        return;
    }
    const float w=float(image.GetWidth()),h=float(image.GetHeight());
    float sx=800.f/w,sy=520.f/h;
    if(m.fit==1)sx=sy=std::max(sx,sy);
    if(m.fit==2)sx=sy=std::min(sx,sy);
    if(m.fit>=3)sx=sy=std::min(1.f,std::max(sx,sy));
    sx*=m.scale*.01f;sy*=m.scale*.01f;
    auto state=g.Save();
    g.SetInterpolationMode(baked?InterpolationModeHighQualityBicubic:InterpolationModeBilinear);
    g.TranslateTransform(float(rect.X),float(rect.Y));
    g.ScaleTransform(rect.Width/800.f,rect.Height/520.f);
    g.TranslateTransform(400.f+8.f*m.x,260.f+5.2f*m.y);
    g.RotateTransform(float(m.angle));
    g.ScaleTransform(sx,sy);
    g.TranslateTransform(-w*.5f,-h*.5f);
    if(m.fit>=3){
        TextureBrush tile(&image,m.fit==4?WrapModeTileFlipXY:WrapModeTile);
        // Only fill the visible portion at extreme zoom settings.
        RectF visible;g.GetVisibleClipBounds(&visible);
        g.FillRectangle(&tile,visible);
    }else g.DrawImage(&image,RectF(0,0,w,h));
    g.Restore(state);
}
