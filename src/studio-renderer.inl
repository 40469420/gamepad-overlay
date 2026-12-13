#include "studio-shader.inl"
#include "studio-mesh.inl"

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
    float down[4]{},travel[4]{},lt{},rt{},metal{};
    bool lcd{},deep{};
};

// All gs_* calls here run on the OBS graphics thread. The worker publishes a
// matching immutable model and parameters in the same transaction as its image.
struct StudioRenderer {
    bool tried{},failed{};
    gs_effect_t *fluid{},*surface{};
    gs_texture_t *normals{},*panorama{};
    std::shared_ptr<const StudioSky> currentSky;
    gs_vertbuffer_t *mesh{};
    gs_texrender_t *front{},*back{},*supersample{};
    std::shared_ptr<const StudioModel> model;
    int grid{},styles[2]{};
    Point previous[2]{};
    double last=-1;
    void release(){
        if(mesh)gs_vertexbuffer_destroy(std::exchange(mesh,nullptr));
        if(normals)gs_texture_destroy(std::exchange(normals,nullptr));
        if(panorama)gs_texture_destroy(std::exchange(panorama,nullptr));
        currentSky.reset();
        if(supersample)gs_texrender_destroy(std::exchange(supersample,nullptr));
        if(front)gs_texrender_destroy(std::exchange(front,nullptr));
        if(back)gs_texrender_destroy(std::exchange(back,nullptr));
        if(surface)gs_effect_destroy(std::exchange(surface,nullptr));
        if(fluid)gs_effect_destroy(std::exchange(fluid,nullptr));
        model.reset();last=-1;grid=0;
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
        auto compile=[](const char *text,const char *name){
            char *errors=nullptr;
            auto *result=gs_effect_create(text,name,&errors);
            if(errors){blog(LOG_WARNING,"[gamepad-overlay] %s",errors);bfree(errors);}
            return result;
        };
        surface=compile(studioProgram,"studio.effect");
        fluid=compile(fluidProgram,"liquids.effect");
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
            if(mesh)gs_vertexbuffer_destroy(std::exchange(mesh,nullptr));
            if(normals)gs_texture_destroy(std::exchange(normals,nullptr));
            model=f.model;
            const uint8_t *map=model->normals.data();
            normals=gs_texture_create(width,height,GS_RGBA,1,&map,0);
            if(!normals)return false;
        }
        if(!mesh && f.cfg.mode==2){
            gs_render_start(true);
            for(auto &v:model->triangles){
                gs_texcoord(v.u,v.v,0);
                gs_vertex3f(v.x,v.y,v.z);
            }
            mesh=gs_render_save();
            if(!mesh)return false;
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
            set(fluid,"dynamics",rate,rate,1,1);
            set(fluid,"basin",float(styles[0]),float(styles[1]),2.f/grid,float(1./hz));
            while(gs_effect_loop(fluid,"Draw"))gs_draw_sprite(src,0,2*grid,grid);
            gs_texrender_end(back);
            std::swap(front,back);
        }
        return true;
    }
    bool draw(const StudioFrame &f,gs_texture_t *image,float alpha,float drift){
        if(!f.cfg.mode || !f.model || !init())return false;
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
        x=std::clamp(x,-1.25f,1.25f);y=std::clamp(y,-1.25f,1.25f);
        set(fx,"lens",x,y,spatial?1.f:0.f,alpha);
        set(fx,"finish",s.rough,s.reflection,s.grain,f.metal);
        set(fx,"lamp",f.light.x,f.light.y,s.strength,s.shadows);
        set(fx,"lighting",s.bounce,ps?153.5f:f.deep?167.f:174.5f,ps?120.f:87.f,ps?67.5f:f.deep?57.f:49.5f);
        sampler(fx,"panorama",panorama?panorama:normals);
        set(fx,"display",float(f.lcd),panorama?1.f:0.f);
        set(fx,"press",f.down[0],f.down[1],f.down[2],f.down[3]);
        set(fx,"travel",f.travel[0],f.travel[1],f.travel[2],f.travel[3]);
        set(fx,"triggers",f.lt,f.rt,ps?623.f:589.f,ps?193.f:196.f);
        auto color4=[&](const char *key,Color c){set(fx,key,c.GetR()/255.f,c.GetG()/255.f,c.GetB()/255.f,1);};
        color4("glow",f.accent);color4("sky",s.sky);
        set(fx,"scene",.5f/s.grid,1.f/s.grid,float(std::fmod(f.time,4096.)),spatial?.936f:1.f);
        // Resolve a 2x mesh pass only for spatial rendering. Every flat frame
        // still uses a single composite pass on the current OBS target.
        bool resolve=false;
        if(spatial && s.profile!=0){
            if(!supersample)supersample=gs_texrender_create(GS_BGRA,GS_ZS_NONE);
            if(supersample){
                gs_texrender_reset(supersample);
                resolve=gs_texrender_begin(supersample,width*2,height*2);
            }
            if(resolve){
                gs_ortho(0,width,0,height,-100,100);
                gs_matrix_identity();
                vec4 zero;vec4_zero(&zero);
                gs_clear(GS_CLEAR_COLOR,&zero,0,0);
                gs_blend_state_push();
                gs_enable_blending(false);
            }
        }
        gs_matrix_push();
        gs_matrix_translate3f(0,drift,0);
        if(!spatial){
            gs_matrix_translate3f(400+7*x,260+9*y,0);
            gs_matrix_rotaa4f(0,0,1,.06981317f*x);
            gs_matrix_translate3f(-400,-260,0);
        }
        while(gs_effect_loop(fx,"Draw")){
            if(spatial){
                gs_load_vertexbuffer(mesh);
                gs_load_indexbuffer(nullptr);
                gs_draw(GS_TRIS,0,0);
                gs_load_vertexbuffer(nullptr);
            }else gs_draw_sprite(image,0,width,height);
        }
        gs_matrix_pop();
        if(resolve){
            gs_blend_state_pop();
            gs_texrender_end(supersample);
            auto *texture=gs_texrender_get_texture(supersample);
            sampler(fx,"image",texture);
            while(gs_effect_loop(fx,"Resolve"))gs_draw_sprite(texture,0,width,height);
        }
        gs_set_cull_mode(cull);
        return true;
    }
};
