#include "pond.inl"
float sat7(float x){return std::clamp(x,0.f,1.f);}
float wave7(float a){
    static const auto table=[]{
        std::array<float,2048> values{};
        for(int i=0;i<2048;i++)values[i]=std::sin(i*.00306796158f);
        return values;
    }();
    return table[int(a*325.94932f)&2047];
}
DWORD rgb7(float r,float g,float b){
    auto ch=[](float n){return DWORD(std::clamp(n,0.f,255.f));};
    return 0xff000000u|(ch(r)<<16)|(ch(g)<<8)|ch(b);
}
void paintField(DWORD *pixels,int n,int style,const WellScene &scene,float t,const WellTune &opt){
    const float px=scene.focus.x*.79f,py=scene.focus.y*.79f;
    float k=opt.density;
    Point blobs[9];
    for(int i=0;i<9;++i)blobs[i]={.68f*wave7(t*.56f+i*7.8f),.85f*wave7(t*(.62f+.03f*i)+i*2.4f)};
    blobs[0]={px,py};
    for(int j=0;j<n;++j){
        const float y=(2*j+1.f)/n-1;
        for(int i=0;i<n;++i){
            const float x=(2*i+1.f)/n-1,r2=x*x+y*y;
            if(r2>1.06f)continue;
            float u=x-px,v=y-py,d=u*u+v*v,light=1/(1+9*d);
            DWORD c;
            switch(style){
            case 15:{
                float a=wave7(14*k*x+t+2*wave7(y*9+t))+wave7(17*k*y-t+wave7(13*x+t));
                float m=wave7(23*k*y+x*6+t+2*wave7(x*7-t))+wave7(19*k*x-y*4-t);
                float caustic=14/(1+22*a*a)+19/(1+19*m*m);
                float l=(1-r2)*.57f+.16f-.25f*y+.13f*wave7(4*x+y*6+t*.3f);
                c=rgb7(3+caustic,25+67*l+caustic,37+74*l+caustic);break;
            }
            case 16:{
                float nx=x+.19f*wave7(5*y*k+t)+.12f*wave7(6*x-t)-2*u*light;
                float ny=y+.16f*wave7(5*x*k-t*.7f)+.09f*wave7(7*y+t)-2*v*light;
                float h=(ny+.22f*nx)/(.5f+nx*nx+ny*ny);
                float band=h+.36f,glint=h-.48f;
                float a=18+135*sat7(.52f-9*h)+97/(1+129*band*band)
                    +158/(1+230*glint*glint)+55*r2*r2*r2;
                c=rgb7(a*.96f,a+3,a*1.06f+8);break;
            }
            case 17:{
                float h=y+.17f+.26f*wave7(x*4*k+t)+.17f*wave7(x*7-t*.48f)+.35f*light;
                float curtain=(.78f+.15f*wave7(45*x+t)+.07f*wave7(93*x-t))/(1+h*h*(h>0?230:8));
                float purple=1/(1+19*(h+.46f)*(h+.46f));
                c=rgb7(5+purple*82,9+curtain*232,27+purple*151+curtain*118);break;
            }
            case 19:case 25:{
                float a=x+.28f*wave7(4*y+t*.4f)+light*.37f;
                float b=y+.32f*wave7(4*a-t*.4f)-light*.19f;
                float w=wave7(4*a*k-t)+wave7(5*b*k+t*.6f);
                w+=.42f*wave7(11*a+9*b+2*w+t)+.17f*wave7(21*b-17*a+3*w);
                if(style==19){
                    float curl=wave7(8*a+5*b+w*2+t*.34f);
                    float fold=w+.28f*wave7(19*a+3*curl+t)+.11f*wave7(33*b+5*curl-t);
                    float mist=(.23f+.77f*sat7(.55f+.35f*curl+.27f*wave7(7*b-t)))
                        *(.66f/(1+2*w*w)+.46f/(1+31*fold*fold)+.2f/(1+140*(fold+.25f)*(fold+.25f)));
                    c=rgb7(10+92*mist,11+113*mist,19+152*mist);
                }else{
                    float p=3.7f*w+t*.41f,l=.33f+.26f*wave7(w*1.5f+4*a);
                    c=rgb7(9+l*(125+120*wave7(p)),10+l*(133+118*wave7(p+2.1f)),21+l*(140+114*wave7(p+4.2f)));
                }break;
            }
            case 20:{
                float field=0;
                for(int m=0;m<std::clamp(int(6*k),2,9);m++){
                    float a=x-blobs[m].x,b=y-blobs[m].y;
                    field+=(.057f+.017f*(m%3))/(.012f+a*a+b*b);
                }
                float f=sat7((field-1.3f)*6);
                c=rgb7(31+40*field+164*f,4+f*(11+23*field),42+f*30);break;
            }
            case 22:{
                float h=wave7(x*3+t*.33f)+wave7(y*4-t*.4f)+.45f*wave7(x*6+y*4)+1.7f*light;
                float z=h*4*k;float b=std::abs(z-std::round(z));
                float line=sat7(1-b*3.9f);
                c=rgb7(7+line*87,25+15*h+line*156,32+15*h+line*115);break;
            }
            default:{
                float l=style==18?1/(.08f+d):light;
                c=style==18?rgb7(12+19*l,3+4*l,32+22*l):rgb7(1+3*l,12+22*l,19+31*l);
            }}
            pixels[j*n+i]=c;
        }
    }
}
void paintDetails(Graphics &g,float r,int style,const WellScene &s,float t,const WellTune &opt){
    float px=r+s.focus.x*r*.8f,py=r+s.focus.y*r*.8f;
    if(style==15){paintPond(g,s,t,r,opt);return;}
    if(style==18){
        for(int j=0;j<int(9*opt.density);j++){
            PointF pts[15];pts[0]={px,py};
            float a=j*2.4f+t*.23f+.37f*wave7(j*5+t*1.7f);
            for(int m=1;m<=14;m++){
                float u=m/14.f,w=u*(1-u);
                float jitter=.55f*wave7(m*4+t*13+j)+.4f*wave7(m+t*5);
                pts[m]={px+(r+r*std::cos(a)-px)*u+r*w*jitter,py+(r+r*std::sin(a)-py)*u+r*w*wave7(j*7+m*2+t*8)*.47f};
            }
            Pen aura(Color(64,147,60,255),5.f),bolt(Color(232,230,180,255),1.f);
            g.DrawLines(&aura,pts,15);g.DrawLines(&bolt,pts,15);
        }
        SolidBrush core(Color(255,255,221,255));g.FillEllipse(&core,px-4,py-4,8.f,8.f);
    }
    if(style==17 || style==21){
        for(int i=0;i<int((style==17?26:73)*opt.density);i++){
            float a=i*2.39996f+t*(.12f+.03f*(i%3)),d=std::sqrt(speck(i*83+33))*r;
            float x=r+d*std::cos(a),y=r+d*std::sin(a);
            float dx=px-x,dy=py-y,z=1/(1+(dx*dx+dy*dy)*14/(r*r));
            float l=.5f+.5f*wave7(i*5+t*2);
            if(style==21){
                x+=dx*z*.53f;y+=dy*z*.53f;
                SolidBrush halo(Color(BYTE(20+80*z),0,233,201));
                float size=2+6*z;
                g.FillEllipse(&halo,x-size,y-size,size*2,size*2);
            }
            float sz=style==17?.63f:.55f+1.5f*z;
            SolidBrush dot(Color(BYTE(64+190*l),135,255,241));g.FillEllipse(&dot,x-sz,y-sz,2*sz,2*sz);
        }
    }
    if(style==23){
        int cols=int(15*opt.density)+3;float pitch=2*r/cols;
        SolidBrush ink(Color(255,130,255,186));
        for(int i=0;i<cols;i++){
            float x=i*pitch+1,dy=t*(4+speck(i*73)*7)+17*i;
            float y=std::fmod(dy,24.f);
            for(int j=0;j<11;j++){
                float v=(y-j)*r*.125f;
                if(v<0 || v>2*r)continue;
                float dx=x-px;
                float shift=dx/(1+(dx*dx+(py-v)*(py-v))*.009f);
                ink.SetColor(j==0?Color(255,193,255,211):Color(BYTE(230-j*20),32,255,111));
                unsigned code=unsigned(speck(i*641+j*8+int(dy))*65535);
                for(int row=0;row<4;row++){
                    float w=pitch*.23f;
                    g.FillRectangle(&ink,x+shift+((code>>row)&1)*w,v+row*r*.024f,w*(1+((code>>(row+6))&1)),1.2f);
                }
            }
        }
    }
    if(style==24){
        Pen grid(Color(65,50,179,123),.7f);
        for(int j=1;j<10;j++){float a=r*j*.2f;g.DrawLine(&grid,a,0.f,a,2*r);g.DrawLine(&grid,0.f,a,2*r,a);}
        PointF line[129];
        for(int j=0;j<129;j++){
            float u=j/128.f,p=u*19*opt.density+t*4;
            float h=(.18f+.38f*std::abs(s.focus.y))*wave7(p+4*s.focus.x)+.075f*wave7(3*p)+.21f*s.focus.y;
            if(j>65 && s.count>128-j)h+=s.history[(s.next+j-129+128)%64].y*.22f;
            line[j]={u*2*r,r+r*h};
        }
        Pen halo(Color(62,0,255,151),5.f),ray(Color(252,116,255,176),1.45f);
        g.DrawLines(&halo,line,129);g.DrawLines(&ray,line,129);
    }
}
