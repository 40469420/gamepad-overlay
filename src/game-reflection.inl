// Owned by the live source, never the editor's separate graphics device.
// Sample only an input OBS is already showing. No source activation, CPU
// readback, disk capture or extra rendering for a second view of this frame.
struct GameReflection {
    gs_texrender_t *target{};
    std::string id;
    uint64_t stamp{},sceneStamp{};
    bool valid{};
    inline static thread_local bool sampling{};
    void release(){
        if(target)gs_texrender_destroy(std::exchange(target,nullptr));
        id.clear();stamp=sceneStamp=0;valid=false;
    }
    bool update(const StudioSettings &s,bool newScene){
        if(!s.mode || s.reflectionSource.empty() || !s.live){
            const bool changed=valid;
            if(target || !id.empty())release();
            return changed;
        }
        const uint64_t now=obs_get_video_frame_time();
        // Align updates to incoming mesh frames. Otherwise a late CPU paint
        // can put the two 30 Hz clocks on opposite ticks of a 60 Hz canvas.
        // A stationary controller still needs live reflections.
        const int fps=std::min(s.frameLimit?s.frameLimit:60,s.profile==0?15:30);
        const uint64_t interval=1000000000ull/fps;
        if(newScene)sceneStamp=now;
        if(id==s.reflectionSource && stamp && now>=stamp){
            if(now-stamp+1000000<interval)return false;
            if(!newScene && now>=sceneStamp && now-sceneStamp<interval+2000000)return false;
        }
        id=s.reflectionSource;stamp=now;
        const bool wasValid=std::exchange(valid,false);
        std::unique_ptr<obs_source_t,decltype(&obs_source_release)> src(obs_get_source_by_uuid(id.c_str()),obs_source_release);
        if(!reflectionCandidate(src.get()) || !obs_source_showing(src.get()) || !obs_source_enabled(src.get()))
            return wasValid;
        // Game Capture may synchronize a shared GPU surface on every render.
        // Treat the selection as a visibility gate only. Once the smaller
        // target is bound, the previous canvas is safe to sample as a texture.
        const bool backdrop=!strcmp(obs_source_get_unversioned_id(src.get()),"game_capture");
        auto *canvas=backdrop?gs_get_render_target():nullptr;
        if(backdrop && !canvas)return wasValid;
        const auto space=gs_get_color_space();
        const auto w=backdrop?gs_texture_get_width(canvas):obs_source_get_width(src.get());
        const auto h=backdrop?gs_texture_get_height(canvas):obs_source_get_height(src.get());
        if(!w || !h)return wasValid;
        if(!target)target=gs_texrender_create(GS_BGRA,GS_ZS_NONE);
        if(!target)return wasValid;
        gs_texrender_reset(target);
        if(!gs_texrender_begin(target,256,144))return wasValid;
        gs_ortho(0,float(w),0,float(h),-100,100);
        gs_matrix_identity();
        vec4 black;vec4_zero(&black);
        gs_clear(GS_CLEAR_COLOR,&black,0,0);
        gs_blend_state_push();gs_reset_blend_state();
        if(backdrop){
            auto *effect=obs_get_base_effect(OBS_EFFECT_DEFAULT);
            const bool srgb=gs_framebuffer_srgb_enabled();
            gs_enable_framebuffer_srgb(true);
            gs_enable_blending(false);
            gs_effect_set_texture_srgb(gs_effect_get_param_by_name(effect,"image"),canvas);
            while(gs_effect_loop(effect,space==GS_CS_709_EXTENDED?"DrawTonemap":"Draw"))
                gs_draw_sprite(canvas,0,w,h);
            gs_enable_framebuffer_srgb(srgb);
        }else{
            sampling=true;
            obs_source_video_render(src.get());
            sampling=false;
        }
        gs_blend_state_pop();
        gs_texrender_end(target);
        valid=true;
        return true;
    }
};
