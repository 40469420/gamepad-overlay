// Decode once and keep the transition independent of the media stream.
std::unique_ptr<Bitmap> decodeCover(const std::vector<unsigned char> &bytes){
    if(bytes.empty() || bytes.size()>4*1024*1024)return {};
    auto release=[](IStream *s){s->Release();};
    std::unique_ptr<IStream,decltype(release)> stream(SHCreateMemStream(bytes.data(),UINT(bytes.size())),release);
    if(!stream)return {};
    Image raw(stream.get());
    float w=float(raw.GetWidth()),h=float(raw.GetHeight()),d=std::min(w,h);
    if(raw.GetLastStatus()!=Ok || d<1 || w>4096 || h>4096)return {};
    auto art=std::make_unique<Bitmap>(256,256,PixelFormat32bppPARGB);
    Graphics g(art.get());g.Clear(Color(255,12,14,21));
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    if(g.DrawImage(&raw,RectF(0,0,256,256),(w-d)/2,(h-d)/2,d,d,UnitPixel)!=Ok)return {};
    return art;
}
std::array<Color,2> coverPalette(Bitmap &art){
    struct Bin { int r{},g{},b{},count{}; };
    Bin bins[64]{};
    for(int y=4;y<256;y+=8)for(int x=4;x<256;x+=8){
        Color c;art.GetPixel(x,y,&c);
        int r=c.GetR(),g=c.GetG(),b=c.GetB();
        auto &bin=bins[(r/64)*16+(g/64)*4+b/64];
        bin.r+=r;bin.g+=g;bin.b+=b;++bin.count;
    }
    std::array<Color,2> palette{};
    for(int side=0;side<2;++side){
        float best=-1;
        for(auto bin:bins)if(bin.count){
            int r=bin.r/bin.count,g=bin.g/bin.count,b=bin.b/bin.count;
            float peak=float(std::max({r,g,b}));
            float score=std::sqrt(float(bin.count))*(32+peak-std::min({r,g,b}));
            if(side)score*=std::abs(r-palette[0].GetR())+std::abs(g-palette[0].GetG())+std::abs(b-palette[0].GetB());
            if(score<=best)continue;
            best=score;
            float gain=230/std::max(peak,42.f);
            palette[side]=Color(255,BYTE(22+gain*r),BYTE(22+gain*g),BYTE(22+gain*b));
        }
    }
    return palette;
}
float artBlend(const Overlay &o){
    if(!o.previousCover || !o.settings.panel.artFade)return 1;
    float t=std::clamp(float(o.time-o.artworkAt)/o.settings.panel.artFade,0.f,1.f);
    return t*t*(3-2*t);
}
bool albumActive(const Overlay &o){return o.settings.panel.albumColors && o.cover;}
Color blendAlbum(Color a,Color b,float t){
    auto mix=[&](int l,int r){return BYTE(l+(r-l)*t+.5f);};
    return Color(255,mix(a.GetR(),b.GetR()),mix(a.GetG(),b.GetG()),mix(a.GetB(),b.GetB()));
}
Color albumColor(const Overlay &o,int side){return blendAlbum(o.previousTint[side],o.albumTint[side],artBlend(o));}
Color albumMix(const Overlay &o,float x){return blendAlbum(albumColor(o,0),albumColor(o,1),x);}
void paintCover(Graphics &g,const Overlay &o,RectF area){
    if(!o.cover)return;
    float scale=256.f/std::max(area.Width,area.Height),w=area.Width*scale,h=area.Height*scale;
    const float t=artBlend(o);
    if(t<1)g.DrawImage(o.previousCover.get(),area,(256-w)/2,(256-h)/2,w,h,UnitPixel);
    ColorMatrix m{};for(int j=0;j<5;++j)m.m[j][j]=j==3?t:1;
    ImageAttributes attr;if(t<1)attr.SetColorMatrix(&m);
    g.DrawImage(o.cover.get(),area,(256-w)/2,(256-h)/2,w,h,UnitPixel,t<1?&attr:nullptr);
}
void acceptSong(Overlay &o,Track next){
    if(next.cover!=o.track.cover){
        o.previousTint=o.albumTint;
        o.previousCover=std::move(o.cover);
        o.cover=decodeCover(next.cover);
        if(o.cover)o.albumTint=coverPalette(*o.cover);
        else o.previousCover.reset();
        o.artworkAt=o.time;
    }
    if(!o.previousCover && (next.title!=o.track.title || next.artist!=o.track.artist))beginTransition(o);
    o.progressBase=next.progress=std::clamp(next.progress,0.,1.);
    o.progressAt=o.time;
    o.track=std::move(next);
    o.screen_cache={};o.frame_dirty=true;
}
void advanceSong(Overlay &o,float dt){
    const double now=o.time+dt;
    if(o.previousCover){
        if(now-o.artworkAt>=o.settings.panel.artFade)o.previousCover.reset();
        o.frame_dirty=true;o.screen_cache={};
    }
    // A pause or seek replaces the anchor. Bound extrapolation if the media
    // session stops reporting positions between one-second polls.
    auto &song=o.track;
    if(!song.playing || song.duration<=0 || int(now*8)==int(o.time*8))return;
    double next=std::clamp(o.progressBase+std::min(1.5,now-o.progressAt)/song.duration,0.,1.);
    if(next!=song.progress){song.progress=next;if(o.sleep_mix<1)o.frame_dirty=true;}
}
