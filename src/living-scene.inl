// Coordinates are in the overlay's 800 x 520 canvas. Simulation belongs to
// the source worker. No device access or additional graphics context.
Point shellControl(bool ps,int key){
    static constexpr Point xbox[]={{299,240},{299,320},{259,280},{339,280},{352,181},{448,181},
        {202,158},{504,276},{205,42},{595,42},{},{},{599,209},{651,157},{547,157},{598,105},{164,60},{636,60}};
    static constexpr Point sony[]={{167,115},{167,198},{123,156},{210,156},{248,78},{552,78},
        {273,269},{526,269},{192,44},{608,44},{},{},{635,210},{693,154},{579,154},{635,97},{144,67},{656,67}};
    const auto p=ps?sony[key]:xbox[key];
    return {20+.95f*p.x,53+467.f/512*p.y};
}

// The swimming lanes run from each grip toward its shoulder. Soft restoring
// forces keep fish in the glass while both sticks and nearby taps repel them.
void swimShell(Overlay &o,float dt){
    auto &s=o.living;
    for(int i=0;i<6;++i){
        auto &f=s.fish[i];
        const int side=i/3,j=i%3;
        const float t=float(std::fmod(o.time,4096.))*(.64f+.07f*j)+i*2.16f;
        const float lane=j==0?100.f:j==1?118.f:229.f;
        const float base=j==0?367.f:j==1?296.f:135.f;
        const float x=lane+(j==2?59.f:31.f)*std::sin(t);
        const Point goal{side?800-x:x,base+(j==2?26.f:j==1?42.f:61.f)*std::cos(t)};
        if(!s.stocked){f.pos=goal;f.phase=t;f.heading=side?180.f:0.f;}
        Point force{(goal.x-f.pos.x)*5,(goal.y-f.pos.y)*5};
        auto dodge=[&](Point p,float reach,float strength){
            float dx=f.pos.x-p.x,dy=f.pos.y-p.y;
            const float d=std::max(.5f,std::hypot(dx,dy));
            const float k=strength*std::max(0.f,1-d/reach)/d;
            force.x+=dx*k;force.y+=dy*k;
        };
        const auto &well=o.scenes[side];
        Point cursor=shellControl(o.settings.playstation,6+side);
        cursor.x+=well.last.x*100;cursor.y+=well.last.y*100;
        dodge(cursor,190,680*well.energy+230*std::hypot(well.last.x,well.last.y));
        if(s.lastKey>=0 && o.time-s.lastPress<.52)
            dodge(shellControl(o.settings.playstation,s.lastKey),196,710*(1-float(o.time-s.lastPress)/.52f));
        if(s.stocked)for(int k=3*side;k<3*side+3;++k)if(k!=i)dodge(s.fish[k].pos,83,225);
        const float damp=std::exp(-2.9f*dt);
        f.vel.x=(f.vel.x+force.x*dt)*damp;f.vel.y=(f.vel.y+force.y*dt)*damp;
        f.pos.x+=f.vel.x*dt;f.pos.y+=f.vel.y*dt;
        float edge=std::clamp(70.f-(f.pos.y-130)*.095f,48.f,80.f);
        f.pos.x=std::clamp(f.pos.x,edge,800-edge);
        f.pos.y=std::clamp(f.pos.y,94.f,445.f);
        float speed=std::hypot(f.vel.x,f.vel.y);
        if(speed>3){
            float turn=std::atan2(f.vel.y,f.vel.x)*57.29578f-f.heading;
            f.heading+=std::remainder(turn,360.f)*(1-std::exp(-6*dt));
        }
        f.phase+=dt*(2.9f+.043f*speed);
    }
    s.stocked=true;
}

namespace habitat {float noise(unsigned seed);}
void advanceDeposits(Overlay &o,float dt,unsigned edges){
    auto &s=o.living;
    const auto &cfg=o.settings.living;
    const bool snow=cfg.weather==2,ps=o.settings.playstation;
    const int count=cfg.accumulation*int(s.deposits.size())/100;
    const auto &mask=o.fx.environment;
    if(mask.empty())return;
    for(int i=0;i<count;i++){
        auto &p=s.deposits[i];
        p.age+=dt;
        if(!p.radius){
            // Stagger deposition and sample only the already baked shell mask.
            if(p.age<(snow?5.f:2.f)*habitat::noise(i+993))continue;
            unsigned n=++s.generation;
            auto sample=mask[size_t(habitat::noise(n)*mask.size())%mask.size()].offset/4;
            float x=float(sample%width),y=float(sample/width);
            if(snow && i%3){
                const int keys[]={0,1,2,3,6,7,8,9,12,13,14,15};
                auto c=shellControl(ps,keys[(n+int(i))%12]);
                float r=std::abs(c.y-300)<9?61.f:32.f;
                float a=(habitat::noise(n+783)-.5f)*2.65f;
                x=c.x+std::sin(a)*r;y=c.y-std::cos(a)*r;
            }
            p={x,y,0,1.7f+habitat::noise(n+369)*(snow?5.f:3.f)};
        }
        if(!p.loose && edges)for(int k=0;k<18;k++)if(edges&(1u<<k)){
            auto c=shellControl(ps,k);
            if(std::hypot(p.x-c.x,p.y-c.y)<86){
                p.loose=true;p.age=0;p.vx=(p.x-c.x)*2;p.vy=-75-12*p.radius;
                s.dirty=true;break;
            }
        }
        if(p.loose){
            p.vy+=640*dt;p.x+=dt*p.vx;p.y+=dt*p.vy;
            if(p.age>.63f)p={};
        }else if(!snow && p.age>1.35f){
            p.vy=std::min(100.f,p.vy+dt*p.radius*5);
            p.y+=p.vy*dt;p.x+=dt*o.tilt.x*p.vy*.32f;
            if(p.y>height || p.age>6)p={};
        }
    }
}

void advanceLiving(Overlay &o,const XINPUT_GAMEPAD &previous,float seconds){
    auto &s=o.living;const auto &cfg=o.settings.living;
    const bool ps=o.settings.playstation;
    auto bits=[](const XINPUT_GAMEPAD &v){
        return unsigned(v.wButtons)|(unsigned(v.bLeftTrigger>30)<<16)|(unsigned(v.bRightTrigger>30)<<17);
    };
    const unsigned edges=bits(o.pad)&~bits(previous);
    for(int key=0;key<18;key++){
        if(!(edges&(1u<<key)) || key==10 || key==11)continue;
        const auto to=shellControl(ps,key);
        if(cfg.links){
            // The first tap starts at the corresponding shoulder. Subsequent
            // taps join the actual controls, including chords in bit order.
            int from=s.lastKey;
            if(from<0 || from==key || o.time-s.lastPress>2)
                from=key==8?0:key==9?15:to.x<400?8:9;
            s.pulses[s.next]={shellControl(ps,from),to,o.time};
            s.next=(s.next+1)%int(s.pulses.size());
            s.dirty=s.playing=true;
        }
        s.lastKey=key;s.lastPress=o.time;
        if(cfg.water==2)s.velocity[std::clamp(int(to.x/20),1,39)]-=330;
    }
    const float dt=std::clamp(seconds,0.f,.1f);
    if(cfg.weather && cfg.accumulation)advanceDeposits(o,dt,edges);
    if(cfg.water==1)swimShell(o,dt);
    if(cfg.water==2){
        const Point a=position(o.pad,0),b=position(o.pad,1);
        const Point input{.62f*a.x+.38f*b.x,.62f*a.y+.38f*b.y};
        const float dx=input.x-s.input.x,dy=input.y-s.input.y;
        s.speed+=dx*144;
        for(int j:{7,32})s.velocity[j]+=dy*370;
        s.input=input;
        // Damped wave equation with reflecting ends. Cap substeps after a stall.
        const int n=std::max(1,int(std::ceil(dt*120)));
        const float h=dt/n;
        for(int step=0;step<n;++step){
            s.speed+=h*(44*(input.x*52-s.slope)-6*s.speed);
            s.slope+=s.speed*h;
            for(int j=0;j<=40;++j){
                float laplace=s.surface[std::max(0,j-1)]+s.surface[std::min(40,j+1)]-2*s.surface[j];
                s.velocity[j]=std::clamp(s.velocity[j]+h*(1050*laplace-19*s.surface[j]-3.4f*s.velocity[j]),-460.f,460.f);
            }
            for(int j=0;j<=40;++j)s.surface[j]+=s.velocity[j]*h;
        }
    }
    if(s.playing && o.time-s.lastPress>.72){s.playing=false;s.dirty=true;}
    const bool animate=cfg.water || cfg.weather || s.playing ||
        (cfg.bounce && (o.settings.well_style[0] || o.settings.well_style[1]));
    const int hz=o.effectBudget.rate(o.useStudio && o.settings.studio.profile==0?15:30);
    if(animate && std::floor(o.time*hz)!=s.rendered)s.dirty=true;
    if(s.dirty)o.frame_dirty=true;
}

namespace habitat {
float noise(unsigned seed){
    seed=(seed^0xb49a52c1u)*0x7feb352du;
    seed=(seed^(seed>>16))*0x846ca68bu;
    return float(seed>>8)/16777216.f;
}
Color alpha(Color c,int a){return Color(BYTE(std::clamp(a,0,255)),c.GetR(),c.GetG(),c.GetB());}
void underwater(Graphics &g,Overlay &o,float t){
    const auto &s=o.living;const auto &cfg=o.settings.living;
    const bool tank=cfg.water==1;
    Color bright=blendAlbum(cfg.tint,Color(255,190,255,250),.47f);
    Color mid=blendAlbum(cfg.tint,Color(255,0,24,61),tank?.52f:.15f);
    Color deep=blendAlbum(cfg.tint,Color(255,2,9,38),tank?.94f:.85f);
    const float base=tank?0.f:501.f-4.47f*cfg.level;
    PointF front[81],rear[81];
    for(int i=0;i<=80;++i){
        float x=i*10.f;
        float h=.5f*(s.surface[i/2]+s.surface[(i+1)/2]);
        float y=base+s.slope*(x/400-1)+h+4*std::sin(x*.022f+t*2.5f)+2*std::sin(x*.046f-t*3);
        front[i]=PointF(x,tank?0:y);rear[i]=PointF(x,tank?0:y-8+6*std::sin(x*.029f-t*2.1f));
    }
    auto fill=[&](PointF *edge,Brush &brush){
        GraphicsPath path;
        path.AddCurve(edge,81);
        path.AddLine(800.f,530.f,0.f,530.f);path.CloseFigure();
        g.FillPath(&brush,&path);
    };
    if(!tank){
        SolidBrush farSide(alpha(mid,145));fill(rear,farSide);
        Pen back(alpha(bright,200),2.f);g.DrawCurve(&back,rear,81);
    }
    if(!tank || s.reef.empty()){
        float top=std::max(0.f,base-90);
        LinearGradientBrush water(PointF(0,top),PointF(0,525),mid,deep);
        Color stops[]={bright,mid,blendAlbum(mid,deep,.54f),deep};
        REAL locations[]={0,.24f,.68f,1};
        water.SetInterpolationColors(stops,locations,4);
        if(tank)g.FillRectangle(&water,0,0,width,height);
        else fill(front,water);
        if(tank){
            // Cache the tinted glass, shafts of light and foreground plants.
            for(int j=0;j<17;j++){
                float x=60*j+15*std::sin(t*.56f+j),w=4+noise(j)*36;
                PointF beam[]={{x,48},{x+w,48},{x+w-75,502},{x-151,502}};
                LinearGradientBrush ray(PointF(0,42),PointF(0,504),alpha(bright,59),alpha(bright,0));
                g.FillPolygon(&ray,beam,4);
            }
            for(int i=0;i<48;++i){
                float x=37+noise(i)*156;if(i&1)x=800-x;
                float h=42+noise(i+63)*135,w=2+noise(i+82)*9;
                float bend=15*std::sin(t*.93f+i)+22*std::cos(i*1.7f);
                float y=512-std::abs(std::min(x,800-x)-100)*.55f;
                PointF blade[]={{x-w,y},{x+bend*.33f-w,y-h*.5f},{x+bend,y-h},
                                 {x+bend*.33f+w,y-h*.42f},{x+w,y}};
                SolidBrush leaf(alpha(blendAlbum(mid,Color(255,72,234,169),noise(i+17)),84+(i%3)*39));
                g.FillClosedCurve(&leaf,blade,5,FillModeAlternate,.28f);
            }
            g.Flush(FlushIntentionSync);
            o.living.reef=s.pixels;
        }
    }
    if(tank){
        for(int j=0;j<5;++j){
            PointF path[28];
            for(int k=0;k<28;++k){
                float x=k*30.f;
                path[k]=PointF(x,115+j*68.f+14*wave7(.03f*x+t+j*4)+7*wave7(.071f*x-1.6f*t+j));
            }
            Pen stripe(alpha(bright,37-j*4),2.f+j*.35f);g.DrawLines(&stripe,path,28);
        }
        for(int i=0;i<6;++i){
            auto &f=s.fish[i];
            koi(g,f.pos.x,f.pos.y,f.heading,i%3==0?96.f:i%3==1?72.f:61.f,f.phase,i%3);
        }
    }else{
        Pen aura(alpha(bright,85),13.f),lip(alpha(bright,226),5.f),glint(Color(240,245,255,255),1.7f);
        for(auto p:{&aura,&lip,&glint})g.DrawCurve(p,front,81);
    }
    for(int i=0;i<(tank?34:30);++i){
        float seed=noise(i+42),x=29+seed*740+9*std::sin(t+i);
        float y=515-std::fmod(noise(i+10)*455+t*(18+32*noise(i+74)),470.f);
        float r=1.2f+noise(i+122)*4.3f;
        if(y<front[int(x/10)].Y+r+4)continue;
        Pen rim(alpha(bright,116),1.25f);
        g.DrawEllipse(&rim,x-r,y-r,2*r,2*r);
        SolidBrush spark(Color(203,226,255,250));g.FillEllipse(&spark,x-r*.62f,y-r*.78f,r*.73f,r*.62f);
    }
}
void weather(Graphics &g,const Overlay &o,float t){
    auto &cfg=o.settings.living;
    const bool snow=cfg.weather==2;
    if(cfg.accumulation){
        SolidBrush base(snow?Color(224,226,242,255):Color(125,44,107,145));
        SolidBrush shine(Color(230,255,255,255));
        Pen rim(Color(174,180,225,255),1.f);
        for(auto &p:o.living.deposits){
            float r=p.radius*(p.loose?std::max(0.f,1-p.age/.63f):std::min(1.f,p.age*2));
            if(r<.25f)continue;
            g.FillEllipse(&base,p.x-r,p.y-r*.84f,2*r,1.84f*r);
            if(!snow)g.DrawArc(&rim,p.x-r,p.y-r,2*r,2*r,23.f,129.f);
            g.FillEllipse(&shine,p.x-.56f*r,p.y-.65f*r,r*.75f,r*.51f);
        }
    }
    const float wind=o.tilt.x*46+9*std::sin(t*.7f);
    const int count=18+cfg.density*2;
    for(int i=0;i<count;++i){
        float depth=noise(819+i);
        float cycle=noise(75+i)+t*(snow?.07f+.14f*depth:.67f+.68f*depth);
        float y=520*std::fmod(cycle,1.f);
        float x=std::fmod(900+noise(223+i)*800+wind*(y-250)*.006f,800.f);
        if(snow){
            x+=14*std::sin(t*(.83f+depth)+i);
            float r=1.25f+depth*2.7f;
            SolidBrush flake(Color(BYTE(135+depth*120),245,251,255));
            if(i%5==0){
                Pen star(Color(224,208,248,255),1.5f);
                for(int j=0;j<3;j++){
                    float a=j*1.0472f+t*.42f+i,dx=2*r*std::cos(a),dy=2*r*std::sin(a);
                    g.DrawLine(&star,x-dx,y-dy,x+dx,y+dy);
                }
            }
            g.FillEllipse(&flake,x-r,y-r,2*r,2*r);
        }else{
            const float tail=10+depth*26;
            Pen drop(Color(BYTE(80+depth*128),159,218,255),1.f+1.24f*depth);
            g.DrawLine(&drop,x,y,x+tail*(.27f-wind*.01f),y-tail);
            SolidBrush tip(Color(224,226,251,255));g.FillEllipse(&tip,x-1.3f,y-1.f,2.7f,3.6f);
            if(i%4==0){
                float age=std::fmod(t*1.37f+noise(i+747),1.f),r=1+13*age;
                float u=54+690*noise(427+i),v=90+374*noise(157+i);
                Pen splash(Color(BYTE(185*(1-age)),160,226,255),1.6f);
                g.DrawEllipse(&splash,u-r,v-r*.4f,2*r,r*.8f);
            }
        }
    }
}
void signals(Graphics &g,const Overlay &o){
    for(auto &pulse:o.living.pulses){
        float t=float(o.time-pulse.start)/.72f;
        if(t<0 || t>=1)continue;
        const Point a=pulse.from,b=pulse.to;
        const float dx=b.x-a.x,dy=b.y-a.y;
        const float d=std::max(1.f,std::hypot(dx,dy));
        const bool across=std::abs(dx)>220;
        auto path=[&](float p){
            const float arc=4*p*(1-p);
            return PointF(a.x+p*dx-(across?0.f:dy/d*54*arc),
                          a.y+p*dy+(across?(315-(a.y+b.y)*.5f):dx/d*54)*arc);
        };
        const float head=std::min(1.f,t*1.42f),tail=std::max(0.f,t*1.42f-.54f);
        PointF points[26];
        for(int j=0;j<=25;++j)points[j]=path(tail+(head-tail)*j/25);
        auto tint=o.settings.living.signal;
        const float fade=std::min(1.f,(1-t)*4);
        for(float w:{24.f,12.f,5.f,1.9f}){
            Pen pen(alpha(w<2?Color(Color::White):tint,int(fade*(w>15?45:w>6?95:238))),w);
            pen.SetLineJoin(LineJoinRound);pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
            g.DrawLines(&pen,points,26);
        }
        const PointF tip=path(head);
        SolidBrush spark(alpha(Color::White,int(255*fade)));
        g.FillEllipse(&spark,tip.X-4,tip.Y-4,8.f,8.f);
        if(t>.67f){
            float r=24+(t-.67f)*83;
            Pen ring(alpha(tint,int(235*fade)),3.4f);
            g.DrawEllipse(&ring,b.x-r,b.y-r,2*r,2*r);
        }
    }
}
} // namespace habitat

// Sample the software well before the cursor and trails. Use the previous
// completed colors so the spill remains behind the LCD and controls.
void sampleLivingWell(Graphics &g,Overlay &o,size_t side,Point center,float radius){
    g.Flush(FlushIntentionSync);
    auto &s=o.living;
    for(int i=0;i<16;++i){
        float theta=i*.39269908f-3.14159265f;
        float dx=radius*std::cos(theta),dy=radius*std::sin(theta);
        int r=0,b=0,green=0;
        for(float k:{.44f,.59f,.73f,.85f,.91f}){
            int x=int(center.x+k*dx),y=int(center.y+k*dy);
            if(unsigned(x)>=width || unsigned(y)>=height)continue;
            auto *p=o.pixels.data()+(y*width+x)*4;
            b+=p[0];green+=p[1];r+=p[2];
        }
        s.light[side][i]=Color(255,BYTE(r/5),BYTE(green/5),BYTE(b/5));
    }
    s.sampledStyle[side]=o.settings.well_style[side];
}

void livingGlow(Overlay &o,int side){
    const auto &cfg=o.settings;
    const int style=cfg.well_style[side];
    if(!style)return;
    const auto &s=o.scenes[side];const auto &tune=cfg.tuning[side][layer_count];
    const float t=float(std::fmod(s.clock,4096.));
    BYTE light[256][3];
    for(int j=0;j<256;j++){
        const float a=j/40.5f-3.14159f,x=std::cos(a),y=std::sin(a);
        float sun=.5f+.5f*wave7(a*3+t*1.92f+s.focus.x*4);
        float toward=std::max(0.f,s.last.x*x+s.last.y*y);
        Color c=trail_color(cfg,side);
        if(!gpuWell(o,side) && o.living.sampledStyle[side]==style){
            auto &ring=o.living.light[side];
            c=blendAlbum(ring[j/16],ring[(j/16+1)%16],float(j%16)/16);
        }else{
            // Shader-only wells share the animation phase, motion and palette.
            // Reading their GPU surface back to the CPU would stall OBS.
            if(style==1)c=Color(255,47,181,255);
            if(style==4 && cfg.mixInk)c=blendAlbum(cfg.dyeA,cfg.dyeB,sun);
            if(style==16)c=Color(255,196,220,255);
            if(style==17)c=blendAlbum(Color(255,131,58,255),Color(255,38,255,175),sun);
            if(style==25)c=blendAlbum(Color(255,244,56,212),Color(255,26,172,255),sun);
        }
        const float peak=float(std::max({c.GetR(),c.GetG(),c.GetB(),BYTE(48)}));
        float gain=(.39f+.23f*sun+.25f*s.energy+.57f*toward)*cfg.living.bounce*.01f*tune.alpha;
        auto ch=[&](int value){return BYTE(std::clamp(gain*value*210/peak,0.f,250.f));};
        light[j][0]=ch(c.GetB());light[j][1]=ch(c.GetG());light[j][2]=ch(c.GetR());
    }
    for(auto &p:o.fx.spill[side]){
        int d=80-p.distance,weight=p.mask*d*d/6400;
        auto *v=o.pixels.data()+p.offset;
        for(int k=0;k<3;k++)v[k]+=BYTE((255-v[k])*light[p.angle][k]*weight/65025);
    }
}
void paintLiving(Overlay &o){
    auto &s=o.living;const auto &cfg=o.settings.living;
    const int hz=o.effectBudget.rate(o.useStudio && o.settings.studio.profile==0?15:30);
    if(s.dirty){
        s.dirty=false;s.rendered=std::floor(o.time*hz);
        if(cfg.water || cfg.weather || s.playing){
            s.pixels.resize(width*height*4);
            if(cfg.water==1 && !s.reef.empty())std::memcpy(s.pixels.data(),s.reef.data(),s.pixels.size());
            else std::memset(s.pixels.data(),0,s.pixels.size());
            Bitmap layer(width,height,width*4,PixelFormat32bppPARGB,s.pixels.data());
            Graphics g(&layer);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            float t=float(std::fmod(o.time,4096.));
            if(cfg.water){
                habitat::underwater(g,o,t);
                if(cfg.opacity<100 && (cfg.weather || s.playing)){
                    // Keep weather and pulses independent of the water slider.
                    g.Flush(FlushIntentionSync);
                    const unsigned scale=cfg.opacity*256/100;
                    for(auto &channel:s.pixels)channel=BYTE(channel*scale>>8);
                }
            }
            if(cfg.weather)habitat::weather(g,o,t);
            if(s.playing)habitat::signals(g,o);
        }else s.pixels.clear();
    }
    if(!s.pixels.empty()){
        const int opacity=cfg.water && !cfg.weather && !s.playing?cfg.opacity:100;
        for(const auto &p:o.fx.environment){
            const BYTE *src=s.pixels.data()+p.offset;
            if(!src[3])continue;
            BYTE *dst=o.pixels.data()+p.offset;
            const int mask=p.strength*opacity/100;
            const int keep=255-(src[3]*mask+127)/255;
            const int gain=mask*p.shade/255;
            for(int k=0;k<3;k++)dst[k]=BYTE((dst[k]*keep+src[k]*gain+127)/255);
        }
    }
    if(cfg.equalizer){
        const auto &light=o.settings.lighting;
        const auto &bands=(o.spectrum.mix==light.track?o.spectrum:o.lightingSpectrum).bars;
        const Color a=albumActive(o)?albumColor(o,0):light.low,b=albumActive(o)?albumColor(o,1):light.high;
        int level[16],rgb[16][3];bool active=false;
        for(int i=0;i<16;i++){
            level[i]=int(415*std::clamp(bands[i]*light.sensitivity*.01f,0.f,1.f));
            active|=level[i]>0;
            auto tint=[&](int x,int y){return (x*(15-i)+y*i)/15;};
            rgb[i][0]=tint(a.GetB(),b.GetB());rgb[i][1]=tint(a.GetG(),b.GetG());rgb[i][2]=tint(a.GetR(),b.GetR());
        }
        if(active)for(auto &p:o.fx.environment){
            const int x=p.offset/4%width,y=p.offset/4/width,i=x/50;
            if(!level[i] || x%50<3 || y%14<2)continue;
            const int power=std::clamp(level[i]+(y-285),0,140)*p.strength/255;
            BYTE *dst=o.pixels.data()+p.offset;
            for(int j=0;j<3;j++)dst[j]=BYTE((dst[j]*(255-power)+rgb[i][j]*power*dst[3]/255)/255);
        }
    }
    if(cfg.bounce)for(int side=0;side<2;++side)livingGlow(o,side);
}
