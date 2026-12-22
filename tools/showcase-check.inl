// Run on the isolated D3D preview. --showcase additionally saves BGRA frames
// in the working directory, using simulated controller and event data.
void showcaseCheck(bool save){
    check(!strcmp(customizer::presetAssets[2].key,"lcd_gif") &&
          !strcmp(customizer::presetAssets[10].key,"studio_emblem"),"stable portable media slots");
    {
        customizer::Data legacy(obs_data_create(),obs_data_release);
        for(int i=0;i<8;i++)obs_data_set_int(legacy.get(),lcd_key(i,"order").c_str(),7-i);
        auto order=panel_order(legacy.get());
        check(order[0]==7 && order[7]==0 && order[8]==8,"existing layer order");
    }
    auto &dev=pads110::devices[0];
    customizer::StudioPreview preview;
    check(preview.ready(),"showcase graphics");
    for(int ps:{1,0}){
        dev.ps=ps;dev.pad={};
        auto source=std::make_unique<Overlay>();
        auto &o=*source;
        o.previewOnly=o.studioPreview=o.thumbnailOnly=true;
        auto data=customizer::copy();auto *v=data.get();
        auto num=[&](const char *k,int n){obs_data_set_int(v,k,n);};
        auto flag=[&](const char *k,bool b){obs_data_set_bool(v,k,b);};
        num("slot",dev.key);num("layout",ps);num("studio_mode",2);num("studio_profile",1);
        num("left_void",pond);num("right_void",pond);
        num("finish",1);num("lcd_mode",stack_mode);num("lcd_transition",0);
        flag("lcd_enabled",true);flag("panel_boot",false);flag("input_time",false);
        flag("tw_on",true);flag("tw_engrave",true);flag("tw_alerts",false);
        num("tw_duration",4);num("studio_caps",65);num("studio_direction",85);
        obs_data_set_string(v,"studio_engrave","I <3 Machixo");
        for(int i=0;i<lcd_count;i++)flag(lcd_key(i,"on").c_str(),i==aquarium_layer);
        auto apply=[&](){
            update(&o,v);o.studioReady=true;o.stream.next=~uint64_t(0);
            advance_overlay(o,1.f/60);
        };
        auto frame=[&](const char *label){
            paint_frame(o);check(preview.draw(o,true),label);
            if(save){
                std::string path=std::string(ps?"ps-":"xb-")+label+".bgra";
                FILE *out=nullptr;fopen_s(&out,path.c_str(),"wb");
                check(out && fwrite(preview.image.data(),4,width*height,out)==width*height,"write preview");
                fclose(out);
            }
        };
        apply();
        check(o.settings.panel.uses(stack_mode,aquarium_id),"aquarium layer");
        check(aquariumCrossing(o),"centered aquarium spans the wells");
        auto &layer=o.settings.panel.layers[aquarium_layer];
        layer.alpha=.5f;check(!aquariumCrossing(o),"respect layer opacity");layer.alpha=1;
        auto neutral=snapshotStudio(o);
        o.pad.sThumbLX=23000;
        check(snapshotStudio(o).cfg.azimuth>neutral.cfg.azimuth+.3f,"stick light direction");
        o.pad={};
        twitch::Snapshot events;
        frame("engraving");
        auto base=preview.image;
        num("studio_environment",2);num("studio_explode",70);num("studio_yaw",-23);num("studio_pitch",-17);num("studio_zoom",89);
        apply();frame("assembly");
        check(base!=preview.image,"assembled view changed");
        num("studio_environment",0);num("studio_explode",0);num("studio_yaw",0);num("studio_pitch",0);num("studio_zoom",100);
        num("living_water",1);num("living_weather",2);num("living_accumulation",100);
        apply();
        for(int i=0;i<180;i++){o.time+=1./30;advanceLiving(o,{},1.f/30);}
        frame("snow");
        o.pad.wButtons=XINPUT_GAMEPAD_A;advanceLiving(o,{},.016f);
        check(std::any_of(o.living.deposits.begin(),o.living.deposits.end(),[](auto &p){return p.loose;}),"dislodge snow");
        o.pad={};
        num("living_weather",1);num("living_water",2);num("studio_environment",3);
        apply();
        for(int i=0;i<120;i++){o.time+=1./30;advanceLiving(o,{},1.f/30);}
        check(std::any_of(o.living.deposits.begin(),o.living.deposits.end(),[](auto &p){return p.vy>0;}),"running rain");
        frame("rain");
        num("living_weather",0);num("living_water",0);num("studio_environment",0);
        num("left_void",0);num("right_void",0);
        flag("music_equalizer",true);flag("lcd_enabled",false);apply();
        check(o.fx.environment.size()>1000 && o.settings.living.equalizer,"equalizer mask without LCD");
        frame("quiet");base=preview.image;
        for(int i=0;i<16;i++)o.lightingSpectrum.bars[i]=.45f+.3f*std::sin(i*1.6f);
        frame("music");check(base!=preview.image,"equalizer output");
        events.subscriber=L"Alice";events.subAt=12000;
        advanceStream(o,13000,events);check(o.stream.engraving==L"Alice","subscriber engraving");
        frame("subscriber");advanceStream(o,16001,events);
        check(o.stream.engraving.empty() && o.engraving==L"I <3 Machixo","restore engraving");
        flag("input_heat",true);flag("heat_session",true);apply();
        XINPUT_GAMEPAD tap{};tap.wButtons=XINPUT_GAMEPAD_A;
        behavior(o,tap,.016f);o.pad=tap;
        auto heat=o.heat[12];behavior(o,tap,.016f);behavior(o,{},.016f);
        check(heat>0 && heat==o.heat[12],"session counts presses, not held frames");
        o.pad={};behavior(o,tap,.016f);check(o.heat[12]>heat,"repeat tap adds heat");
        auto shared=customizer::shareablePreset(v);
        check(!obs_data_has_user_value(shared.get(),"studio_engrave"),"engraving omitted from share");
    }
    dev.pad={};dev.ps=false;
    puts("Showcase checks passed on both layouts");
}
