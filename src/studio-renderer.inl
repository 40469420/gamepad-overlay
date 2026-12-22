#include "studio-mesh.inl"

// File-backed effects belong to the OBS graphics context. OBS caches them
// by path, so all sources and subsequent renderer switches share the programs.
// No texture, simulation or vertex data is shared between sources.
static gs_effect_t *studioEffect(const char *name){
    char *path=obs_module_file(name);
    if(!path)return nullptr;
    char *errors=nullptr;
    auto *fx=gs_effect_create_from_file(path,&errors);
    bfree(path);
    if(errors){blog(LOG_WARNING,"[gamepad-overlay] %s",errors);bfree(errors);}
    return fx;
}
static void warmStudioEffects(){
    obs_enter_graphics();
    if(gs_get_context() && gs_get_device_type()==GS_DEVICE_DIRECT3D_11){
        // Build the two CPU meshes during shader compilation. Neither the
        // source worker nor OBS's render loop has to stop to tessellate.
        std::thread models;
        try{
            models=std::thread([]{
                try{stockModel(false);stockModel(true);}
                catch(...){/* Retry on demand if preloading failed. */}
            });
        }catch(...){/* The on-demand path also handles unavailable threads. */}
        for(auto name:{"studio.effect","fluid.effect"})
            if(auto *effect=studioEffect(name))gs_effect_destroy(effect);
        if(models.joinable())models.join();
    }
    obs_leave_graphics();
}


// A small panorama and its prefiltered copy share one texture. The local
// file is decoded on settings changes, never during frame composition.
struct StudioSky {
    std::string path;
    std::vector<BYTE> pixels;
};
std::shared_ptr<StudioSky> studioEnvironment(const std::string &path,const std::shared_ptr<StudioSky> &old){
    if(path.empty())return {};
    if(old && path==old->path)return old;
    int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path.c_str(),-1,nullptr,0);
    if(count<=0)return {};
    std::wstring name(count,L'\\0');
    MultiByteToWideChar(CP_UTF8,0,path.c_str(),-1,name.data(),count);
    Bitmap image(name.c_str());
    if(image.GetLastStatus()!=Ok || image.GetWidth()>8192 || image.GetHeight()>8192){
        blog(LOG_WARNING,"[gamepad-overlay] Cannot use reflection image, keeping studio lights.");
        return {};
    }
    auto env=std::make_shared<StudioSky>();
    env->path=path;
    env->pixels.resize(256*256*4);
    Bitmap atlas(256,256,1024,PixelFormat32bppARGB,env->pixels.data()),diffuse(24,12);
    {
        Graphics g(&diffuse);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.DrawImage(&image,0,0,24,12);
    }
    Graphics g(&atlas);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.DrawImage(&image,0,0,256,128);
    g.DrawImage(&diffuse,0,128,256,128);
    return env;
}
struct StudioWell {Point center, input;float radius{};int style{};Point focus;};
struct StudioFrame {
    std::shared_ptr<const StudioModel> model;
    std::shared_ptr<const StudioSky> skyMap;
    StudioSettings cfg;
    StudioWell wells[2];
    Point tilt, light;
    double time{};
    Color accent;
    Color edgeA,edgeB,dyeA,dyeB;
    std::array<float,3> energy{};
    float phase{};
    bool rainbow{};
    float down[4]{},travel[4]{},direction[4]{},lt{},rt{},lb{},rb{},metal{},stickL{},stickR{};
    float pressure[2]{};
    bool lcd{},deep{},originalPad{};
};

// Each renderer stays in its own graphics context. The live source uses the
// OBS graphics thread, while the editor owns an isolated offscreen context.
struct StudioRenderer {
    std::array<float,5> fittedCamera{};
    bool fitted{};
    bool tried{},failed{},resolved{};
    uint64_t resolvedSerial{};
    float cameraScale{1};
    gs_effect_t *fluid{},*surface{};
    gs_texture_t *normals{},*panorama{};
    std::shared_ptr<const StudioSky> currentSky;
    gs_vertbuffer_t *mesh{};
    gs_indexbuffer_t *indices{};
    gs_texrender_t *front{},*back{},*supersample{};
    std::shared_ptr<const StudioModel> model;
    int grid{},styles[2]{};
    Point previous[2]{};
    double last=-1;
    void release(){
        if(indices)gs_indexbuffer_destroy(std::exchange(indices,nullptr));
        if(mesh)gs_vertexbuffer_destroy(std::exchange(mesh,nullptr));
        if(normals)gs_texture_destroy(std::exchange(normals,nullptr));
        if(panorama)gs_texture_destroy(std::exchange(panorama,nullptr));
        currentSky.reset();
        if(supersample)gs_texrender_destroy(std::exchange(supersample,nullptr));
        if(front)gs_texrender_destroy(std::exchange(front,nullptr));
        if(back)gs_texrender_destroy(std::exchange(back,nullptr));
        if(surface)gs_effect_destroy(std::exchange(surface,nullptr));
        if(fluid)gs_effect_destroy(std::exchange(fluid,nullptr));
        model.reset();last=-1;grid=0;resolved=false;
    }
    bool fallback(){
        failed=true;release();
        blog(LOG_WARNING,"[gamepad-overlay] Studio unavailable, using classic rendering.");
        return false;
    }
    bool init(){
        if(tried)return !failed;
        tried=true;
        if(gs_get_device_type()!=GS_DEVICE_DIRECT3D_11)return fallback();
        surface=studioEffect("studio.effect");
        fluid=studioEffect("fluid.effect");
        front=gs_texrender_create(GS_RGBA16F,GS_ZS_NONE);
        back=gs_texrender_create(GS_RGBA16F,GS_ZS_NONE);
        return (fluid && surface && front && back) || fallback();
    }
    static void set(gs_effect_t *fx,const char *key,float x,float y,float z=0,float w=0){
        vec4 v;vec4_set(&v,x,y,z,w);
        gs_effect_set_vec4(gs_effect_get_param_by_name(fx,key),&v);
    }
    static void sampler(gs_effect_t *fx,const char *key,gs_texture_t *tex){
        gs_effect_set_texture(gs_effect_get_param_by_name(fx,key),tex);
    }
    bool prepare(const StudioFrame &f){
        if(f.skyMap!=currentSky){
            if(panorama)gs_texture_destroy(std::exchange(panorama,nullptr));
            currentSky=f.skyMap;
            if(currentSky){
                const uint8_t *pixels=currentSky->pixels.data();
                panorama=gs_texture_create(256,256,GS_BGRA,1,&pixels,0);
            }
        }
        if(f.model!=model){
            fitted=false;
            if(indices)gs_indexbuffer_destroy(std::exchange(indices,nullptr));
            if(mesh)gs_vertexbuffer_destroy(std::exchange(mesh,nullptr));
            if(normals)gs_texture_destroy(std::exchange(normals,nullptr));
            model=f.model;
            const uint8_t *map=model->normals.data();
            normals=gs_texture_create(width,height,GS_RGBA,1,&map,0);
            if(!normals)return false;
        }
        if(!mesh && f.cfg.mode==2){
            // Upload the complete body in one allocation per vertex stream.
            auto *vb=gs_vbdata_create();
            vb->num=model->vertices.size();
            vb->points=static_cast<vec3*>(bmalloc(sizeof(vec3)*vb->num));
            vb->num_tex=1;
            vb->tvarray=static_cast<gs_tvertarray*>(bzalloc(sizeof(gs_tvertarray)));
            auto *uv=static_cast<float*>(bmalloc(2*sizeof(float)*vb->num));
            vb->tvarray[0]={2,uv};
            for(size_t i=0;i<vb->num;++i){
                const auto &v=model->vertices[i];
                vec3_set(vb->points+i,v.x,v.y,v.z);
                uv[2*i]=v.u;uv[2*i+1]=v.v;
            }
            mesh=gs_vertexbuffer_create(vb,0);
            if(!mesh)return false;
            const auto count=model->indices.size();
            auto *data=bmemdup(model->indices.data(),count*sizeof(uint32_t));
            indices=gs_indexbuffer_create(GS_UNSIGNED_LONG,data,count,0);
            if(!indices)return false;
        }
        return true;
    }
    bool simulate(const StudioFrame &f){
        const auto *w=f.wells;
        auto liquid=[](int style){return style!=0 && style!=17;};
        if(!liquid(w[0].style) && !liquid(w[1].style)){last=-1;return true;}
        if(grid!=f.cfg.grid || last<0 || last>f.time || f.time-last>.25){
            grid=f.cfg.grid;
            for(auto *target:{front,back}){
                gs_texrender_reset(target);
                if(!gs_texrender_begin(target,grid*2,grid))return false;
                vec4 zero;vec4_zero(&zero);
                gs_clear(GS_CLEAR_COLOR,&zero,0,0);
                gs_texrender_end(target);
            }
            for(int j=0;j<2;j++){styles[j]=w[j].style;previous[j]=w[j].input;}
            last=f.time;
        }
        const double hz=f.cfg.profile==0?60.:120.;
        int pending=int((f.time-last)*hz+.0001);
        int steps=std::min(pending,8);
        last+=pending/hz;
        // A switch must clear only its own half of the field. Never let a
        // velocity texture from ink become a height field, or vice versa.
        bool changed[2]{};
        for(int j=0;j<2;j++)if(styles[j]!=w[j].style){
            changed[j]=true;styles[j]=w[j].style;previous[j]=w[j].input;
        }
        const bool clearOnly=steps==0 && (changed[0] || changed[1]);
        if(clearOnly)steps=1;
        for(int i=0;i<steps;i++){
            gs_texrender_reset(back);
            if(!gs_texrender_begin(back,2*grid,grid))return false;
            gs_ortho(0.f,float(2*grid),0.f,float(grid),-100.f,100.f);
            gs_matrix_identity();
            auto *src=gs_texrender_get_texture(front);
            sampler(fluid,"field",src);
            set(fluid,"resetWell",float(i==0 && changed[0]),float(i==0 && changed[1]),float(clearOnly));
            for(int j=0;j<2;j++){
                Point &p=previous[j];
                float dx=clearOnly?0:(w[j].input.x-p.x)/(steps-i);
                float dy=clearOnly?0:(w[j].input.y-p.y)/(steps-i);
                p.x+=dx;p.y+=dy;
                set(fluid,j?"driveR":"driveL",p.x,p.y,dx,dy);
            }
            float rate=std::min(1.17f,float(grid*1.4/hz));
            set(fluid,"dynamics",rate,rate,f.cfg.impulse,f.cfg.damping);
            float gravity=f.cfg.mode==2?f.cfg.gravity:0.f;
            set(fluid,"slope",(f.tilt.x+f.cfg.yaw)*gravity,(f.tilt.y+f.cfg.pitch)*gravity,0.f);
            set(fluid,"basin",float(styles[0]),float(styles[1]),2.f/grid,float(1./hz));
            while(gs_effect_loop(fluid,"Draw"))gs_draw_sprite(src,0,2*grid,grid);
            gs_texrender_end(back);
            std::swap(front,back);
        }
        return true;
    }
    // Fit the front and back extremes before user zoom. The visible stock
    // silhouette is narrower than the corners of the rectangular texture.
    float fit(const StudioSettings &s,float yaw,float pitch)const{
        const float cx=std::cos(yaw),sx=std::sin(yaw),cy=std::cos(pitch),sy=std::sin(pitch);
        const float cr=std::cos(s.roll),sr=std::sin(s.roll);
        float scale=.936f;
        for(auto p:model->outline)for(float z:{0.f,-102.f}){
            const float x=p.x*cx+z*sx,z1=z*cx-p.x*sx;
            const float y=p.y*cy+z1*sy,w=1.f-(z1*cy-p.y*sy)*s.perspective;
            const float nx=std::abs(x*cr-y*sr)/391.f,ny=std::abs(y*cr+x*sr)/251.f;
            scale=std::min(scale,w/std::max(.1f,std::max(nx,ny)));
        }
        return scale*s.zoom;
    }
    void present(float alpha,float drift){
        auto *texture=gs_texrender_get_texture(supersample);
        sampler(surface,"image",texture);
        set(surface,"lens",0,0,0,alpha);
        gs_matrix_push();
        gs_matrix_translate3f(0,drift,0);
        while(gs_effect_loop(surface,"Resolve"))gs_draw_sprite(texture,0,width,height);
        gs_matrix_pop();
    }
    bool draw(const StudioFrame &f,gs_texture_t *image,float alpha,float drift,uint64_t serial,gs_texture_t *game=nullptr){
        if(!f.cfg.mode || !f.model || !init())return false;
        // Program and preview can draw the same completed image repeatedly.
        // Reuse the offscreen mesh only until the worker publishes a change.
        if(resolved && serial==resolvedSerial){present(alpha,drift);return true;}
        resolved=false;
        if(!prepare(f))return fallback();
        auto cull=gs_get_cull_mode();
        gs_set_cull_mode(GS_NEITHER);
        gs_blend_state_push();
        gs_enable_blending(false);
        bool ok=simulate(f);
        gs_blend_state_pop();
        if(!ok){gs_set_cull_mode(cull);return fallback();}
        auto *fx=surface;
        auto &s=f.cfg;
        bool ps=model->ps,spatial=s.mode==2;
        sampler(fx,"image",image);
        sampler(fx,"geometry",normals);
        sampler(fx,"field",last>=0?gs_texrender_get_texture(front):normals);
        for(int j=0;j<2;j++){
            auto &w=f.wells[j];
            set(fx,j?"wellR":"wellL",w.center.x,w.center.y,w.radius,float(w.style));
            set(fx,j?"inputR":"inputL",w.input.x,w.input.y,w.focus.x,w.focus.y);
        }
        float x=f.tilt.x+(spatial?s.yaw:0),y=f.tilt.y+(spatial?s.pitch:0);
        x=std::clamp(x,spatial?-3.6f:-1.25f,spatial?3.6f:1.25f);
        y=std::clamp(y,spatial?-2.8f:-1.25f,spatial?2.8f:1.25f);
        set(fx,"camera",std::cos(s.roll),std::sin(s.roll),s.perspective);
        set(fx,"finish",s.rough,s.reflection,s.grain,f.metal);
        set(fx,"coating",spatial?s.shellFinish:0,spatial?s.gripFinish:0,spatial?s.keyFinish:0,spatial?s.screenFinish:0);
        set(fx,"glassDepth",spatial?s.glass:0.f,spatial?s.recess:0.f,0.f);
        float cs=std::cos(s.azimuth),sn=std::sin(s.azimuth);
        const float lx=cs*f.light.x-sn*f.light.y,ly=sn*f.light.x+cs*f.light.y;
        set(fx,"lamp",lx,ly,s.strength,s.shadows);
        // Compose the light and environment rotations once per frame.
        const float a=s.rotation*6.2831853f;
        const float u=lx*std::cos(a)+ly*std::sin(a),v=ly*std::cos(a)-lx*std::sin(a);
        set(fx,"studioAxes",u,v,-v,u);
        const float yaw=spatial?x*.22f:0.f,pitch=spatial?y*.22f:0.f;
        set(fx,"rotationCS",std::cos(yaw),std::cos(pitch),std::sin(yaw),std::sin(pitch));
        set(fx,"rig",std::tan(s.elevation),s.softness,s.rotation,std::cos(s.elevation));
        set(fx,"directions",f.direction[0],f.direction[1],f.direction[2],f.direction[3]);
        set(fx,"switches",f.lb,f.rb,f.stickL,f.stickR);
        set(fx,"lighting",s.bounce,ps?153.5f:f.deep?167.f:174.5f,ps?120.f:87.f,ps?67.5f:f.deep?57.f:49.5f);
        sampler(fx,"panorama",panorama?panorama:normals);
        set(fx,"display",float(f.lcd),panorama?1.f:0.f,float(f.originalPad));
        set(fx,"press",f.down[0],f.down[1],f.down[2],f.down[3]);
        set(fx,"travel",f.travel[0],f.travel[1],f.travel[2],f.travel[3]);
        auto *caps=model->caps;
        set(fx,"capAB",caps[0].x,caps[0].y,caps[1].x,caps[1].y);
        set(fx,"capXY",caps[2].x,caps[2].y,caps[3].x,caps[3].y);
        set(fx,"assembly",spatial?s.explode:0.f,spatial?s.caps:0.f,spatial?float(s.environment):0.f);
        set(fx,"triggers",f.lt,f.rt,ps?623.f:589.f,ps?27.5f:26.5f);
        set(fx,"pressure",f.pressure[0],f.pressure[1],ps?186.f:223.f,ps?614.f:573.f);
        auto color4=[&](const char *key,Color c){set(fx,key,c.GetR()/255.f,c.GetG()/255.f,c.GetB()/255.f,1);};
        color4("glow",f.accent);color4("sky",s.sky);
        sampler(fx,"gameFeed",game?game:normals);
        set(fx,"detail",s.prints,s.scratches,s.flakes,s.rubber);
        set(fx,"optics",game?s.live:0,s.spill,float(f.rainbow),f.phase);
        set(fx,"powerRGB",f.energy[0],f.energy[1],f.energy[2]);
        color4("edgeA",f.edgeA);color4("edgeB",f.edgeB);
        color4("dyeA",f.dyeA);color4("dyeB",f.dyeB);
        const std::array<float,5> pose{yaw,pitch,s.roll,s.perspective,s.zoom};
        if(!spatial){cameraScale=1.f;fitted=false;}
        else if(!fitted || pose!=fittedCamera){
            cameraScale=fit(s,yaw,pitch);fittedCamera=pose;fitted=true;
        }
        set(fx,"scene",.5f/s.grid,1.f/s.grid,float(std::fmod(f.time,4096.)),cameraScale);
        // Isolate the depth attachment from the OBS scene at every profile,
        // including the native-size Performance pass.
        if(spatial){
            if(!supersample)supersample=gs_texrender_create(GS_BGRA,GS_Z16);
            if(!supersample){gs_set_cull_mode(cull);return fallback();}
            gs_texrender_reset(supersample);
            const int scale=s.profile==0?2:s.profile==1?3:4;
            if(!gs_texrender_begin(supersample,width*scale/2,height*scale/2)){
                gs_set_cull_mode(cull);return fallback();
            }
            vec4 zero;vec4_zero(&zero);
            gs_clear(GS_CLEAR_COLOR|GS_CLEAR_DEPTH,&zero,1.f,0);
            gs_enable_depth_test(true);
            gs_depth_function(GS_LESS);
            gs_blend_state_push();
            // Preserve premultiplied coverage through the downsample.
            gs_enable_blending(true);
            gs_blend_function_separate(GS_BLEND_SRCALPHA,GS_BLEND_INVSRCALPHA,
                                       GS_BLEND_ONE,GS_BLEND_INVSRCALPHA);
        }
        set(fx,"lens",x,y,spatial?1.f:0.f,spatial?1.f:alpha);
        gs_matrix_push();
        if(!spatial){
            gs_matrix_translate3f(400+7*x,260+9*y+drift,0);
            gs_matrix_rotaa4f(0,0,1,.06981317f*x);
            gs_matrix_translate3f(-400,-260,0);
        }
        while(gs_effect_loop(fx,"Draw")){
            if(spatial){
                gs_load_vertexbuffer(mesh);
                gs_load_indexbuffer(indices);
                gs_draw(GS_TRIS,0,uint32_t(model->indices.size()));
                gs_load_indexbuffer(nullptr);
                gs_load_vertexbuffer(nullptr);
            }else gs_draw_sprite(image,0,width,height);
        }
        gs_matrix_pop();
        if(spatial){
            gs_enable_depth_test(false);
            gs_blend_state_pop();
            gs_texrender_end(supersample);
            resolved=true;
            resolvedSerial=serial;
            present(alpha,drift);
        }
        gs_set_cull_mode(cull);
        return true;
    }
};
