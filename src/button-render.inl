void fxLoad(Settings &s,obs_data_t *v){
    for(int i:fxKeys){
        auto [style,end,a,b,c,p,speed,ms,size,opacity,depth]=fxRead(v,i);
        if(!style)continue;
        if(!depth && (style==Depress || style==Spring) && !obs_data_has_user_value(v,fxKey(i,fxFields[10]).c_str()))depth=s.press_depth;
        s.fx[i]={style,end,color(a),color(b),color(c),p*.01f,speed*.01f,ms*.001f,size*.01f,opacity*.01f,depth*.01f};
        s.hasFx=true;
    }
}
void fxTick(Overlay &o,const XINPUT_GAMEPAD &pad,float dt){
    if(!o.settings.hasFx)return;
    for(int i:fxKeys){
        const auto &f=o.settings.fx[i];
        if(!f.style)continue;
        auto &v=o.fxState[i];
        const float pressure=i==16?pad.bLeftTrigger/255.f:i==17?pad.bRightTrigger/255.f:float((pad.wButtons>>i)&1);
        const bool held=pressure>0;
        if(!held && !v.held && !v.tail && !v.travel)continue;
        const bool edge=held!=v.held;
        const float step=dt*f.speed/.55f;
        if(edge){
            v.held=held;
            if(held){
                v.clock=0;
                v.energy=std::min(1.f,v.energy+.3f);
            }
        }
        if(held){
            v.pressure=pressure;v.tail=1;
            if(f.style==BuildHeat)v.energy=std::min(1.f,v.energy+step*.12f);
        }else{
            v.tail=f.release==1?0:std::max(0.f,v.tail-dt/f.duration);
            v.energy=std::max(0.f,v.energy-dt/f.duration*.5f);
        }
        if(!v.tail)v.energy=0;
        float old=v.travel;
        const float delta=dt*1000*f.speed/std::max(15,o.settings.press_response);
        v.travel=held?std::min(pressure,v.travel+delta):std::max(0.f,v.travel-delta);
        if(!held && f.release==1)v.travel=0;
        bool dynamic=f.style==Trace || f.style==Breathe || (f.style==BuildHeat && v.energy<1);
        o.frame_dirty|=edge || !held || old!=v.travel || dynamic || v.clock<1;
        v.clock+=step;
        if(v.clock>1000)v.clock-=998;
    }
}
float fxDepth(const Overlay &o,int i){
    auto &v=o.fxState[i];auto &f=o.settings.fx[i];
    if(!f.style)return 0;
    const float t=1-v.tail;
    const float recoil=!v.held && (f.release==3 || f.style==Spring)?std::sin(12*t)*v.tail*.65f:0;
    return f.depth*f.opacity*std::clamp(v.travel-recoil,-.6f,1.f);
}
// Static contour and original pixels preserve glyphs even at maximum travel.
void shadeCap(Graphics &g,GraphicsPath &path,float depth){
    if(!depth)return;
    RectF b;path.GetBounds(&b);
    const float a=std::abs(depth);
    PointF top(b.X,b.Y),bottom(b.X,b.GetBottom());
    if(depth<0)std::swap(top,bottom);
    LinearGradientBrush shade(top,bottom,Color(BYTE(140*a),0,0,0),Color(0,0,0,0));
    g.FillPath(&shade,&path);
    auto save=g.Save();g.SetClip(&path,CombineModeIntersect);
    LinearGradientBrush bevel(top,bottom,Color(BYTE(230*a),1,2,7),Color(BYTE(95*a),255,255,255));
    Pen edge(&bevel,1.f+6.f*a);edge.SetLineJoin(LineJoinRound);
    g.DrawPath(&edge,&path);g.Restore(save);
}
bool fxActive(const Overlay &o,int i){return o.settings.fx[i].style && (o.fxState[i].tail || o.fxState[i].travel);}
void fxPaint(Graphics &g,const Overlay &o,int i,GraphicsPath &path){
    if(!fxActive(o,i))return;
    const auto &f=o.settings.fx[i];const auto &v=o.fxState[i];
    shadeCap(g,path,fxDepth(o,i));
    float a=v.tail*f.opacity*v.pressure;
    if(a<=0)return;
    RectF b;path.GetBounds(&b);
    const float x=b.X+b.Width/2,y=b.Y+b.Height/2;
    const float r=std::max(10.f,std::min(b.Width,b.Height)*.5f);
    const float t=std::min(1.f,v.clock),q=1-t;
    const float tau=6.2831853f;
    const float wave=.5f-.5f*std::cos(tau*v.clock);
    float mix=t;
    if(f.style==Breathe){a*=.23f+.77f*wave;mix=wave;}
    if(f.style==BuildHeat){a*=v.energy;mix=v.energy;}
    if(f.style==Pulse)a*=.17f+.83f*q*q;
    if(f.style==Afterglow)mix=1-v.tail;
    if(f.style==Depress)a*=.38f;
    if(f.style==Spring)a*=.45f+.55f*std::abs(std::cos(t*8)*q);
    auto blend=[&](float u,float w){return BYTE(u+(w-u)*mix);};
    Color c(255,blend(f.primary.GetR(),f.secondary.GetR()),blend(f.primary.GetG(),f.secondary.GetG()),blend(f.primary.GetB(),f.secondary.GetB()));
    auto ink=[&](Color k,float alpha){return Color(BYTE(std::clamp(alpha*a,0.f,255.f)),k.GetR(),k.GetG(),k.GetB());};
    if(f.intensity>0)for(int j=3;j>0;--j){
        Pen glow(ink(f.glow,f.intensity*(76-17*j)),j*4.f*f.size);
        glow.SetLineJoin(LineJoinRound);g.DrawPath(&glow,&path);
    }
    SolidBrush fill(ink(c,(i==6||i==7)?20.f:61.f));
    g.FillPath(&fill,&path);
    Pen edge(ink(c,f.style==Trace?45.f:195.f),1.7f*f.size);
    edge.SetLineJoin(LineJoinRound);g.DrawPath(&edge,&path);
    auto ring=[&](float progress,float radius,float strength){
        if(progress>=1)return;
        const float d=radius*f.size;
        Pen p(ink(c,225*(1-progress)*strength),(.9f+2*(1-progress))*f.size);
        g.DrawEllipse(&p,x-d,y-d,d*2,d*2);
    };
    switch(f.style){
    case Ripple:{
        auto save=g.Save();g.SetClip(&path,CombineModeIntersect);
        ring(t,r*t*1.65f,1);if(t>.22f)ring(t,r*(t-.22f)*1.45f,.8f);
        g.Restore(save);break;
    }
    case Shockwave:ring(t,r+46*(1-q*q),1);break;
    case Spring:if(!v.held)ring(1-v.tail,r+13*std::sin((1-v.tail)*12)*v.tail,1);break;
    case Sparks:
        if(t<1)for(int n=0;n<12;++n){
            float rad=n*2.39996f+i;
            float dx=std::cos(rad),dy=std::sin(rad),len=(1-q*q)*(16+n%5*5)*f.size;
            float u=x+dx*(b.Width*.47f+len),w=y+dy*(b.Height*.47f+len)+t*t*15;
            Pen p(ink(n%2?f.primary:f.secondary,250*q),1.8f*f.size);
            g.DrawLine(&p,u,w,u+dx*q*7,w+dy*q*7);
        }
        break;
    case Trace:{
        GraphicsPath flat;flat.AddPath(&path,FALSE);flat.Flatten(nullptr,.5f);
        PointF pts[256];int n=flat.GetPointCount();
        if(n<2||n>256)break;
        flat.GetPathPoints(pts,n);
        // Batch contiguous strokes into fading bands instead of a pen per three pixels.
        float arc[257]{};
        for(int j=0;j<n;++j){
            auto &a=pts[j],&b=pts[(j+1)%n];
            arc[j+1]=arc[j]+std::hypot(a.X-b.X,a.Y-b.Y);
        }
        float total=arc[n];
        if(total<.01f)break;
        auto sample=[&](float d,int &seg){
            seg=std::clamp(int(std::upper_bound(arc,arc+n+1,d)-arc)-1,0,n-1);
            float u=(d-arc[seg])/std::max(.00001f,arc[seg+1]-arc[seg]);
            auto &a=pts[seg],&b=pts[(seg+1)%n];
            return PointF(a.X+(b.X-a.X)*u,a.Y+(b.Y-a.Y)*u);
        };
        Pen tracer(f.primary,3.f*f.size);
        tracer.SetLineJoin(LineJoinRound);
        tracer.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
        for(int band=8;band>=0;--band){
            float start=std::fmod(v.clock+1.f-(band+1)*.05f,1.f)*total;
            float end=start+.05f*total;
            int a,b;
            PointF line[260];
            line[0]=sample(start,a);
            PointF tip=sample(end>=total?end-total:end,b);
            if(end>=total)b+=n;
            int count=1;
            for(int j=a+1;j<=b;++j)line[count++]=pts[j%n];
            line[count++]=tip;
            tracer.SetColor(ink(band<2?f.primary:f.secondary,255*(1-band/9.f)));
            g.DrawLines(&tracer,line,count);
        }
        break;
    }
    }
    if(!v.held && f.release==2)ring(1-v.tail,r+25*(1-v.tail),1);
    if(!v.held && f.release==3 && f.style!=Spring)ring(1-v.tail,r+8*std::sin(12*(1-v.tail)),1);
}
