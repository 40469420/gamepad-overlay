// All times except Twitch's UTC stream start use the Windows monotonic clock.
void advanceStream(Overlay &o,uint64_t now,twitch::Snapshot data){
    auto &v=o.stream;
    const auto &opt=o.settings.stream;
    const auto sample=o.previewOnly?sampleStream.load():0;
    bool demo=sample && now>=sample && now-sample<30000;
    if(demo){
        data={};data.poll=now;data.viewers=128;
        data.started=std::time(nullptr)-3872;
        data.followAt=sample;data.follower=L"SampleViewer";
        if(now-sample>=4000){data.subAt=sample+4000;data.subscriber=L"SampleSub";}
        if(v.sample!=sample || (now-sample<8000 && !v.effect)){v.sample=sample;v.effect=2;v.end=sample+8000;}
    }
    if(!demo && opt.enabled){
        const auto trigger=[&](int effect,uint64_t when,int delay,uint64_t &ready){
            if(when<ready || now<when || now-when>2000)return;
            ready=when+1000ULL*delay;v.effect=effect;v.end=when+1000ULL*opt.duration;
        };
        if(data.rewardAt && v.points!=data.rewardAt){
            v.points=data.rewardAt;
            if(opt.points && !opt.reward.empty() && data.reward==opt.reward)
                trigger(4,data.rewardAt,opt.rewardCooldown,v.rewardReady);
        }
        if(data.chatAt && v.chat!=data.chatAt){
            v.chat=data.chatAt;
            if(opt.chat && !(v.effect==4 && now<v.end))
                trigger(data.command==L"!rainbow"?2:data.command==L"!ice"?3:1,data.chatAt,opt.cooldown,v.chatReady);
        }
    }
    if(v.effect){
        if(now>=v.end || (!demo && (!opt.enabled || (v.effect==4?!opt.points:!opt.chat))))v.effect=0;
        o.frame_dirty=true;
    }
    updateChat(o,now,data.chat,demo,sample);
    int card=-1;
    std::wstring title,value;
    auto latest=std::max(data.followAt,data.subAt);
    const int preview=o.previewOnly && now<widgetPreviewUntil.load()?widgetPreview.load():-1;
    if(preview>=0 && preview<5 && opt.widgets[preview]){
        card=preview;
        switch(card){
        case 0:title=L"LIVE VIEWERS";value=std::to_wstring(data.viewers>=0?data.viewers:128);break;
        case 1:title=L"UPTIME";value=L"01:04:32";break;
        case 2:title=L"LATEST FOLLOW";value=data.follower.empty()?L"SampleViewer":data.follower;break;
        case 3:title=L"LATEST SUB";value=data.subscriber.empty()?L"SampleSub":data.subscriber;break;
        case 4:title=opt.title;value=opt.caption.empty()?L"Custom text":opt.caption;break;
        }
    }else if((demo || (opt.enabled && opt.alerts)) && latest && now>=latest && now-latest<(demo?4000:opt.duration*1000)){
        const bool sub=latest==data.subAt;
        title=sub?L"NEW SUBSCRIBER":L"NEW FOLLOWER";value=sub?data.subscriber:data.follower;
    }else if(v.feed.empty()){
        int items[5],n=0;
        bool live=data.poll && now-data.poll<90000 && data.viewers>=0;
        for(int i=0;i<5;++i){
            if(!demo && (!opt.widgets[i] || (i!=4 && !opt.enabled)))continue;
            if((i<2 && !live)||(i==1&&!data.started)||(i==2&&data.follower.empty())||
               (i==3&&data.subscriber.empty())||(i==4&&opt.caption.empty()))continue;
            items[n++]=i;
        }
        if(n)switch(card=items[((demo?now-sample-8000:now)/(demo?4000ULL:1000ULL*opt.interval))%n]){
        case 0:title=L"LIVE VIEWERS";value=std::to_wstring(data.viewers);break;
        case 1:{
            auto secs=std::max<long long>(0,std::time(nullptr)-static_cast<long long>(data.started));
            wchar_t text[32];swprintf_s(text,L"%02lld:%02lld:%02lld",secs/3600,secs/60%60,secs%60);
            title=L"UPTIME";value=text;break;
        }
        case 2:title=L"LATEST FOLLOW";value=data.follower;break;
        case 3:title=L"LATEST SUB";value=data.subscriber;break;
        case 4:title=opt.title;value=opt.caption;break;
        }
    }
    if(v.card!=card||v.title!=title||v.value!=value){
        if(v.card!=card || v.title!=title || v.value.empty()!=value.empty())beginTransition(o);
        v.card=card;
        v.title=title;v.value=value;o.screen_cache={};o.frame_dirty=true;
    }
}
void streamCard(Graphics &g,const StreamView &card,RectF safe,const StreamOptions &opt){
    auto p=card.card>=0?opt.placement[card.card]:LcdLayer{};
    auto saved=g.Save();
    g.SetClip(safe,CombineModeIntersect);
    // Keep the two lines inside the readable region below the Xbox notch.
    const float unit=std::min(safe.Height/47.f,std::min(safe.Height/54.f,safe.Width/164.f)*p.scale);
    const float margin=std::max(0.f,safe.Height*.5f-22.f*unit);
    safe.Y+=std::clamp(safe.Height*p.y,-margin,margin);
    safe.X+=safe.Width*p.x;
    StringFormat fmt;fmt.SetAlignment(StringAlignmentCenter);fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);fmt.SetTrimming(StringTrimmingEllipsisCharacter);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    const float mid=safe.Y+safe.Height*.5f;
    auto line=[&](const std::wstring &s,float y,float size,Color color){
        Font measure(L"Segoe UI",size*unit,FontStyleBold,UnitPixel);
        RectF bounds;
        g.MeasureString(s.c_str(),-1,&measure,PointF(0,0),&bounds);
        float fit=std::clamp((safe.Width-9)/std::max(1.f,bounds.Width),.58f,1.f);
        Font font(L"Segoe UI",size*unit*fit,FontStyleBold,UnitPixel);
        SolidBrush ink(color);
        g.DrawString(s.c_str(),-1,&font,RectF(safe.X+4,mid+y*unit,safe.Width-8,(size+6)*unit),&fmt,&ink);
    };
    line(card.title,-22,11,Color(255,155,215,255));
    line(card.value,-6,19,Color(255,245,249,255));
    g.Restore(saved);
}
