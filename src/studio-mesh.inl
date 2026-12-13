// The base mesh is calibrated to the front illustration. Derive the edge roll
// from a distance transform of the unmodified artwork, never a tinted skin.
struct StudioVertex {float x,y,z,u,v;};
struct StudioModel {
    bool ps;
    std::vector<BYTE> normals;
    std::vector<StudioVertex> triangles;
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
        z[i]=-15*roll*roll+11*swell-0.000047f*x*x-0.000075f*(y-245)*(y-245);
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
        map[4*i+2]=byte(255*mask);map[4*i+3]=255;
    }
    auto &verts=model->triangles;
    verts.reserve(56000);
    auto vertex=[](float x,float y,float depth,int part,float u,float v){
        return StudioVertex{x,y,depth+256.f*part,u/width,v/height};
    };
    auto quad=[&](StudioVertex a,StudioVertex b,StudioVertex c,StudioVertex d){
        verts.insert(verts.end(),{a,b,c,a,c,d});
    };
    // Trace the contour in small cells, including the concave inner grips.
    for(int y=0;y<height;y+=3)for(int x=0;x<width;x+=3){
        Point edge[4]{};
        int hits=0;
        auto test=[&](int ax,int ay,int bx,int by){
            int lo=rgba[id(ax,ay)*4+3],hi=rgba[id(bx,by)*4+3];
            if((lo>128)==(hi>128))return;
            // Subpixel alpha crossing keeps the sidewall tangent to the rim.
            int sx=(bx-ax)/3,sy=(by-ay)/3;
            for(int j=1;j<=3;++j){
                int value=rgba[id(ax+j*sx,ay+j*sy)*4+3];
                if((value>128)!=(lo>128)){
                    float t=j-1+(128.5f-lo)/(value-lo);
                    edge[hits++]={ax+sx*t+.5f,ay+sy*t+.5f};
                    return;
                }
                lo=value;
            }
        };
        test(x,y,x+3,y);test(x+3,y,x+3,y+3);test(x+3,y+3,x,y+3);test(x,y+3,x,y);
        if(hits!=2)continue;
        auto wall=[&](Point p,float drop,float inset){
            int a=int(p.x),b=int(p.y);
            float dx=dist[id(a+6,b)]-dist[id(a-6,b)],dy=dist[id(a,b+6)]-dist[id(a,b-6)];
            float len=std::max(.1f,std::hypot(dx,dy));dx/=len;dy/=len;
            return vertex(p.x+dx*inset,p.y+dy*inset,z[id(a,b)]-drop,1,p.x+dx*6,p.y+dy*6);
        };
        auto a=edge[0],b=edge[1];
        quad(wall(a,0,1),wall(b,0,1),wall(b,26,.25f),wall(a,26,.25f));
        quad(wall(a,26,.25f),wall(b,26,.25f),wall(b,46,4),wall(a,46,4));
    }
    for(int y=0;y<height;y+=8)for(int x=0;x<width;x+=8){
        int part=y<80 && x>80 && x<720?(x<400?6:7):0;
        auto face=[&](int a,int b){return vertex(float(a),float(b),z[id(a,b)],part,float(a),float(b));};
        quad(face(x,y),face(x+8,y),face(x+8,y+8),face(x,y+8));
    }
    const Point xbox[]={{599,209},{651,157},{547,157},{598,105}};
    const Point sony[]={{635,210},{693,154},{579,154},{635,97}};
    for(int i=0;i<4;i++){
        Point p=ps?sony[i]:xbox[i];
        float cx=20+p.x*.95f,cy=53+p.y*467/512;
        float base=z[id(int(cx),int(cy))],radius=ps?26.f:24.2f;
        auto ring=[&](int j,float r,float h){
            float angle=j*.09817477f;
            float x=cx+std::cos(angle)*r,y=cy+std::sin(angle)*r*.97f;
            return vertex(x,y,base+h,i+2,x,y);
        };
        for(int j=0;j<64;j++){
            quad(ring(j,radius,0),ring(j+1,radius,0),ring(j+1,radius,8),ring(j,radius,8));
            quad(ring(j,radius,8),ring(j+1,radius,8),ring(j+1,radius-2,10),ring(j,radius-2,10));
            verts.insert(verts.end(),{ring(j,radius-2,10),ring(j+1,radius-2,10),ring(0,0,11)});
        }
    }
    return model;
}
