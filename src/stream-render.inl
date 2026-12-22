std::wstring widgetClock(std::time_t when,int format){
    std::tm t{};if(localtime_s(&t,&when))return L"";
    const int hour=format<2?t.tm_hour:(t.tm_hour+11)%12+1;
    wchar_t text[24];
    swprintf_s(text,format%2?L"%02d:%02d:%02d":L"%02d:%02d",hour,t.tm_min,t.tm_sec);
    return std::wstring(text)+(format<2?L"":t.tm_hour<12?L" AM":L" PM");
}
// Read each EventSub delivery once per overlay. A viewer command cannot
// interrupt a paid event, even when both use the same color.
Color rewardColor(const std::wstring &input,Color fallback){
    size_t start=!input.empty() && input.front()==L'#'?1:0;
    if(input.size()!=start+6)return fallback;
    unsigned rgb=0;
    for(size_t i=start;i<input.size();i++){
        wchar_t ch=input[i];
        int n=ch>=L'0' && ch<=L'9'?ch-L'0':ch>=L'a' && ch<=L'f'?ch-L'a'+10:
              ch>=L'A' && ch<=L'F'?ch-L'A'+10:-1;
        if(n<0)return fallback;
        rgb=(rgb<<4)|n;
    }
    return Color(255,BYTE(rgb>>16),BYTE(rgb>>8),BYTE(rgb));
}
void streamReactions(StreamView &v,const StreamOptions &opt,const twitch::Snapshot &data,uint64_t now){
    auto &q=v.waiting;
    if(!opt.enabled){v.effect=0;q.clear();return;}
    if(now>=v.end || v.origin==-2 || (v.origin==-1 && !opt.chat) ||
       (v.origin>=0 && v.effect!=opt.reactions[v.origin]) ||
       (v.origin==twitch::Redemption && !opt.points))v.effect=0;
    q.erase(std::remove_if(q.begin(),q.end(),[&](const auto &e){
        return now<e.time || now-e.time>15000 || !opt.reactions[e.kind] ||
            (e.kind==twitch::Redemption && (!opt.points || e.reward!=opt.reward)) ||
            (e.kind==twitch::Bits && e.amount<unsigned(opt.minBits)) ||
            (e.kind==twitch::Raid && e.amount<unsigned(opt.minRaid));
    }),q.end());
    auto lower=[&](const auto &a,const auto &b){return opt.priority[a.kind]<opt.priority[b.kind];};
    for(const auto &e:data.recent){
        if(e.serial<=v.serial)continue;
        // The snapshot can arrive just after the worker sampled its clock.
        // Leave this delivery for the next poll instead of consuming it.
        if(e.time>now)break;
        v.serial=e.serial;
        if(now-e.time>2000 || !opt.reactions[e.kind])continue;
        if(e.kind==twitch::Bits && e.amount<unsigned(opt.minBits))continue;
        if(e.kind==twitch::Raid && e.amount<unsigned(opt.minRaid))continue;
        if(e.kind==twitch::Bits && std::any_of(q.begin(),q.end(),
            [](const auto &item){return item.kind==twitch::Bits;}))continue;
        if(e.kind==twitch::Redemption &&
           (!opt.points || opt.reward.empty() || e.reward!=opt.reward || e.time<v.rewardReady))continue;
        // Keep arrival order among ties, including when a burst fills the queue.
        if(q.size()>=8){
            auto last=std::min_element(q.rbegin(),q.rend(),lower);
            if(!lower(*last,e))continue;
            q.erase(last.base()-1);
        }
        if(e.kind==twitch::Redemption)v.rewardReady=e.time+1000ULL*opt.rewardCooldown;
        q.push_back(e);
    }
    if((!v.effect || v.origin==-1) && !q.empty()){
        auto next=std::max_element(q.begin(),q.end(),lower);
        v.origin=next->kind;v.effect=opt.reactions[v.origin];v.end=now+1000ULL*opt.duration;
        if(v.effect==5)v.takeover=rewardColor(next->input,opt.color);
        q.erase(next);
    }
    if(data.chatAt && data.chatAt<=now && data.chatAt!=v.chat){
        v.chat=data.chatAt;
        if(opt.chat && (!v.effect || v.origin==-1) && v.chat>=v.chatReady && now>=v.chat && now-v.chat<=2000){
            v.origin=-1;v.effect=data.command==L"!rainbow"?2:data.command==L"!ice"?3:1;
            v.chatReady=v.chat+1000ULL*opt.cooldown;v.end=v.chat+1000ULL*opt.duration;
        }
    }
}
void advanceStream(Overlay &o,uint64_t now,twitch::Snapshot data){
    auto &v=o.stream;
    const auto &opt=o.settings.stream;
    if(o.resetCount.exchange(false))v.presses=0;
    auto adds=o.counterAdds.exchange(0);
    if(opt.widgets[6] && opt.counterSource<3)v.presses+=adds;
    const unsigned skips=o.skipCards.exchange(0);
    auto sample=o.previewOnly?sampleStream.load():0;
    if(sample && now>=sample && now-sample>=30000)sampleStream.compare_exchange_strong(sample,0);
    const bool demo=sample && now>=sample && now-sample<30000;
    const int stage=demo?int((now-sample)/4000):-1;
    const int previous=v.effect;
    if(demo){
        v.waiting.clear();
        data={};data.poll=now;data.viewers=128;data.started=std::time(nullptr)-3872;
        data.follower=L"SampleViewer";data.subscriber=L"SampleSub";
        data.totals={4,2,500,7};
        v.origin=-2;
        v.effect=stage==0?2:stage<=4?opt.reactions[stage-1]:0;
        if(stage==1)data.subAt=sample+4000;
        if(stage==4)v.takeover=Color(255,21,214,197);
        if(stage==4 && !opt.points)v.effect=0;
    }else if(o.muteReactions.load()){
        v.effect=0;v.waiting.clear();v.chat=data.chatAt;
        if(!data.recent.empty())v.serial=data.recent.back().serial;
    }else streamReactions(v,opt,data,now);
    const uint64_t lifetime=1000ULL*opt.duration;
    if(opt.engrave && (demo || opt.enabled) && !o.muteReactions.load() && !o.settings.floating &&
       data.subAt && now>=data.subAt && now-data.subAt<lifetime && !data.subscriber.empty()){
        auto age=now-data.subAt;
        float reveal=std::min(1.f,float(std::min(age,lifetime-age))/625.f);
        if(v.engraving!=data.subscriber || v.reveal!=reveal)o.frame_dirty=true;
        v.engraving=data.subscriber;v.reveal=reveal;
    }else if(!v.engraving.empty()){
        v.engraving.clear();o.frame_dirty=true;
    }
    if(v.effect || previous)o.frame_dirty=true;
    updateChat(o,now,data.chat,demo,sample);
    int card=-1;
    std::wstring title,value;
    auto latest=std::max(data.followAt,data.subAt);
    const int preview=o.previewOnly && now<widgetPreviewUntil.load()?widgetPreview.load():-1;
    bool example=preview>=0 && preview<widgetCount && opt.widgets[preview];
    if(example)card=preview;
    else if(demo && stage<=4){
        static const wchar_t *labels[]={L"NEW FOLLOWER",L"NEW SUBSCRIBER",L"INCOMING RAID",L"BITS",L"REDEMPTION"};
        static const wchar_t *samples[]={L"SampleViewer",L"SampleSub",L"42 viewers",L"500 Bits",L"Controller glow"};
        title=labels[stage];value=stage==4 && !opt.reward.empty()?opt.reward:samples[stage];
    }else if(opt.enabled && opt.alerts && latest && now>=latest && now-latest<opt.duration*1000ULL){
        const bool sub=latest==data.subAt;
        title=sub?L"NEW SUBSCRIBER":L"NEW FOLLOWER";value=sub?data.subscriber:data.follower;
    }else if(v.feed.empty()){
        int items[widgetCount],n=0;
        bool live=data.poll && now>=data.poll && now-data.poll<90000 && data.viewers>=0;
        for(int i=0;i<widgetCount;++i){
            if(!demo && (!opt.widgets[i] || (i<4 && !opt.enabled)))continue;
            if((i<2 && !live)||(i==1&&!data.started)||(i==2&&data.follower.empty())||
               (i==3&&data.subscriber.empty())||(i==4&&opt.caption.empty())||
               (i==6 && opt.counterSource>=3 && !opt.enabled && !demo))continue;
            items[n++]=i;
        }
        if(n){
            const auto period=1000ULL*opt.interval;
            if(skips){
                auto slot=(now+v.rotationOffset)/period;
                v.rotationOffset=((slot+skips)*period-now)%(period*n);
            }
            card=items[(demo?(now-sample-20000)/2000:(now+v.rotationOffset)/period)%n];
        }
    }
    switch(card){
    case 0:title=L"LIVE VIEWERS";value=std::to_wstring(data.viewers>=0?data.viewers:128);break;
    case 1:{
        auto secs=data.started?std::max<long long>(0,std::time(nullptr)-static_cast<long long>(data.started)):3872LL;
        wchar_t text[32];swprintf_s(text,L"%02lld:%02lld:%02lld",secs/3600,secs/60%60,secs%60);
        title=L"UPTIME";value=text;break;
    }
    case 2:title=L"LATEST FOLLOW";value=data.follower.empty()?L"SampleViewer":data.follower;break;
    case 3:title=L"LATEST SUB";value=data.subscriber.empty()?L"SampleSub":data.subscriber;break;
    case 4:title=opt.title;value=opt.caption.empty()?L"Custom text":opt.caption;break;
    case 5:title=L"LOCAL TIME";value=widgetClock(std::time(nullptr),opt.clockStyle);break;
    case 6:{
        title=opt.counterLabel;
        auto n=opt.counterSource>=3?data.totals[opt.counterSource-3]:v.presses;
        value=std::to_wstring(n+opt.counterStart);break;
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
    // Position the card within the space left after fitting the text.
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
        const float shift=std::max(0.f,safe.Width-9-bounds.Width*fit)*p.x;
        SolidBrush ink(color);
        g.DrawString(s.c_str(),-1,&font,RectF(safe.X+4+shift,mid+y*unit,safe.Width-8,(size+6)*unit),&fmt,&ink);
    };
    line(card.title,-22,11,Color(255,155,215,255));
    line(card.value,-6,19,Color(255,245,249,255));
    g.Restore(saved);
}
