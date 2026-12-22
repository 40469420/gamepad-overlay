// Effects that sample the current frame need the same pivot, scale and angle
// as the Graphics transform used to draw the well.
struct WellBackdrop {
    const Overlay &o;
    Point center;
    float c=1,s=0;
    WellBackdrop(const Overlay &source,size_t side,Point origin):o(source),center(origin){
        if(!o.settings.floating)return;
        float a=o.settings.degrees[side]*.017453293f,k=o.settings.percent[side]*.01f;
        c=k*std::cos(a);s=k*std::sin(a);
    }
    float sample(int x,int y,int channel)const{
        if(c!=1 || s!=0){
            float dx=x-center.x,dy=y-center.y;
            x=int(std::round(center.x+c*dx-s*dy));
            y=int(std::round(center.y+s*dx+c*dy));
        }
        if(unsigned(x)>=width || unsigned(y)>=height)return 0;
        return o.pixels[(y*width+x)*4+channel];
    }
};
// Composite only the stick's bounding square. Unmodified legacy layers bypass this path.
template<class Paint>
void composeWell(Graphics &g,Overlay &o,size_t side,int id,Point center,float r,Paint paint){
    auto &t=o.settings.tuning[side][id];
    auto &scene=o.scenes[side];
    const int style=o.settings.well_style[side];
    bool background=id==layer_count,modern=background && style>=pond;
    if(!modern && !t.custom){paint(g);return;}
    if(t.alpha==0)return;
    // A stock opaque pond can be rasterized at its final diameter. Copy
    // horizontal spans inside the rim, avoiding a second scaled GDI+ draw
    // through a curved clip. Transformed and translucent layers use GDI+.
    const bool direct=background && style==pond && !o.settings.floating && !t.custom;
    const int n=modern && !direct?112:2*int(std::ceil(r));
    if(n<2)return;
    auto &pixels=modern?scene.pixels:scene.scratch;
    const double frame=std::floor(o.time*backgroundRate(o,style));
    bool cached=modern && scene.cachedStyle==style && scene.rendered==frame && pixels.size()==size_t(n*n);
    if(!cached)pixels.assign(n*n,0);
    Bitmap tile(n,n,n*4,PixelFormat32bppARGB,reinterpret_cast<BYTE*>(pixels.data()));
    if(!cached){
        if(modern){
            float clock=float(std::fmod(scene.clock,4096.))+side*3.17f;
            paintField(pixels.data(),n,style,scene,clock,t);
            Graphics local(&tile);local.SetSmoothingMode(SmoothingModeAntiAlias);
            paintDetails(local,n*.5f,style,scene,clock,t);
            scene.cachedStyle=style;scene.rendered=frame;
        }else{
            Graphics local(&tile);local.SetSmoothingMode(SmoothingModeAntiAlias);
            local.TranslateTransform(n*.5f-center.x,n*.5f-center.y);paint(local);
        }
        if(t.custom){
            const bool gradient=t.palette && (background || id<chromatic || id==trail_layer);
            if(t.blend && !background)g.Flush(FlushIntentionSync);
            const int x0=int(center.x)-n/2,y0=int(center.y)-n/2;
            const WellBackdrop backdrop(o,side,center);
            if(t.power>0){
                auto &blur=scene.blur;
                blur.resize(n*n);
                for(int j=0;j<n;j++)for(int i=0;i<n;i++){
                    DWORD p=pixels[j*n+i];
                    blur[j*n+i]=BYTE(((p>>24)*std::max({p&255,(p>>8)&255,(p>>16)&255}))/255);
                }
                // Two running box sums form a compact halo without per-pixel kernels.
                auto pass=[&](int a,int step){
                    int sum=0;BYTE values[256];
                    for(int j=-4;j<n;j++){
                        if(j+4<n)sum+=blur[a+(j+4)*step];
                        if(j>=5)sum-=blur[a+(j-5)*step];
                        if(j>=0)values[j]=BYTE(sum/9);
                    }
                    for(int j=0;j<n;j++)blur[a+j*step]=values[j];
                };
                for(int j=0;j<n;j++)pass(j*n,1);
                for(int j=0;j<n;j++)pass(j,n);
            }
            for(int j=0;j<n;j++)for(int i=0;i<n;i++){
                int ix=j*n+i;
                DWORD p=pixels[ix];float alpha=(p>>24)/255.f;
                float halo=t.power>0?scene.blur[ix]*t.power/255.f:0;
                if(!alpha && !halo)continue;
                Color src(p);
                float lum=(src.GetR()+2*src.GetG()+src.GetB())/1020.f;
                if(gradient)src=mix7(t.a,t.b,background?lum:float(i+j)/(2*n));
                float out=sat7(alpha+halo);
                auto channel=[&](float v,float glow,int ch){
                    v=(v*alpha*(gradient&&background?sat7(lum*2):1)+halo*glow)/out;
                    if(!t.blend)return v;
                    float base=background?float((p>>ch)&255):0;
                    if(!background)base=backdrop.sample(x0+i,y0+j,ch/8);
                    return t.blend==1?v+base:t.blend==2?v+base-v*base/255:v*base/255;
                };
                pixels[ix]=(DWORD(out*t.alpha*255)<<24)|(rgb7(channel(src.GetR(),t.halo.GetR(),16),
                    channel(src.GetG(),t.halo.GetG(),8),channel(src.GetB(),t.halo.GetB(),0))&0xffffff);
            }
        }
    }
    if(direct){
        g.Flush(FlushIntentionSync);
        const int cx=int(std::round(center.x)),cy=int(std::round(center.y));
        for(int j=0;j<n;++j){
            const int y=cy+j-n/2;
            const float dy=y+.5f-center.y;
            if(unsigned(y)>=height || std::abs(dy)>=r)continue;
            const float span=std::sqrt(r*r-dy*dy);
            const int left=std::max({0,cx-n/2,int(std::ceil(center.x-span-.5f))});
            const int right=std::min({int(width),cx+n/2,int(std::ceil(center.x+span-.5f))});
            if(right>left)std::memcpy(o.pixels.data()+(y*width+left)*4,
                pixels.data()+(j*n+left-cx+n/2),(right-left)*4);
        }
        return;
    }
    auto saved=g.Save();
    g.SetInterpolationMode(InterpolationModeBilinear);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.DrawImage(&tile,RectF(center.x-r,center.y-r,r*2,r*2),0.f,0.f,float(n),float(n),UnitPixel);
    g.Restore(saved);
}
