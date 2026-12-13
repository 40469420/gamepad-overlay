// Filter before starting the idle timer so ignored messages never wake the LCD.
bool visibleChat(const twitch::Message &m,const StreamOptions &opt){
    if(opt.hideCommands && !m.text.empty() && m.text.front()==L'!')return false;
    if(opt.hideBots)for(auto bot:{L"nightbot",L"streamelements",L"streamlabs",L"moobot",L"fossabot",
                                  L"wizebot",L"botrix",L"sery_bot",L"soundalerts",L"mixitupbot"})
        if(!_wcsicmp(m.login.c_str(),bot))return false;
    size_t pos=0;
    while((pos=opt.ignored.find_first_not_of(L" @,;\t",pos))!=std::wstring::npos){
        size_t end=opt.ignored.find_first_of(L" ,;\t",pos);
        auto name=opt.ignored.substr(pos,end-pos);
        if(!_wcsicmp(name.c_str(),m.login.c_str())||!_wcsicmp(name.c_str(),m.name.c_str()))return false;
        if(end==std::wstring::npos)break;
        pos=end;
    }
    return true;
}
void updateChat(Overlay &o,uint64_t now,const twitch::Chat &all,bool demo,uint64_t sample){
    auto &v=o.stream;
    const auto &opt=o.settings.stream;
    twitch::Chat feed;
    const auto &layer=o.settings.panel.layers[chat_layer];
    if(o.settings.lcd_enabled && layer.visible && layer.alpha>0){
        if(demo && now-sample>=20000){
            const char *names[]={"Alex","River","Mika"};
            const wchar_t *lines[]={L"Love this skin!",L"What a save!",L"GG everyone"};
            for(int i=0;i<3 && now-sample>=20000+3000*i;++i){
                auto m=std::make_shared<twitch::Message>();
                m->name=wide_string(names[i]);m->text=lines[i];m->id=m->name;
                m->color=i==0?L"#FFA34A":i==1?L"#82DCFF":L"#DA9FFF";
                m->time=sample+20000+3000*i;m->parts.push_back({m->text,{}});
                if(opt.mode)feed.clear();
                feed.push_back(m);
            }
        }else if(!demo && opt.enabled){
            for(auto it=all.rbegin();it!=all.rend() && feed.size()<10;++it){
                auto &m=**it;
                if(now<m.time || now-m.time>=opt.durationChat*1000ULL || !visibleChat(m,opt))continue;
                if(feed.empty() && now-m.time>=opt.idle*1000ULL)break;
                feed.insert(feed.begin(),*it);
                if(opt.mode)break;
            }
        }
    }
    const auto rev=twitch::imageRevision();
    bool change=feed.size()!=v.feed.size();
    for(size_t i=0;!change && i<feed.size();++i)
        change=feed[i]->time!=v.feed[i]->time || feed[i]->id!=v.feed[i]->id;
    if(change || (!feed.empty() && rev!=v.imageVersion)){
        if(!feed.empty() && (v.feed.empty() || feed.back()->id!=v.feed.back()->id || feed.back()->time!=v.feed.back()->time)){
            v.arrived=now;v.chatStart=o.time;
        }
        v.feed=std::move(feed);v.imageVersion=rev;
        o.screen_cache={};o.frame_dirty=true;
    }
}
Bitmap *chatEmote(StreamView &v,const std::wstring &id){
    for(auto &entry:v.icons)if(entry.first==id)return entry.second.get();
    auto bytes=twitch::emote(id);
    if(!bytes)return nullptr;
    auto stream=SHCreateMemStream(bytes->data(),UINT(bytes->size()));
    if(!stream)return nullptr;
    std::unique_ptr<Bitmap> copy;
    {
        Bitmap img(stream);
        if(img.GetLastStatus()==Ok && img.GetWidth() && img.GetHeight() && img.GetWidth()<=128 && img.GetHeight()<=128)
            copy.reset(img.Clone(0,0,int(img.GetWidth()),int(img.GetHeight()),PixelFormat32bppPARGB));
    }
    stream->Release();
    if(v.icons.size()>=48)v.icons.erase(v.icons.begin());
    v.icons.emplace_back(id,std::move(copy));return v.icons.back().second.get();
}
void chatPanel(Graphics &g,Overlay &o,RectF area){
    auto &v=o.stream;
    if(v.feed.empty())return;
    auto &opt=o.settings.stream;
    const bool ticker=opt.mode==2;
    const float size=std::min(float(opt.font),(area.Height-5)/1.31f),step=std::ceil(size*1.31f);
    const int capacity=ticker?1:std::max(1,int((area.Height-4)/step));
    const float span=area.Width-12;
    Font regular(L"Segoe UI",size,FontStyleRegular,UnitPixel),bold(L"Segoe UI",size,FontStyleBold,UnitPixel);
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetFormatFlags(StringFormatFlagsMeasureTrailingSpaces|StringFormatFlagsNoWrap);
    auto saved=g.Save();
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    const double elapsed=std::max(0.,o.time-v.chatStart);
    if(ticker){area.Y+=area.Height-step-6;area.Height=step+6;}
    SolidBrush shade(Color(BYTE(opt.shade*255/100),4,7,11));
    const auto background=area;
    area.Inflate(-5,-1);g.SetClip(area,CombineModeIntersect);
    struct Run{float x;int row;std::wstring text,id;Color color;bool name;};
    std::vector<Run> runs;
    int row=0;
    float x=0;
    auto widthOf=[&](const std::wstring &s,Font &font){
        RectF b;g.MeasureString(s.c_str(),int(s.size()),&font,PointF(),&fmt,&b);return b.Width;
    };
    for(auto it=v.feed.rbegin();it!=v.feed.rend() && row<capacity;++it){
        const auto &m=**it;
        int first=int(runs.size()),start=row;
        x=0;
        auto add=[&](std::wstring word,Color c,bool name,std::wstring id=L""){
            if(row>=capacity)return;
            auto &font=name?bold:regular;
            float w=id.empty()?widthOf(word,font):step;
            if(!ticker && x>0 && x+w>span){x=0;++row;}
            if(row>=capacity || (!x && word==L" "))return;
            if(!ticker && w>span){
                while(word.size()>1 && widthOf(word+L"\u2026",font)>span){
                    word.pop_back();if(!word.empty() && IS_HIGH_SURROGATE(word.back()))word.pop_back();
                }
                word+=L"\u2026";w=widthOf(word,font);
            }
            runs.push_back({x,row,word,id,c,name});x+=w;
        };
        unsigned rgb=0x89dbff;
        if(m.color.size()==7 && m.color[0]==L'#')rgb=unsigned(wcstoul(m.color.c_str()+1,nullptr,16));
        auto channel=[](unsigned v){return BYTE(64+(v&255)*.75f);};
        add(m.name+L": ",Color(255,channel(rgb>>16),channel(rgb>>8),channel(rgb)),true);
        for(auto &part:m.parts){
            if(row>=capacity)break;
            if(!part.emote.empty() && chatEmote(v,part.emote)){
                add(L"",Color::White,false,part.emote);continue;
            }
            for(size_t pos=0;pos<part.text.size() && row<capacity;){
                size_t end=part.text.find(L' ',pos);
                if(end==pos)++end;
                add(part.text.substr(pos,end-pos),Color(255,245,248,255),false);
                if(end==std::wstring::npos)break;
                pos=end;
            }
        }
        // Stack complete lines from the bottom. Keep each message in reading order.
        int last=std::min(capacity-1,row);
        for(size_t i=first;i<runs.size();++i)runs[i].row=start+last-runs[i].row;
        ++row;
    }
    const float band=std::min(background.Height,std::min(row,capacity)*step+5);
    g.FillRectangle(&shade,background.X,background.GetBottom()-band,background.Width,band);
    const float cycle=x+28.f;
    float shift=ticker?float(std::fmod(std::max(0.,elapsed-.55)*44,cycle)):0;
    float slide=opt.mode==0?step*std::pow(std::max(0.f,1-float(elapsed)/.22f),2.f):0;
    for(int pass=0;pass<(ticker?2:1);++pass)for(auto &r:runs){
        float px=area.X+1+r.x-shift+pass*cycle,py=area.GetBottom()-step*(1+r.row)-1+slide;
        if(px>area.GetRight())continue;
        if(!r.id.empty()){
            if(auto img=chatEmote(v,r.id))g.DrawImage(img,RectF(px,py,step-1,step-1));
        }else{
            SolidBrush ink(r.color),shadow(Color(195,0,0,0));
            Font *font=r.name?&bold:&regular;
            g.DrawString(r.text.c_str(),-1,font,PointF(px,py+1),&fmt,&shadow);
            g.DrawString(r.text.c_str(),-1,font,PointF(px,py),&fmt,&ink);
        }
    }
    g.Restore(saved);
}
