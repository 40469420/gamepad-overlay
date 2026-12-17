// A single outgoing LCD snapshot. Only the incoming layers are animated.
// Neither the controller nor the GIF and Spotify clocks are crossfaded.
void beginTransition(Overlay &o,bool demo=false){
    if(!o.settings.transition || !o.settings.lcd_enabled)return;
    if(demo){
        o.outgoing={};
        o.outgoing.box=Rect(0,0,1,1);
        o.outgoing.bitmap=std::make_unique<Bitmap>(1,1,PixelFormat32bppPARGB);
        o.outgoing.bitmap->SetPixel(0,0,Color(255,3,4,7));
    }else{
        if(!o.screen_cache.bitmap)return;
        o.outgoing=std::move(o.screen_cache);
    }
    o.transitionAt=o.time;
    o.frame_dirty=true;
}
void advanceTransition(Overlay &o){
    if(!o.outgoing.bitmap)return;
    if(!o.settings.transition || o.time-o.transitionAt>=o.settings.transitionSeconds)
        o.outgoing={};
    o.screen_cache={};
    o.frame_dirty=true;
}
void revealPanel(Graphics &g,Overlay &o,RectF screen){
    auto &prev=o.outgoing;
    if(!prev.bitmap)return;
    float t=std::clamp(float(o.time-o.transitionAt)/o.settings.transitionSeconds,0.f,1.f);
    t=t*t*(3-2*t);
    auto saved=g.Save();
    float alpha=1.f;
    switch(o.settings.transition){
    case 1:alpha=1-t;break;
    case 2:g.SetClip(RectF(screen.X+screen.Width*t,screen.Y,screen.Width*(1-t),screen.Height),CombineModeIntersect);break;
    case 3:g.SetClip(RectF(screen.X,screen.Y,screen.Width,screen.Height*(1-t)),CombineModeIntersect);break;
    case 4:g.SetClip(RectF(screen.X,screen.Y+screen.Height*(1-t)*.5f,screen.Width,screen.Height*t),CombineModeExclude);break;
    default:g.Restore(saved);return;
    }
    if(prev.box.Width==1){
        SolidBrush shade(Color(BYTE(255*alpha),3,4,7));g.FillRectangle(&shade,screen);
    }else if(alpha>=1)g.DrawImage(prev.bitmap.get(),prev.box);
    else{
        ColorMatrix m={{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,alpha,0},{0,0,0,0,1}}};
        ImageAttributes fade;fade.SetColorMatrix(&m);
        g.DrawImage(prev.bitmap.get(),prev.box,0,0,prev.box.Width,prev.box.Height,UnitPixel,&fade);
    }
    g.Restore(saved);
}
