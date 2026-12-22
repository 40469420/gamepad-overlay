// Map a click through the camera used for the displayed frame. Intersect the
// ray with the face plane so the original controller hit regions still work.
struct PreviewCamera {
    float yaw{},pitch{},roll{},scale{1},perspective{};
    Point offset{};
    Point face(float u,float v)const{
        float dx=u-400-offset.x,dy=v-260-offset.y;
        float x=(dx*std::cos(roll)+dy*std::sin(roll))/(scale*std::cos(yaw));
        float y=((-dx*std::sin(roll)+dy*std::cos(roll))/scale+x*std::sin(yaw)*std::sin(pitch))/std::cos(pitch);
        float w=std::max(.01f,1-perspective*(x*std::sin(yaw)*std::cos(pitch)+y*std::sin(pitch)));
        return {400+x/w,260+y/w};
    }
};

// Keep preview readback off the OBS render thread. All resources, including
// the D3D context, belong to the Customizer's preview worker.
struct StudioPreview {
    graphics_t *context{};
    StudioRenderer renderer;
    PreviewCamera camera;
    gs_texture_t *texture{};
    gs_texrender_t *target{};
    gs_stagesurf_t *stage{};
    uint64_t serial{};
    bool unavailable{};
    std::vector<BYTE> image;

    void release(){
        if(!context)return;
        renderer.release();
        if(stage)gs_stagesurface_destroy(stage);
        if(target)gs_texrender_destroy(target);
        if(texture)gs_texture_destroy(texture);
        gs_leave_context();
        gs_destroy(context);
        context=nullptr;texture=nullptr;stage=nullptr;target=nullptr;
        renderer={};
    }
    ~StudioPreview(){release();}
    bool disable(){
        unavailable=true;
        release();
        return false;
    }
    bool ready(){
        if(unavailable)return false;
        if(context)return true;
        graphics_t *device=nullptr;
        if(gs_create(&device,"libobs-d3d11.dll",0)!=0)return disable();
        context=device;
        gs_enter_context(context);
        if(!renderer.init())return disable();
        texture=gs_texture_create(width,height,GS_BGRA,1,nullptr,GS_DYNAMIC);
        target=gs_texrender_create(GS_BGRA,GS_ZS_NONE);
        stage=gs_stagesurface_create(width,height,GS_BGRA);
        return (texture && target && stage) || disable();
    }
    bool draw(const Overlay &o,bool upload,gs_texture_t *sample=nullptr){
        if(upload)gs_texture_set_image(texture,o.pixels.data(),width*4,false);
        gs_texrender_reset(target);
        if(!gs_texrender_begin(target,width,height))return disable();
        gs_ortho(0,width,0,height,-100,100);
        gs_matrix_identity();
        gs_enable_depth_test(false);
        vec4 clear;vec4_zero(&clear);
        gs_clear(GS_CLEAR_COLOR,&clear,0,0);
        gs_enable_blending(true);
        gs_blend_function_separate(GS_BLEND_SRCALPHA,GS_BLEND_INVSRCALPHA,GS_BLEND_ONE,GS_BLEND_INVSRCALPHA);
        auto frame=snapshotStudio(o);
        const bool rendered=renderer.draw(frame,texture,1,0,++serial,sample);
        gs_texrender_end(target);
        if(!rendered)return disable();
        const auto &cfg=frame.cfg;
        if(cfg.mode==2){
            camera={std::clamp(frame.tilt.x+cfg.yaw,-3.6f,3.6f)*.22f,
                    std::clamp(frame.tilt.y+cfg.pitch,-2.8f,2.8f)*.22f,
                    cfg.roll,renderer.cameraScale,cfg.perspective};
        }else{
            float x=std::clamp(frame.tilt.x,-1.25f,1.25f),y=std::clamp(frame.tilt.y,-1.25f,1.25f);
            camera={0,0,.06981317f*x,1,0,{7*x,9*y}};
        }
        image.resize(width*height*4);
        gs_stage_texture(stage,gs_texrender_get_texture(target));
        uint8_t *src=nullptr;
        uint32_t stride=0;
        if(!gs_stagesurface_map(stage,&src,&stride))return disable();
        for(int y=0;y<height;++y)std::memcpy(image.data()+y*width*4,src+y*stride,width*4);
        gs_stagesurface_unmap(stage);
        return true;
    }
};
