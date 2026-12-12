Color mix7(Color a,Color b,float t,float alpha=255){
    auto c=[&](float x,float y){return BYTE(x+(y-x)*sat7(t));};
    return Color(BYTE(std::clamp(alpha,0.f,255.f)),c(a.GetR(),b.GetR()),c(a.GetG(),b.GetG()),c(a.GetB(),b.GetB()));
}
Color speedTint(const Overlay &o,size_t side,Color base){
    if(!o.settings.layers[side][velocity_color])return base;
    auto &opt=o.settings.tuning[side][velocity_color];
    const float k=sat7(o.scenes[side].energy*opt.sense);
    Color ramp=mix7(opt.palette?opt.a:base,opt.palette?opt.b:Color(255,255,85,39),k);
    return mix7(base,ramp,opt.alpha);
}
void accent7(Graphics &g,const Overlay &o,size_t side,int id,Point center,float radius,Color color){
    const auto &s=o.scenes[side];
    auto &t=o.settings.tuning[side][id];
    float time=float(std::fmod(o.time*t.rate,4096.)),energy=sat7(s.energy*t.sense);
    Point input=position(o.pad,side),head=plot(input,center,radius-5);
    float travel=sat7(std::hypot(input.x,input.y)*t.sense),reach=radius-5;
    auto prev=[&](int n){return plot(s.history[(s.next-1-std::min(std::max(0,s.count-1),n)+128)%64],center,reach);};
    Color a=t.palette?t.a:color,b=t.palette?t.b:Color(255,255,255,255);
    auto dot=[&](Point p,float r,Color c){
        SolidBrush brush(c);g.FillEllipse(&brush,p.x-r,p.y-r,r*2,r*2);
    };
    if(id==chromatic){
        // Refract opposite color channels around the moving stick, using the
        // already composited backdrop so the split works on every well.
        float delta=(1.5f+energy*5)*t.density;
        if(energy>.015f){
            const int x0=int(head.x)-24,y0=int(head.y)-24;
            std::array<DWORD,48*48> lens{};
            auto sample=[&](int x,int y,int channel){
                if(unsigned(x)>=width || unsigned(y)>=height)return 0.f;
                return float(o.pixels[(y*width+x)*4+channel]);
            };
            for(int y=0;y<48;y++)for(int x=0;x<48;x++){
                float m=1-((x-24)*(x-24)+(y-24)*(y-24))/576.f;
                if(m<=0)continue;
                int sx=x+x0,sy=y+y0;
                float offset=delta*m*energy;
                int d=int(offset);
                float f=offset-d;
                float red=sample(sx+d,sy,2)*(1-f)+sample(sx+d+1,sy,2)*f;
                float blue=sample(sx-d,sy,0)*(1-f)+sample(sx-d-1,sy,0)*f;
                lens[y*48+x]=(DWORD(240*m*energy)<<24)|(rgb7(red,sample(sx,sy,1),blue)&0xffffff);
            }
            Bitmap patch(48,48,192,PixelFormat32bppARGB,reinterpret_cast<BYTE*>(lens.data()));
            g.DrawImage(&patch,Rect(x0,y0,48,48));
        }
        dot({head.x-delta,head.y},2.6f,mix7(t.palette?a:Color(255,255,41,98),a,0,160));
        dot({head.x+delta,head.y},2.6f,mix7(t.palette?b:Color(255,35,239,255),b,0,160));
    }else if(id==shockwaves){
        for(int j=0;j<int(2*t.density+.5f);++j){
            float u=s.age*t.rate/(.55f*t.life)-j*.15f;
            if(u>=1 || u<=0 || !s.kick)continue;
            auto p=plot(s.origin,center,reach);
            float d=radius*(2*u-u*u)*1.6f;
            Pen ring(mix7(a,b,u,215*(1-u)*sat7(s.kick*t.sense)),2.2f-u);
            g.DrawEllipse(&ring,p.x-d,p.y-d,2*d,2*d);
        }
    }else if(id==motion_blur || id==shedding){
        int count=std::min(s.count-1,int((id==motion_blur?10:24)*t.density));
        for(int j=count;j>0;j--){
            float u=float(j)/count;
            Point p=prev(int(u*(id==motion_blur?7:22)*t.life/t.rate));
            if(id==motion_blur){
                auto next=prev(int((j-1.f)/count*7*t.life/t.rate));
                Pen blur(mix7(a,b,u,155*(1-u)*energy),6-4*u);
                blur.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
                g.DrawLine(&blur,p.x,p.y,next.x,next.y);
            }else{
                float angle=2.4f*j+time;
                float d=u*radius*.48f;
                p.x+=std::cos(angle)*d;p.y+=std::sin(angle)*d;
                dot(p,1.7f-u,mix7(a,b,u,230*(1-u)*sat7(1-(3-s.wake)*t.rate/t.life)*t.sense));
            }
        }
    }else if(id==elastic){
        Point p=prev(int(6*t.life/t.rate));
        p.x=head.x+(p.x-head.x)*t.sense;p.y=head.y+(p.y-head.y)*t.sense;
        Pen thread(mix7(a,b,travel,110+130*travel),1.7f*t.density);
        g.DrawBezier(&thread,center.x,center.y,p.x,p.y,head.x+(head.x-p.x)*.34f,head.y+(head.y-p.y)*.34f,head.x,head.y);
    }else if(id==satellites){
        int count=std::max(1,int(3*t.density));
        for(int j=0;j<count;j++)for(int step=5;step>=0;step--){
            float angle=time*3+6.283185f*j/count-step*.09f*t.life;
            float d=radius*(.18f+.11f*energy);
            dot({head.x+d*std::cos(angle),head.y+d*std::sin(angle)},2-step*.23f,
                mix7(a,b,float(j)/count,240-step*42.f));
        }
    }else if(id==edge_light){
        float angle=std::atan2(input.y,input.x)*57.29578f;
        for(int j=0;j<6;j++){
            float r=radius-2-j*1.4f,span=(35+87*travel)*t.density;
            Pen p(mix7(a,b,energy,(155-28*j)*travel),2.f);
            g.DrawArc(&p,center.x-r,center.y-r,2*r,2*r,angle-span/2,span);
        }
    }
}
