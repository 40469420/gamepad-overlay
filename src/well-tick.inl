void readTuning(Settings &cfg,obs_data_t *v){
    for(int side=0;side<2;side++)for(int id=0;id<=layer_count;id++){
        if(id==rim_impact)continue;
        auto prefix=tunePrefix(side,id);
        auto &t=cfg.tuning[side][id];
        auto get=[&](int n){
            const auto &f=tuneFields[n];
            auto raw=obs_data_get_int(v,(prefix+f.key).c_str());
            int value=f.hi==0xffffff?int(raw&0xffffff):std::clamp(int(raw),f.lo,f.hi);
            t.custom|=value!=f.initial;
            return value;
        };
        t.palette=get(0)!=0;
        t.a=color(get(1));t.b=color(get(2));t.halo=color(get(3));
        t.power=get(4)*.01f;t.alpha=get(5)*.01f;t.rate=get(6)*.01f;t.density=get(7)*.01f;
        t.sense=get(8)*.01f;t.life=get(9)*.01f;t.blend=get(10);
    }
}
void steerKoi(WellScene &s,Point cursor,float dt,int count){
    if(count!=s.stocked){
        for(int j=s.stocked;j<count;++j){
            float a=j*6.283185f/count;
            // A live density edit should leave swimming fish where they are.
            // Place each newcomer in the widest opening away from the stick.
            if(s.stocked){
                float best=-1;
                for(int k=0;k<32;++k){
                    float angle=k*6.283185f/32;
                    float x=.51f*std::cos(angle),y=.51f*std::sin(angle);
                    auto distance=[&](Point p){return (x-p.x)*(x-p.x)+(y-p.y)*(y-p.y);};
                    float gap=distance(cursor);
                    for(int i=0;i<j;++i)gap=std::min(gap,distance(s.fish[i].pos));
                    if(gap>best){best=gap;a=angle;}
                }
            }
            auto &fish=s.fish[j];
            fish.pos={.51f*std::cos(a),.51f*std::sin(a)};
            fish.vel={-.26f*std::sin(a),.26f*std::cos(a)};
            fish.heading=a*57.29578f+90;
            fish.phase=a;
        }
        s.stocked=count;
    }
    // Short substeps keep turns stable across preview and program frame rates.
    const int n=std::max(1,int(std::ceil(dt*90)));
    dt/=n;
    for(int step=0;step<n;++step)for(int i=0;i<count;++i){
        auto &f=s.fish[i];
        auto p=f.pos;
        float r=std::max(.001f,std::hypot(p.x,p.y)),dx=p.x/r,dy=p.y/r;
        float outward=(.5f+.1f*std::sin(f.phase*.27f)-r)*1.05f;
        Point goal{dx*outward-dy*.29f,dy*outward+dx*.29f};
        auto avoid=[&](Point other,float reach,float speed){
            float x=p.x-other.x,y=p.y-other.y,d=std::max(.001f,std::hypot(x,y));
            float power=std::max(0.f,1-d/reach)*speed/d;
            goal.x+=x*power;goal.y+=y*power;
        };
        avoid(cursor,.48f,1.45f+s.energy);
        for(int j=0;j<count;++j)if(i!=j)avoid(s.fish[j].pos,.35f,1.25f);
        float rate=1-std::exp(-dt*7);
        f.vel.x+=(goal.x-f.vel.x)*rate;f.vel.y+=(goal.y-f.vel.y)*rate;
        if(r>.61f){
            float push=std::max(0.f,dx*f.vel.x+dy*f.vel.y)*std::min(1.f,(r-.61f)*12);
            f.vel.x-=push*dx;f.vel.y-=push*dy;
        }
        f.pos.x+=dt*f.vel.x;f.pos.y+=dt*f.vel.y;
        float speed=std::hypot(f.vel.x,f.vel.y);
        if(speed>.02f)f.heading=std::atan2(f.vel.y,f.vel.x)*57.29578f;
        f.phase+=dt*(3.1f+speed*7);
    }
}
void advanceScene(Overlay &o,size_t side,Point input,float seconds){
    auto &s=o.scenes[side];
    auto &cfg=o.settings;
    auto &t=cfg.tuning[side][layer_count];
    auto &layers=cfg.layers[side];
    float dt=std::clamp(seconds,.0001f,.1f);
    float dx=input.x-s.last.x,dy=input.y-s.last.y;
    float speed=std::min(1.f,.19f*std::hypot(dx,dy)/dt);
    float old=s.energy;
    s.energy=std::max(speed,s.energy*std::exp(-dt*6/t.life));
    const int style=cfg.well_style[side];
    if(style==pond)steerKoi(s,{input.x*t.sense,input.y*t.sense},dt*t.rate,
        std::clamp(int(3*t.density+.5f),1,5));
    const float distance=std::hypot(input.x,input.y);
    const float outward=(input.x*dx+input.y*dy)/dt;
    const bool liquid=style==1 || style==4 || style==pond || style==16 || style==25;
    bool splashing=s.splashAge<.62f;
    s.splashAge+=dt;
    // Small sensor fluctuations while held against the rim aren't new hits.
    if(distance<.76f)s.rimArmed=true;
    if(style && s.rimArmed && distance>.83f && outward>1.2f && s.splashAge>.14f){
        s.rimArmed=false;
        s.impact={input.x/distance,input.y/distance};
        s.splashAge=0;s.splashPower=std::min(1.f,outward*.18f);
    }
    if((liquid || cfg.spread>0) && (splashing || s.splashAge<.62f))o.frame_dirty=true;
    if(style && cfg.spread>0 && !cfg.floating && (old>.005f || s.energy>.005f))o.frame_dirty=true;
    float lag=1-std::exp(-dt*7/t.life);
    s.focus.x+=(std::clamp(input.x*t.sense,-1.f,1.f)-s.focus.x)*lag;
    s.focus.y+=(std::clamp(input.y*t.sense,-1.f,1.f)-s.focus.y)*lag;
    s.velocity.x+=(dx/dt-s.velocity.x)*lag;
    s.velocity.y+=(dy/dt-s.velocity.y)*lag;
    s.clock+=dt*t.rate;
    s.age+=dt;
    if(speed>.025f){
        s.wake=3;
        if(speed>.48f && s.age>.23f){s.age=0;s.origin=input;s.kick=speed;}
    }
    s.last=input;
    if(o.time-s.sample>=.014 || s.count==0){
        s.history[s.next]=input;s.next=(s.next+1)%64;s.count=std::min(64,s.count+1);s.sample=o.time;
    }
    bool animate=layers[satellites];
    for(int id=chromatic;id<trail_layer;id++)if(layers[id]){
        auto &opt=cfg.tuning[side][id];
        animate|=s.wake>3-std::min(3.f,opt.life/opt.rate) || old>.01f;
    }
    if(layers[shockwaves])animate|=s.age<.85f*cfg.tuning[side][shockwaves].life/cfg.tuning[side][shockwaves].rate+dt;
    s.wake=std::max(0.f,s.wake-dt);
    o.frame_dirty|=animate;
}
