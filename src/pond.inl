// Body, paired fins and tail share a traveling spine, with less motion at the head.
void koi(Graphics &g,float x,float y,float angle,float length,float phase,int variety){
    auto saved=g.Save();
    g.TranslateTransform(x,y);g.RotateTransform(angle);g.ScaleTransform(length/100,length/100);
    auto spine=[&](float u,float v=0.f){
        return PointF(38-u, .0019f*u*u*std::sin(phase-u*.047f)+v);
    };
    auto body=[&](float u){
        return (u<18?std::sqrt(std::max(0.f,1-(18-u)*(18-u)/324)):1.f)*
            (12.7f-9.7f*std::pow(std::max(0.f,(u-19)/57),1.55f));
    };
    PointF contour[40];
    for(int j=0;j<20;j++){
        float u=j*4.f;
        contour[j]=spine(u,body(u));contour[39-j]=spine(u,-body(u));
    }
    GraphicsPath fish;fish.AddClosedCurve(contour,40,.28f);
    SolidBrush shadow(Color(96,0,16,23));
    auto shift=g.Save();g.TranslateTransform(-5,8);g.FillPath(&shadow,&fish);g.Restore(shift);
    SolidBrush silk(Color(186,255,238,190)),white(Color(255,255,247,218));
    SolidBrush red(variety==1?Color(255,248,164,31):Color(255,237,59,21));
    SolidBrush black(Color(245,28,36,42));
    Pen ray(Color(170,255,248,222),1.15f);
    for(float side:{-1.f,1.f}){
        const float flap=side*(21+3*std::sin(phase));
        PointF fin[]={spine(19,side*8),spine(28,flap),spine(41,flap*.83f),spine(35,side*7)};
        g.FillClosedCurve(&silk,fin,4);
        g.DrawLine(&ray,fin[0],fin[2]);
        PointF tail[]={spine(71),spine(82,side*6),spine(103,side*13),spine(94,side*3),spine(89)};
        g.FillClosedCurve(&silk,tail,5);
        g.DrawLine(&ray,tail[0],tail[2]);
    }
    g.FillPath(variety==1?&red:&white,&fish);
    auto clipped=g.Save();g.SetClip(&fish,CombineModeIntersect);
    for(int j=0;j<6;j++){
        float u=9+j*11.f;
        PointF p=spine(u,8*std::sin(j*4.f+variety));
        SolidBrush *paint=variety==1?&white:((j+variety)%4==2?&black:&red);
        const float w=variety==1?5.f:9.f+(j%3)*2;
        if(j!=3)g.FillEllipse(paint,p.X-w,p.Y-w*.85f,w*2,w*1.65f);
    }
    LinearGradientBrush sheen(PointF(0,-17),PointF(0,18),Color(100,255,255,255),Color(76,66,30,12));
    g.FillPath(&sheen,&fish);
    Pen ridge(Color(132,255,255,236),2.4f);
    g.DrawBezier(&ridge,spine(16),spine(35,-3),spine(45),spine(62));
    g.Restore(clipped);
    for(float s:{-1.f,1.f})g.FillEllipse(&black,26.f,s*9-1.8f,4.1f,3.6f);
    g.Restore(saved);
}
void paintPond(Graphics &g,const WellScene &scene,float t,float r,const WellTune &tune){
    auto saved=g.Save();g.TranslateTransform(r,r);g.ScaleTransform(r/80,r/80);
    const int count=std::clamp(int(3*tune.density+.5f),1,5);
    for(int i=0;i<count;i++){
        float a=t*.51f+i*6.283185f/count+.20f*std::sin(.75f*t+i);
        float orbit=41+10*std::sin(t*.58f+i*3.7f);
        float x=orbit*std::cos(a),y=orbit*std::sin(a);
        float dx=x-64*scene.focus.x,dy=y-64*scene.focus.y;
        float away=std::min(.65f,1000.f/(dx*dx+dy*dy+200))*scene.energy;
        x+=dx*away;y+=dy*away;
        float d=std::max(1.f,std::hypot(x,y)/55);
        koi(g,x/d,y/d,a*57.29578f+90+-57.29578f*std::atan2(5.8f*std::cos(t*.58f+i*3.7f),orbit*(.51f+.15f*std::cos(.75f*t+i)))+away*22*std::sin(a+i),
            (i==0?57.f:i==1?46.f:38.f)*(count>3?.83f:1),t*5+i*2+scene.energy*2,i%3);
    }
    for(int i=0;i<4;i++){
        float x=i<2?-53.f+i*21:52.f+(i-2)*14,y=i<2?-35.f-i*23:46.f-(i-2)*22;
        y+=std::sin(t+i)*1.4f;
        float d=i%2?8:13;
        SolidBrush shade(Color(95,1,24,28)),leaf(i%2?Color(226,68,132,85):Color(234,36,103,78));
        g.FillEllipse(&shade,x-d+2,y-d+4,2*d,2*d);
        g.FillPie(&leaf,x-d,y-d,2*d,2*d,42.f+114*i,335.f);
        Pen rim(Color(180,173,215,130),1.3f);
        g.DrawArc(&rim,x-d,y-d,2*d,2*d,193.f,100.f);
    }
    for(int i=0;i<7;i++){
        const float a=i*.8976f;
        SolidBrush petal(Color(246,255,211,225));
        g.FillEllipse(&petal,-47+4*std::cos(a),-47+4*std::sin(a),5.f,5.f);
    }
    SolidBrush pollen(Color(255,255,198,54));g.FillEllipse(&pollen,-45.f,-45.f,3.5f,3.5f);
    for(int j=0;j<3;j++){
        float u=std::fmod(t*.66f+j/3.f,1.f),d=4+u*45;
        Pen ripple(Color(BYTE((1-u)*(40+scene.energy*115)),185,251,255),1.1f);
        g.DrawArc(&ripple,scene.focus.x*68-d,scene.focus.y*68-d,d*2,d*2,30.f+j*125,224.f);
    }
    g.Restore(saved);
}
