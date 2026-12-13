// The two basins share a half-float atlas. The simulation runs at a fixed
// timestep, independently of presentation. Neumann boundary at the rim.
static const char fluidProgram[]=R"studio(
uniform float4x4 ViewProj;
uniform texture2d field;
uniform float4 driveL;
uniform float4 driveR;
uniform float4 basin;
uniform float4 dynamics;
uniform float4 resetWell;
sampler_state bilinear{
    Filter = Linear;
    AddressU = Clamp;
    AddressV = Clamp;
};
struct Vert{float4 pos:POSITION;float2 uv:TEXCOORD0;};
Vert VS(Vert v){v.pos=mul(float4(v.pos.xyz,1.0),ViewProj);return v;}
float4 neighbor(float2 p,float2 uv,float2 ds,float4 rest){
    float2 q=p+ds;
    if(dot(q,q)>1.0)return rest;
    return field.Sample(bilinear,uv+ds*float2(0.25,0.5));
}
// Ink stores planar velocity in RG and two suspended pigments in BA.
// Keep all backtraces inside this half of the atlas, even at full deflection.
float4 inkSample(float2 p,float side){
    float2 q=p/max(1.0,length(p)/(1.0-basin.z*0.5));
    return field.Sample(bilinear,float2(0.25+0.5*side,0.5)+q*float2(0.25,0.5));
}
float4 moveInk(float2 p,float side,float4 drive,float4 c,float4 l,float4 r,float4 u,float4 d){
    float dt=basin.w;
    float frames=dt*60.0;
    float2 velocity=inkSample(p-c.xy*dt,side).xy*pow(0.983,frames);
    float2 dx=float2(basin.z,0.0);
    float2 dy=dx.yx;
    // Dampen compression while retaining rotational motion in the wake.
    float2 crossDiff=inkSample(p+dx+dy,side).xy+inkSample(p-dx-dy,side).xy
                    -inkSample(p+dx-dy,side).xy-inkSample(p-dx+dy,side).xy;
    float2 divGrad=float2(l.x+r.x-2.0*c.x,u.y+d.y-2.0*c.y)+0.25*crossDiff.yx;
    velocity+=divGrad*(0.18*frames);
    float speed=length(drive.zw)/dt;
    float2 dir=drive.zw/max(0.000001,length(drive.zw));
    float2 normal=float2(-dir.y,dir.x);
    float2 offset=26.0*(p-drive.xy*0.846);
    float distanceSq=dot(offset,offset);
    float force=speed>0.12?min(speed,7.0):0.0;
    float2 rotated=float2(-offset.y,offset.x);
    float spin=clamp(-dot(offset,normal)*0.17,-0.7,0.7);
    float2 push=(1.75*dir+rotated*spin)*exp(-distanceSq/22.0);
    float2 a=offset+dir*3.8+normal*3.1;
    float2 b=offset+dir*3.8-normal*3.1;
    push+=0.43*(float2(-a.y,a.x)*exp(-dot(a,a)/16.0)-float2(-b.y,b.x)*exp(-dot(b,b)/16.0));
    velocity=clamp(velocity+push*(force*frames/26.0),-1.73,1.73);
    float2 wall=p/max(length(p),0.001);
    velocity-=wall*max(0.0,dot(velocity,wall))*smoothstep(0.89,0.99,length(p));
    float added=0.065*force*frames*exp(-distanceSq/7.7);
    float ink=inkSample(p-velocity*dt,side).b*pow(0.982,frames)+added;
    float mist=inkSample(p-velocity*dt*0.72+float2(0.0,0.00173*frames),side).a*pow(0.989,frames)+added*0.42;
    return float4(velocity,min(ink,2.4),min(mist,2.0));
}
float4 PS(Vert v):TARGET{
    float2 uv=v.uv;
    float side=step(0.5,uv.x);
    float2 p=uv*float2(4.0,2.0)-float2(1.0+2.0*side,1.0);
    if(dot(p,p)>1.0)return float4(0.0,0.0,0.0,0.0);
    float4 drive=lerp(driveL,driveR,side);
    float style=lerp(basin.x,basin.y,side);
    if(style==0.0 || style==17.0 || lerp(resetWell.x,resetWell.y,side)>0.5)
        return float4(0.0,0.0,0.0,0.0);
    if(resetWell.z>0.5)return field.Sample(bilinear,uv);
    float rate=lerp(dynamics.x,dynamics.y,side);
    float drag=lerp(dynamics.z,dynamics.w,side);
    float2 dx=float2(basin.z,0.0);
    float2 dy=dx.yx;
    float4 c=field.Sample(bilinear,uv);
    float4 l=neighbor(p,uv,-dx,c);
    float4 r=neighbor(p,uv,dx,c);
    float4 u=neighbor(p,uv,-dy,c);
    float4 d=neighbor(p,uv,dy,c);
    if(style==4.0)return moveInk(p,side,drive,c,l,r,u,d);
    float4 lap=l+r+u+d-4.0*c;
    // Damped gravity waves plus the discrete biharmonic surface tension force.
    float diagonal=neighbor(p,uv,dx+dy,c).r+neighbor(p,uv,dx-dy,c).r+
                   neighbor(p,uv,dy-dx,c).r+neighbor(p,uv,-dx-dy,c).r;
    float farH=neighbor(p,uv,dx*2.0,c).r+neighbor(p,uv,-dx*2.0,c).r+
               neighbor(p,uv,dy*2.0,c).r+neighbor(p,uv,-dy*2.0,c).r;
    float curvature=farH+2.0*diagonal-8.0*lap.r-12.0*c.r;
    float2 delta=p-drive.xy*0.88;
    float pressure=exp(-dot(delta,delta)*67.0);
    float2 vel=clamp(drive.zw,-0.11,0.11);
    float visc=style==16.0?0.955:0.985;
    float impulse=pressure*dot(delta,vel)*6.0;
    float velocity=c.g*pow(visc,rate/drag)+rate*(0.157*lap.r-0.004*curvature)+impulse;
    float h=clamp((c.r+velocity*rate)*0.999,-0.65,0.65);
    return float4(h,velocity,0.0,0.0);
}
technique Draw{pass{vertex_shader=VS(v);pixel_shader=PS(v);}}
)studio";

static const char studioProgram[]=R"studio(
uniform float4x4 ViewProj;
uniform texture2d image;
uniform texture2d geometry;
uniform texture2d panorama;
uniform texture2d field;
uniform float4 lens;
uniform float4 wellL;
uniform float4 wellR;
uniform float4 finish;
uniform float4 lamp;
uniform float4 lighting;
uniform float4 press;
uniform float4 triggers;
uniform float4 glow;
uniform float4 travel;
uniform float4 display;
uniform float4 scene;
uniform float4 sky;
uniform float4 inputL;
uniform float4 inputR;
sampler_state linearSampler{
    Filter = Linear;
    AddressU = Clamp;
    AddressV = Clamp;
};
struct Vert{float4 pos:POSITION;float2 uv:TEXCOORD0;};
struct OutV{float4 pos:POSITION;float2 uv:TEXCOORD0;float2 region:TEXCOORD1;};
OutV VS(Vert v){
    OutV o;
    float3 p=v.pos.xyz;
    float part=floor((p.z+96.0)/256.0);
    float z=p.z-part*256.0;
    float2 xy=p.xy-float2(400.0,260.0);
    float depth=part==2.0?travel.x:part==3.0?travel.y:part==4.0?travel.z:part==5.0?travel.w:0.0;
    z-=depth*7.0;
    xy.y+=depth*1.3;
    if(part==6.0 || part==7.0){
        float pull=(part==6.0?triggers.x:triggers.y)*saturate((80.0-p.y)/19.0)*saturate((abs(xy.x)-74.0)/45.0);
        z-=pull*8.0;
        xy.y+=pull*3.0;
    }
    float2 angles=lens.xy*0.22*lens.z;
    float2 cs=cos(angles),sn=sin(angles);
    float x=xy.x*cs.x+z*sn.x;
    float z1=z*cs.x-xy.x*sn.x;
    float y=xy.y*cs.y+z1*sn.y;
    float z2=z1*cs.y-xy.y*sn.y;
    float scale=1450.0/(1450.0-z2);
    float2 pos=float2(x,y)*scale*scene.w+float2(400.0,260.0);
    o.pos=mul(float4(pos,0.0,1.0),ViewProj);
    o.uv=v.uv;
    o.region=float2(part,z);
    return o;
}
float band(float x,float w){
    float a=saturate(1.0-abs(x)/w);
    return a*a*(3.0-2.0*a);
}
float3 studio(float3 n,float rough){
    float3 ray=reflect(float3(0.0,0.0,-1.0),n);
    float2 q=float2(dot(ray.xy,lamp.xy),dot(ray.xy,float2(-lamp.y,lamp.x)));
    if(display.y>0.5){
        float2 uv=float2(0.5+atan2(q.x,ray.z)*0.15915494,0.25-asin(clamp(q.y,-1.0,1.0))*0.15915494);
        uv.y=clamp(uv.y,0.015,0.485);
        float3 sharp=panorama.Sample(linearSampler,uv).rgb;
        float3 soft=panorama.Sample(linearSampler,uv+float2(0.0,0.5)).rgb;
        return sky.rgb*lerp(sharp,soft,rough)*1.15;
    }
    float key=band(q.x-0.55,0.13+rough*0.65)*band(q.y,1.12);
    float rim=band(q.y+0.62,0.07+rough*0.41)*band(q.x,1.0);
    float fill=band(q.x+0.82,0.12+rough*0.37);
    return sky.rgb*(key+0.35*fill)+float3(0.65,0.78,1.0)*rim*0.55;
}
// Keep the same spatial frequencies, palette and stick focus as paintField.
// Displace the film with the simulated wake instead of coloring the water shader.
float3 aurora(float2 p,float2 focus,float t){
    float2 delta=p-focus*0.79;
    float light=1.0/(1.0+9.0*dot(delta,delta));
    float h=p.y+0.17+0.26*sin(p.x*4.0+t)+0.17*sin(p.x*7.0-t*0.48)+0.35*light;
    float rays=0.78+0.15*sin(45.0*p.x+t)+0.07*sin(93.0*p.x-t);
    float curtain=rays/(1.0+h*h*(h>0.0?230.0:8.0));
    float purple=1.0/(1.0+19.0*(h+0.46)*(h+0.46));
    float3 color=float3(5.0+purple*82.0,9.0+curtain*232.0,27.0+purple*151.0+curtain*118.0)/255.0;
    float2 cell=(p+1.0)*16.0;
    float star=frac(sin(dot(floor(cell),float2(31.72,75.9)))*1271.39);
    color+=step(0.97,star)*band(length(frac(cell)-0.5),0.29)*(0.47+0.24*sin(t*2.0+star*280.0));
    return saturate(color);
}
float3 liquid(float2 p,float side,float style){
    float4 stick=lerp(inputL,inputR,side);
    float2 focus=lerp(stick.zw,stick.xy,0.22);
    float clock=scene.z+side*3.17;
    if(style==17.0)return aurora(p,focus,clock);
    float2 t=scene.xy;
    // Leave a full sample of padding for derivatives, including the 40px grid.
    float2 uv=float2(0.25+side*0.5,0.5)+p*(float2(0.25,0.5)-t*1.5);
    float4 state=field.Sample(linearSampler,uv);
    // Match the Classic ink transfer curve. No water caustics or surface
    // reflections in this volume. Unstirred pigment settles to RGB 7, 8, 11.
    if(style==4.0){
        float2 dx=float2(t.x,0.0),dy=float2(0.0,t.y);
        float edge=field.Sample(linearSampler,uv-dx).b-field.Sample(linearSampler,uv+dx).b
                  +field.Sample(linearSampler,uv-dy).b-field.Sample(linearSampler,uv+dy).b;
        float opacity=1.0-exp(-1.8*state.b);
        float light=saturate(1.0-0.55*length(p+float2(0.32,0.42)));
        float scatter=opacity*(0.55+0.45*light)*(0.86+0.14*clamp(edge*2.0,-1.0,1.0));
        float3 ink=float3(7.0,8.0,11.0)+float3(96.0,145.0,196.0)*scatter;
        ink+=float3(57.0,34.0,0.0)*scatter*scatter+float3(23.0,0.0,44.0)*(1.0-opacity)*state.a;
        return saturate(ink/255.0);
    }
    float2 grad=float2(field.Sample(linearSampler,uv+float2(t.x,0.0)).r-field.Sample(linearSampler,uv-float2(t.x,0.0)).r,
        field.Sample(linearSampler,uv+float2(0.0,t.y)).r-field.Sample(linearSampler,uv-float2(0.0,t.y)).r);
    if(style==1.0){
        float2 slope=-grad*7.8;
        float2 reflection=p*float2(0.42,0.55)+slope+float2(0.24,0.48);
        float soft=exp(-dot(reflection*reflection,float2(4.0,45.0)));
        float agitation=saturate(length(slope)*2.5);
        float value=2.0+3.0*max(0.0,-p.y)+8.0*agitation+soft*(16.0+91.0*agitation);
        return saturate(value*float3(0.56,1.16,1.09)/255.0);
    }
    float2 delta=p-focus*0.79;
    float light=1.0/(1.0+9.0*dot(delta,delta));
    float2 q=p+clamp(grad*0.48,-0.06,0.06);
    if(style==16.0){
        float nx=q.x+0.19*sin(5.0*q.y+clock)+0.12*sin(6.0*q.x-clock)-2.0*delta.x*light;
        float ny=q.y+0.16*sin(5.0*q.x-clock*0.7)+0.09*sin(7.0*q.y+clock)-2.0*delta.y*light;
        float h=(ny+0.22*nx)/(0.5+nx*nx+ny*ny);
        float rim=h+0.36,glint=h-0.48,r2=dot(p,p);
        float value=18.0+135.0*saturate(0.52-9.0*h)+97.0/(1.0+129.0*rim*rim)
            +158.0/(1.0+230.0*glint*glint)+55.0*r2*r2*r2;
        return saturate(float3(value*0.96,value+3.0,value*1.06+8.0)/255.0);
    }
    float a=q.x+0.28*sin(4.0*q.y+clock*0.4)+light*0.37;
    float b=q.y+0.32*sin(4.0*a-clock*0.4)-light*0.19;
    float w=sin(4.0*a-clock)+sin(5.0*b+clock*0.6);
    w+=0.42*sin(11.0*a+9.0*b+2.0*w+clock)+0.17*sin(21.0*b-17.0*a+3.0*w);
    float phase=3.7*w+clock*0.41;
    float intensity=0.33+0.26*sin(w*1.5+4.0*a);
    float3 film=float3(125.0,133.0,140.0)+float3(120.0,118.0,114.0)*sin(phase+float3(0.0,2.1,4.2));
    return saturate((float3(9.0,10.0,21.0)+intensity*film)/255.0);
}
float4 PS(OutV v):TARGET{
    float4 c=image.Sample(linearSampler,v.uv);
    float2 px=v.uv*float2(800.0,520.0);
    if(v.region.x==1.0){
        float seam=band(v.region.y+36.0,2.5);
        return float4(c.rgb*(0.68+0.006*v.region.y)*(1.0-0.65*seam),lens.w);
    }
    clip(c.a-0.011);
    float2 a=(px-wellL.xy)/wellL.z;
    float2 b=(px-wellR.xy)/wellR.z;
    float side=step(dot(b,b),dot(a,a));
    float2 p=lerp(a,b,side);
    float style=lerp(wellL.w,wellR.w,side);
    float rad=length(p);
    if(rad<1.0){
        if(style>0.0){
            float3 base=liquid(p,side,style);
            float keep=1.0-saturate(max(max(c.r,c.g),c.b)*1.3);
            c.rgb+=base*keep*(1.0-smoothstep(0.95,0.995,rad));
        }
        c.a*=lens.w;
        return c;
    }
    float4 geo=geometry.Sample(linearSampler,v.uv);
    float2 normal=geo.rg*2.0-1.0;
    float3 n=normalize(float3(normal+lens.xy*0.21,1.0));
    float3 light=normalize(float3(lamp.xy,1.2));
    float rough=finish.x;
    float3 spec=studio(n,rough)*finish.y*(1.18-rough*0.66);
    float diffuse=dot(light,n)-light.z;
    float shade=1.0+diffuse*lamp.z;
    
    float grain=frac(52.982*frac(dot(floor(px),float2(0.06711,0.00584))))-0.5;
    float3 surface=c.rgb*shade+spec*lerp(float3(1.0,1.0,1.0),c.rgb,finish.w)+grain*finish.z;
    float2 disp=abs(px-float2(400.0,lighting.y))-float2(lighting.z,lighting.w);
    float distanceLCD=length(max(disp,float2(0.0,0.0)));
    float2 curve=disp+13.0;
    float lcdEdge=length(max(curve,float2(0.0,0.0)))+min(max(curve.x,curve.y),0.0)-13.0;
    if(display.x>0.5 || triggers.z>610.0)geo.b*=smoothstep(0.0,5.0,lcdEdge);
    if(display.x>0.5 && distanceLCD<72.0){
        float2 sampleAt=float2(400.0,lighting.y)+clamp(px-float2(400.0,lighting.y),-lighting.zw*0.79,lighting.zw*0.79);
        float3 lcd=image.Sample(linearSampler,sampleAt/float2(800.0,520.0)).rgb;
        lcd+=image.Sample(linearSampler,(sampleAt+float2(6.0,2.0))/float2(800.0,520.0)).rgb;
        lcd+=image.Sample(linearSampler,(sampleAt-float2(6.0,2.0))/float2(800.0,520.0)).rgb;
        surface+=lcd*lighting.x*0.52*exp(-distanceLCD*0.069);
    }
    float2 f=px-float2(triggers.z,triggers.w);
    float dx=triggers.z>610.0?54.0:49.5;
    float dy=triggers.z>610.0?51.5:47.5;
    float4 dist=float4(length(f-float2(0.0,dy)),length(f-float2(dx,0.0)),length(f+float2(dx,0.0)),length(f+float2(0.0,dy)));
    if(lens.z>0.5 && v.region.x==0.0 && min(min(dist.x,dist.y),min(dist.z,dist.w))<(triggers.z>610.0?25.5:23.5))
        return float4(0.047,0.048,0.053,lens.w);
    float4 pool=saturate(1.0-abs(dist-25.5)/19.0);
    float bounce=dot(pool*pool,press);
    float occlusion=dot(saturate(1.0-abs(dist-27.0)/7.0),float4(1.0,1.0,1.0,1.0));
    float2 cast=f+lamp.xy*4.0;
    float4 shadow=float4(length(cast-float2(0.0,dy)),length(cast-float2(dx,0.0)),length(cast+float2(dx,0.0)),length(cast+float2(0.0,dy)));
    float shadeCap=dot(saturate(1.0-abs(shadow-25.0)/8.0),1.0-travel*0.64);
    surface*=1.0-saturate(occlusion+shadeCap)*lamp.w*0.34;
    surface+=glow.rgb*bounce*lighting.x*2.4;
    float edge=saturate(1.0-(rad-1.0)*9.0);
    surface*=1.0-edge*lamp.w*0.38;
    c.rgb=lerp(c.rgb,saturate(surface),geo.b);
    if(v.region.x>=2.0 && v.region.x<6.0)
        c.rgb*=0.88+0.12*smoothstep(-4.0,6.0,v.region.y);
    c.a*=lens.w;
    return c;
}
Vert Flat(Vert v){
    v.pos=mul(float4(v.pos.xyz,1.0),ViewProj);
    return v;
}
float4 ResolvePS(Vert v):TARGET{
    return image.Sample(linearSampler,v.uv);
}
technique Resolve{pass{vertex_shader=Flat(v);pixel_shader=ResolvePS(v);}}
technique Draw{pass{vertex_shader=VS(v);pixel_shader=PS(v);}}
)studio";
