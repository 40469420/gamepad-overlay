static const std::array<Point, 16> sonyPadContours[] = {
    {{{191, 115},
      {190, 125},
      {185, 133},
      {177, 140},
      {167, 148},
      {157, 140},
      {149, 133},
      {144, 125},
      {143, 115},
      {143, 105},
      {148, 96},
      {157, 90},
      {167, 90},
      {177, 90},
      {186, 96},
      {191, 105}}},
    {{{190, 198},
      {190, 208},
      {186, 217},
      {177, 223},
      {167, 224},
      {157, 223},
      {148, 217},
      {142, 208},
      {143, 198},
      {144, 188},
      {149, 180},
      {157, 173},
      {167, 165},
      {177, 173},
      {185, 180},
      {189, 189}}},
    {{{158, 156},
      {148, 166},
      {142, 175},
      {133, 179},
      {123, 179},
      {113, 180},
      {104, 175},
      {99, 166},
      {99, 156},
      {99, 146},
      {104, 137},
      {113, 132},
      {123, 133},
      {132, 134},
      {142, 137},
      {148, 146}}},
    {{{234, 156},
      {233, 166},
      {229, 175},
      {220, 179},
      {210, 179},
      {201, 178},
      {191, 175},
      {185, 166},
      {176, 156},
      {185, 146},
      {192, 138},
      {201, 134},
      {210, 133},
      {220, 132},
      {229, 137},
      {233, 146}}},
};
// The base mesh is calibrated to the front illustration. Derive the edge roll
// from a distance transform of the unmodified artwork, never a tinted skin.
struct StudioVertex {
    float x,y,z,u,v;
    bool operator==(const StudioVertex &b)const{
        return x==b.x && y==b.y && z==b.z && u==b.u && v==b.v;
    }
};
struct StudioVertexHash {
    size_t operator()(const StudioVertex &v)const{
        size_t h=0;
        for(float f:{v.x,v.y,v.z,v.u,v.v})h=h*16777619u^std::hash<float>{}(f);
        return h;
    }
};
struct StudioModel {
    bool ps;
    Point caps[4];
    std::vector<BYTE> normals;
    std::vector<StudioVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Point> outline;
};

std::shared_ptr<StudioModel> buildStudioModel(Image &source,bool ps){
    auto model=std::make_shared<StudioModel>();
    model->ps=ps;
    constexpr int count=width*height;
    std::vector<BYTE> rgba(count*4);
    {
        Bitmap b(width,height,width*4,PixelFormat32bppARGB,rgba.data());
        Graphics draw(&b);
        if(draw.DrawImage(&source,Rect(20,53,760,467),0,0,800,512,UnitPixel)!=Ok)return {};
    }
    auto &map=model->normals;
    map.resize(count*4);
    std::vector<float> dist(count),z(count);
    for(int i=0;i<count;i++)dist[i]=rgba[4*i+3]>128?100.f:0.f;
    for(int step:{1,-1}){
        for(int j=width+1;j<count-1;j++){
            int i=step>0?j:count-1-j;
            if(!dist[i])continue;
            int k=i-step*width;
            dist[i]=std::min({dist[i],1+dist[i-step],1+dist[k],1.4142f+dist[k-step],1.4142f+dist[k+step]});
        }
    }
    auto id=[](int x,int y){return std::clamp(y,0,height-1)*width+std::clamp(x,0,width-1);};
    for(int i=0;i<count;++i){
        float x=std::abs(float(i%width)-400),y=float(i/width);
        float roll=std::max(0.f,1-dist[i]/53.f);
        float handle=(x-266)*.0095f;
        float swell=std::clamp((y-145)*.005f,0.f,1.f)*std::exp(-handle*handle);
        // Taper through the palm and keep the bridge flatter than the grips.
        float palm=(x-(ps?248.f:239.f)-.19f*(y-255))*.0108f;
        float grip=std::exp(-palm*palm-.000048f*(y-345)*(y-345));
        float arch=std::exp(-.000042f*x*x-.000082f*(y-158)*(y-158));
        z[i]=-16*roll*roll+7*swell+10*grip+2.4f*arch-.000042f*x*x-.000068f*(y-245)*(y-245);
    }
    for(int i=0;i<count;++i){
        int x=i%width,y=i/width;
        float nx=0,ny=0;
        for(int j=-6;j<=6;j+=3){
            nx+=z[id(x-7,y+j)]-z[id(x+7,y+j)];
            ny+=z[id(x+j,y-7)]-z[id(x+j,y+7)];
        }
        nx=nx/70+(x-400)*.00042f;
        ny=ny/70+(y-214)*.00086f;
        auto byte=[](float v){return BYTE(std::clamp(v,0.f,255.f)+.5f);};
        map[4*i]=byte(127.5f*(1+nx));map[4*i+1]=byte(127.5f*(1+ny));
        float mask=0;
        if(dist[i]>0){
            int u=int((x-20)/.95f),v=int((y-53)*512.f/467.f);
            mask=shell_coverage(ps,u,v,-1.f)*std::min(1.f,dist[i]/3);
        }
        // Store the first 16 pixels of shell distance for the shoulder
        // indicator. A zero still means outside the static silhouette.
        map[4*i+2]=byte(255*mask);map[4*i+3]=byte(dist[i]*16);
    }
    // Two points per column bound the silhouette for camera fitting.
    for(int x=0;x<width;x+=6){
        int top=0,bottom=height-1;
        while(top<height && !dist[id(x,top)])++top;
        if(top==height)continue;
        while(bottom>top && !dist[id(x,bottom)])--bottom;
        model->outline.push_back({float(x-400),float(top-260)});
        model->outline.push_back({float(x-400),float(bottom-260)});
    }
    std::vector<StudioVertex> verts;
    verts.reserve(210000);
    auto vertex=[](float x,float y,float depth,int part,float u,float v){
        return StudioVertex{x,y,depth+256.f*part,u/width,v/height};
    };
    auto quad=[&](StudioVertex a,StudioVertex b,StudioVertex c,StudioVertex d){
        verts.insert(verts.end(),{a,b,c,a,c,d});
    };
    // Clip each rear tile to the alpha contour. The same intersections form
    // the rounded shoulder, parting seam, grip roll and rear closure.
    constexpr int cell=5;
    std::vector<StudioVertex> walls;
    walls.reserve(20000);
    auto section=[&](Point p,int ring){
        int a=int(p.x),b=int(p.y);
        float dx=dist[id(a+8,b)]-dist[id(a-8,b)],dy=dist[id(a,b+8)]-dist[id(a,b-8)];
        float len=std::max(.1f,std::hypot(dx,dy));dx/=len;dy/=len;
        const float t=std::clamp((p.y-178.f)/210.f,0.f,1.f);
        const float handle=t*t*(3.f-2.f*t);
        const float z0=z[id(a,b)];
        // Round the back into the palm instead of ending in a flat plateau.
        const float depth=std::clamp(dist[id(a,b)]/54.f,0.f,1.f);
        const float rear=-53.f-(ps?28.f:32.f)*handle-(12.f+5.f*handle)*depth*(2.f-depth);
        constexpr float offsets[]={.1f,-1.2f,-1.f,.8f,3.f,7.f,13.f};
        constexpr float fraction[]={0,.18f,.37f,.45f,.70f,.89f,1};
        float d=offsets[ring];
        if(ring==6)d*=std::max(0.f,1-dist[id(a,b)]/28.f);
        return vertex(p.x+dx*d,p.y+dy*d,z0+(rear-z0)*fraction[ring],ring==6?12:1,
                      p.x+dx*8,p.y+dy*8);
    };
    for(int y=0;y<height;y+=cell)for(int x=0;x<width;x+=cell){
        Point edge[4]{},poly[8]{};
        int hits=0,n=0;
        auto segment=[&](int ax,int ay,int bx,int by){
            int lo=rgba[id(ax,ay)*4+3],hi=rgba[id(bx,by)*4+3];
            if(lo>128)poly[n++]={ax+.5f,ay+.5f};
            if((lo>128)==(hi>128))return;
            int sx=(bx-ax)/cell,sy=(by-ay)/cell;
            for(int j=1;j<=cell;++j){
                int value=rgba[id(ax+j*sx,ay+j*sy)*4+3];
                if((value>128)!=(lo>128)){
                    float t=j-1+(128.5f-lo)/(value-lo);
                    poly[n++]=edge[hits++]={ax+sx*t+.5f,ay+sy*t+.5f};
                    return;
                }
                lo=value;
            }
        };
        segment(x,y,x+cell,y);segment(x+cell,y,x+cell,y+cell);
        segment(x+cell,y+cell,x,y+cell);segment(x,y+cell,x,y);
        if(n<3)continue;
        auto a=section(poly[0],6),b=section(poly[1],6);
        for(int j=2;j<n;j++){
            auto c=section(poly[j],6);verts.insert(verts.end(),{a,c,b});b=c;
        }
        for(int j=0;j+1<hits;j+=2){
            auto wall=[&](int k,int ring){
                auto v=section(edge[k],ring);
                // Use wall material at the shared back edge (part 12 -> 1).
                if(ring==6)v.z-=11.f*256;
                return v;
            };
            auto p=wall(j,0),q=wall(j+1,0);
            for(int ring=1;ring<=6;ring++){
                auto r=wall(j+1,ring),s=wall(j,ring);
                walls.insert(walls.end(),{p,q,r,p,r,s});p=s;q=r;
            }
        }
    }
    verts.insert(verts.end(),walls.begin(),walls.end());
    for(int y=0;y<height;y+=cell)for(int x=0;x<width;x+=cell){
        // The front includes dynamic trigger and well pixels beyond the static silhouette.
        auto face=[&](int a,int b){return vertex(float(a),float(b),z[id(a,b)],0,float(a),float(b));};
        quad(face(x,y),face(x+cell,y),face(x+cell,y+cell),face(x,y+cell));
    }
    // Midpoints of the 16-point face outlines in the unscaled sprites.
    const Point xbox[]={{598.5f,208},{650,157.5f},{545.5f,156},{597,104.5f}};
    const Point sony[]={{635,209.5f},{693,153.5f},{577.5f,153.5f},{634.5f,97}};
    for(int i=0;i<4;i++){
        Point p=ps?sony[i]:xbox[i];
        float cx=20+p.x*.95f,cy=53+p.y*467/512;
        model->caps[i]={cx,cy};
        float base=z[id(int(cx),int(cy))],radius=ps?27.5f:26.5f;
        auto ring=[&](int j,float r,float h,bool wall=false){
            float angle=j*.09817477f;
            float x=cx+std::cos(angle)*r,y=cy+std::sin(angle)*r*.97f;
            return vertex(x,y,base+h,i+(wall?8:2),x,y);
        };
        // The sleeve extends into the shell, even on a curved shoulder.
        for(int j=0;j<64;j++)
            quad(ring(j,radius,-5,true),ring(j+1,radius,-5,true),ring(j+1,radius,8,true),ring(j,radius,8,true));
        for(int j=0;j<64;j++)
            quad(ring(j,radius,8),ring(j+1,radius,8),ring(j+1,radius-2,10),ring(j,radius-2,10));
        for(int j=0;j<64;j++)
            verts.insert(verts.end(),{ring(j,radius-2,10),ring(j+1,radius-2,10),ring(0,0,11)});
    }
    // The stock pad has a pivoted dish on Xbox and four separate keys on PS.
    // Match socket, wall, bevel and face to the CPU highlight outlines.
    for(int i=0;i<(ps?4:1);++i){
        const int count=ps?64:72,part=ps?13+i:17;
        Point contour[72]{},center{};
        for(int j=0;j<count;j++){
            float a=j*6.2831853f/count;
            Point p{299.f+64.7f*std::cos(a),280.f+64.7f*std::sin(a)};
            if(ps){
                // Round the traced corners without overshooting into the next key.
                auto &outline=sonyPadContours[i];
                int k=j/4;
                auto prev=outline[(k+15)%16],cur=outline[k],next=outline[(k+1)%16];
                float t=(j%4)*.25f,l=.5f*(1-t)*(1-t),r=.5f*t*t;
                p={l*prev.x+(1-l-r)*cur.x+r*next.x,l*prev.y+(1-l-r)*cur.y+r*next.y};
            }
            contour[j]={20.f+p.x*.95f,53.f+p.y*(467.f/512.f)};
            center.x+=contour[j].x/count;center.y+=contour[j].y/count;
        }
        float base=z[id(int(center.x),int(center.y))];
        auto edge=[&](int j,float size,float h,int layer){
            auto q=contour[j%count];
            float x=center.x+size*(q.x-center.x),y=center.y+size*(q.y-center.y);
            return vertex(x,y,base+h,part+layer,x,y);
        };
        for(int j=0;j<count;j++){
            const float seat=ps?1.025f:1.015f;
            verts.insert(verts.end(),{edge(j,seat,0,10),edge(j+1,seat,0,10),edge(j,0,0,10)});
        }
        for(int j=0;j<count;j++)
            quad(edge(j,1,-3,5),edge(j+1,1,-3,5),edge(j+1,1,ps?4.f:6.f,5),edge(j,1,ps?4.f:6.f,5));
        for(int j=0;j<count;j++){
            const float rim=ps?.92f:.966f;
            const float top=ps?6.f:8.f;
            quad(edge(j,1,top-2,0),edge(j+1,1,top-2,0),edge(j+1,rim,top,0),edge(j,rim,top,0));
            verts.insert(verts.end(),{edge(j,rim,top,0),edge(j+1,rim,top,0),edge(j,0,ps?6.5f:6.f,0)});
        }
    }
    // Triggers sit behind the bumper. Each section follows the top edge of
    // the artwork. Keep the printed highlights registered as the hinge moves.
    for(int side=0;side<2;++side){
        const int cx=ps?(side?614:186):(side?573:223);
        const int half=ps?46:55;
        // The crown is only a few pixels high when pulled. An integer
        // silhouette leaves single bright teeth above the bumper. Locate
        // the half-alpha edge at subpixel precision and smooth along it.
        auto edgeY=[&](int x){
            int y=53;
            while(y<105 && !dist[id(x,y)])++y;
            float a=rgba[4*id(x,y-1)+3],b=rgba[4*id(x,y)+3];
            return y-.5f+std::clamp((128.5f-a)/std::max(1.f,b-a),0.f,1.f);
        };
        // Share the same filtered curve with the pressure strip. Whole-pixel
        // distance steps are visible as staircases on its long, shallow arc.
        std::array<float,width> top{};
        for(int x=cx-half-1;x<=cx+half+1;++x){
            float &edge=top[x];
            for(int d=-4;d<=4;++d)edge+=edgeY(x+d)*(5-std::abs(d))/25.f;
            for(int y=int(edge);y<edge+16;++y){
                int i=id(x,y);
                if(!dist[i])continue;
                float weight=std::clamp((16-dist[i])/6.f,0.f,1.f)*
                    std::clamp((half-std::abs(x-cx))/5.f,0.f,1.f);
                float offset=std::max(.5f,y+1.f-edge);
                float smooth=dist[i]+weight*(offset-dist[i]);
                map[4*i+3]=BYTE(std::min(255.f,16*smooth+.5f));
            }
        }
        std::array<float,41> crown{};
        for(int j=0;j<=40;++j){
            float x=cx+half*(j-20)*.05f-.5f;
            int ix=int(x);
            const float a=top[ix],b=top[ix+1];
            crown[j]=a+(b-a)*(x-ix);
        }
        auto trigger=[&](int j,int k){
            const float t=(j-20)*.05f;
            const float x=cx+half*t;
            const float y=crown[j];
            const float taper=std::sqrt(std::max(0.f,1.f-t*t));
            constexpr float dy[]={5,-4,-8,-10,-9,-4,7,18,5};
            constexpr float depth[]={-18,-21,-27,-46,-62,-71,-74,-40,-18};
            const float h=y+dy[k]*taper;
            return vertex(x,h,-32+(depth[k]+32)*taper,28+side,x,y-2.f);
        };
        for(int j=0;j<40;++j)for(int k=0;k<8;++k)
            quad(trigger(j,k),trigger(j+1,k),trigger(j+1,k+1),trigger(j,k+1));
    }
    // Weld only identical attributes. UV seams and independently animated
    // parts must stay split. This runs once per layout, outside the draw loop.
    std::unordered_map<StudioVertex,uint32_t,StudioVertexHash> lookup;
    lookup.reserve(verts.size()/5);
    model->vertices.reserve(verts.size()/5);
    model->indices.reserve(verts.size());
    for(const auto &v:verts){
        auto [it,added]=lookup.emplace(v,uint32_t(model->vertices.size()));
        if(added)model->vertices.push_back(v);
        model->indices.push_back(it->second);
    }
    return model;
}

// Immutable geometry depends only on the bundled illustration. A second
// source or a renderer switch must not rebuild the same distance field.
std::shared_ptr<StudioModel> stockModel(bool ps,Image *original=nullptr){
    static std::mutex gate;
    static std::shared_ptr<StudioModel> models[2];
    std::lock_guard lock(gate);
    auto &model=models[ps?1:0];
    if(model)return model;
    if(original)return model=buildStudioModel(*original,ps);
    char *file=obs_module_file(ps?"dualshock4.png":"xbox.png");
    if(!file)return {};
    int size=MultiByteToWideChar(CP_UTF8,0,file,-1,nullptr,0);
    std::wstring path(size,L'\0');
    if(size)MultiByteToWideChar(CP_UTF8,0,file,-1,path.data(),size);
    bfree(file);
    if(!size)return {};
    Image image(path.c_str());
    if(image.GetLastStatus()==Ok)model=buildStudioModel(image,ps);
    return model;
}
