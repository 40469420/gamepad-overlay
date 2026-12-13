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
