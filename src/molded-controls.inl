// Small, static, premultiplied sprites. Evaluate subpixel coverage only on cache misses.
namespace molded {
float sat(float x){return std::clamp(x,0.f,1.f);}
float bell(float x){float t=sat(1-x*x);return t*t;}
float noise(int x,int y){
    unsigned n=unsigned(x)*1597334677u+unsigned(y)*3812015801u;
    n=(n^(n>>16))*2246822519u;
    return float((n^(n>>13))&255)/255.f-.5f;
}
struct SampleColor { float r,g,b,a; };
SampleColor shade(Color c,float level,float light,float alpha=1){
    auto ch=[&](int v){return std::clamp(v*level+light,0.f,255.f)*alpha;};
    return {ch(c.GetR()),ch(c.GetG()),ch(c.GetB()),alpha};
}
template<class F> void raster(Graphics &g,float cx,float cy,int range,F sample){
    int x0=int(std::floor(cx))-range,y0=int(std::floor(cy))-range,n=2*range+2;
    std::vector<BYTE> pixels(n*n*4);
    for(int j=0;j<n;++j)for(int i=0;i<n;++i){
        SampleColor sum{};
        const float grain=noise(i,j);
        for(float dy:{-.25f,.25f})for(float dx:{-.25f,.25f}){
            auto c=sample(x0+i-cx+dx,y0+j-cy+dy,grain);
            sum.r+=c.r;sum.g+=c.g;sum.b+=c.b;sum.a+=c.a;
        }
        BYTE *p=pixels.data()+(j*n+i)*4;
        p[0]=BYTE(sum.b*.25f+.5f);p[1]=BYTE(sum.g*.25f+.5f);
        p[2]=BYTE(sum.r*.25f+.5f);p[3]=BYTE(sum.a*63.75f+.5f);
    }
    Bitmap image(n,n,n*4,PixelFormat32bppPARGB,pixels.data());
    auto state=g.Save();
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.DrawImage(&image,Rect(x0,y0,n,n),0,0,n,n,UnitPixel);
    g.Restore(state);
}
void cap(Graphics &g,RectF box,const Settings &cfg,Color base){
    const float rx=box.Width*.5f,ry=box.Height*.5f;
    raster(g,box.X+rx,box.Y+ry,34,[&](float x,float y,float grain){
        float u=x/rx,v=y/ry,d=std::sqrt(u*u+v*v);
        float edge=(1-d)*ry;
        if(edge< -1.5f)return SampleColor{};
        float key=-(cfg.lx*u+cfg.ly*v)*.707107f;
        float level=.80f+.16f*key-.12f*v;
        float light=2+grain*3+bell((key-.46f)*1.7f)*5;
        switch(cfg.capFinish){
        case 1:light+=grain*2;break;
        case 2:light+=32*bell((key-.64f)*4)*sat(1.3f-d)+7*bell((key+.77f)*6);break;
        case 3:light+=bell((edge-5)/4)*(13-10*key)+18*bell((key-.65f)*5);
               level*=.84f+.22f*d;break;
        case 4:light+=10+17*bell((key-.36f)*2.3f)+9*bell((key+.67f)*4)+noise(2,int(y+40))*5;
               level+=.12f*key;break;
        }
        float bevel=sat((edge-.4f)/3.4f);
        light=light*bevel+bell((edge-2.6f)/1.65f)*(13+20*key)+3*(1-bevel);
        // Solid pigment picks up the same soft key as the shell, without
        // saturating the bright channel on the lit side of the button.
        const float exposure=cfg.full_face_color?.83f:1.f;
        return shade(base,(.17f+level*bevel)*exposure,light,sat(edge+1.0f));
    });
}
// Signed distance to the molded key top. Negative values are inside.
float keyDistance(int style,float x,float y){
    float a=std::max(std::abs(x),std::abs(y)),b=std::min(std::abs(x),std::abs(y));
    if(style>=3)return std::sqrt(x*x+y*y)-60.5f;
    float u=a-54,v=b-14;
    float box=std::sqrt(std::max(0.f,u)*std::max(0.f,u)+std::max(0.f,v)*std::max(0.f,v))
             +std::min(0.f,std::max(u,v))-5;
    if(style==2){
        float split=(b-a+6)*.707107f;
        float f=sat(.5f+.1f*(box-split));
        return split+(box-split)*f+5*f*(1-f);
    }
    return box;
}
void dish(Graphics &g,Point center,const Settings &cfg,Color base){
    int style=cfg.padStyle;
    raster(g,center.x,center.y,70,[&](float x,float y,float grain){
        const float d=std::sqrt(x*x+y*y),rim=65.6f-d;
        if(rim< -1)return SampleColor{};
        float key=-(cfg.lx*x+cfg.ly*y)*.0116f;
        float inside=-keyDistance(style,x,y);
        float recess=8+grain*3+12*bell((rim-2.4f)/1.6f)*(1-key)+sat((rim-3)/12)*(12+7*key);
        auto seat=shade(Color(255,23,23,26),.16f,recess,sat(rim+.85f));
        if(inside<-.6f)return seat;
        float slope=(keyDistance(style,x+.6f,y)-keyDistance(style,x-.6f,y))*cfg.lx+
                    (keyDistance(style,x,y+.6f)-keyDistance(style,x,y-.6f))*cfg.ly;
        slope=std::clamp(-slope*.59f,-1.f,1.f);
        float level=.78f+.10f*key-.06f*y/60;
        float light=grain*4+2+4*bell((key-.4f)*2);
        if(style<=2)level+=.06f*sat((d-28)/24);
        if(style==3){
            float r=d/61;
            level=.86f-.17f*key+.12f*r*r;
            light+=9+19*bell((key+.35f)*2.7f)+10*bell((key-.73f)*4)+noise(8,int(d*2))*4;
        }else if(style==4){
            // The diagonal facets roll up from a shallow central cross.
            float a=std::abs(x),b=std::abs(y);
            float cross=std::min(a,b)-20;
            float side=sat((cross+1.4f)/2.8f);
            float plane=(std::copysign(1.f,x)*cfg.lx+std::copysign(1.f,y)*cfg.ly)*.5f;
            level+=side*(.24f*plane-.13f)+.14f*sat((std::max(a,b)-23)/30);
            light+=bell(cross/1.5f)*(4+8*plane)+bell((std::max(a,b)-20)/1.3f)*sat(-cross/5)*2;
        }
        float bevel=sat(inside/3.8f);
        level*=.28f+.72f*bevel;
        light+=bell((inside-2.4f)/1.8f)*(12+22*slope);
        if(!cfg.playstation){
            float a=std::max(std::abs(x),std::abs(y)),b=std::min(std::abs(x),std::abs(y));
            float mark=std::max(43.f-a,b*.82f+a-49.f);
            light+=sat(.5f-mark)*8+bell(mark/1.1f)*(3-8*key);
        }
        auto surface=shade(base,level,light);
        float t=sat(inside+.5f);
        return SampleColor{seat.r+(surface.r-seat.r)*t,seat.g+(surface.g-seat.g)*t,seat.b+(surface.b-seat.b)*t,1};
    });
}
}
