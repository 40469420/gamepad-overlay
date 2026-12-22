bool aquariumCrossing(const Overlay &o){
    const auto &cfg=o.settings;
    const auto &layer=cfg.panel.layers[aquarium_layer];
    return !cfg.floating && cfg.panel.uses(cfg.lcd_mode,aquarium_id) &&
        !layer.x && !layer.y && layer.scale==1 && layer.alpha==1 &&
        !o.starting && !o.sleep_mix && o.stream.value.empty();
}
void migratingKoi(Graphics &g,const Overlay &o){
    const bool ps=o.settings.playstation;
    const auto left=shellControl(ps,6),right=shellControl(ps,7);
    const float t=float(std::fmod(o.time,4096.));
    auto route=[&](float angle){
        float u=.5f+.5f*std::sin(angle);
        auto stick=position(o.pad,u<.5f?0:1);
        float crest=4*u*(1-u);
        float x=left.x+(right.x-left.x)*u;
        float y=left.y+(right.y-left.y)*u;
        return Point{x+crest*(400-(left.x+right.x)*.5f)-stick.x*18,
                     y+crest*((ps?154:193)-(left.y+right.y)*.5f)+18*std::cos(angle)-stick.y*16};
    };
    for(int i=0;i<2;i++){
        float a=.53f*t+i*3.141593f;
        auto p=route(a),q=route(a+.015f);
        koi(g,p.x,p.y,std::atan2(q.y-p.y,q.x-p.x)*57.29578f,54.f,5*t+i,i);
    }
}

void aquariumPanel(Graphics &g,Overlay &o,RectF r){
    LinearGradientBrush lagoon(r,Color(255,20,142,158),Color(255,3,33,57),90.f);
    g.FillRectangle(&lagoon,r);
    float t=float(std::fmod(o.time,4096.));
    Pen glint(Color(110,186,248,255),.9f);
    for(int j=0;j<21;j++){
        float x=r.X+r.Width*habitat::noise(71+j)+3*std::sin(t+j);
        float y=r.GetBottom()-r.Height*std::fmod(.19f*t+habitat::noise(j),1.f);
        float d=2+4*habitat::noise(j+19);
        g.DrawEllipse(&glint,x,y,d,d);
    }
    for(int i=0;i<3;i++){
        auto stick=position(o.pad,i%2);
        float a=.64f*t+i*2.09f;
        float x=r.X+r.Width*(.5f+.35f*std::sin(a)-.11f*stick.x);
        float y=r.Y+r.Height*(.57f+.21f*std::cos(a)-.12f*stick.y);
        koi(g,x,y,std::atan2(-.42f*std::sin(a),std::cos(a))*57.29578f,r.Width*.24f,5*t+i,i);
    }
    if(aquariumCrossing(o))migratingKoi(g,o);
}
