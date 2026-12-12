#define NOMINMAX
#include <windows.h>
#include <gdiplus.h>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <vector>
using namespace Gdiplus;
using namespace std;
constexpr int W=800,H=512;
struct RGB {
 float r,g,b;
 RGB operator*(float f)const{return {r*f,g*f,b*f};}
 RGB operator+(RGB c)const{return {r+c.r,g+c.g,b+c.b};}
};
float sat(float v){return clamp(v,0.f,1.f);}
RGB mix(RGB a,RGB b,float t){t=sat(t);return a*(1-t)+b*t;}
struct Photo {
 int w,h;vector<RGB> data;
 Photo(const wchar_t* file){
  Bitmap im(file); w=im.GetWidth();h=im.GetHeight(); if(!w||!h)exit(2);
  for(int y=0;y<h;++y)for(int x=0;x<w;++x){
   Color c; im.GetPixel(x,y,&c); data.push_back({float(c.GetR()),float(c.GetG()),float(c.GetB())});
  }
 }
 RGB sample(float x,float y)const{
  if(x<0||x>=w-1||y<0||y>=h-1)return {255,255,255};
  int i=int(x)+w*int(y);float f=x-int(x);
  return mix(mix(data[i],data[i+1],f),mix(data[i+w],data[i+w+1],f),y-int(y));
 }
};
void blur(vector<RGB>& data,int radius){
 vector<RGB> tmp(data.size());
 for(int step:{1,W}){
  int n=step==1?W:H;
  for(int j=0;j<W*H/n;++j){
   auto idx=[&](int i){return (step==1?j*W:j)+step*clamp(i,0,n-1);};
   RGB sum={};
   for(int k=-radius;k<=radius;++k)sum=sum+data[idx(k)];
   for(int i=0;i<n;++i){
    tmp[idx(i)]=sum*(1.f/(2*radius+1));
    sum=sum+data[idx(i+radius+1)]+data[idx(i-radius)]*(-1.f);
   }
  }
  data.swap(tmp);
 }
}
void render(bool ps,Photo &art){
 Bitmap shell(ps?L"dualshock4.png":L"xbox.png");
 vector<RGB> interior(W*H);
 // Fit the two ends of each column to the alpha silhouette. Retain mid-body
 // registration, especially the PS membrane pads, by tapering corrections.
 auto smooth=[](float t){ t=sat(t);return t*t*(3-2*t); };
 auto sample=[&](float x,float y){return art.sample(x*art.w/800.f,y*art.h/520.f);};
 vector<float> top(W,520),bottom(W,0),from(W,520),to(W,0),src(W);
 for(int x=0;x<W;++x){
  float x0=20+x*.95f;
  float offset=0;
  src[x]=400+(x0-400)*(ps?.998f:.999f)+offset;
  for(int y=0;y<H;++y){
   Color c;shell.GetPixel(x,y,&c);
   if(c.GetA()>127){top[x]=min(top[x],float(y));bottom[x]=float(y);}
  }
  for(int y=0;y<520;++y){
   auto c=sample(src[x],y);
   if(c.r+c.g+c.b>120){from[x]=min(from[x],float(y));to[x]=float(y);}
  }
 }
 for(int x=0;x<W;++x){
  float dt=0,db=0,n=0;
  for(int k=max(0,x-3);k<=min(W-1,x+3);++k){
   if(to[k]<=from[k]||bottom[k]<=top[k])continue;
   dt+=from[k]-(53+top[k]*467/512);
   db+=to[k]-(53+bottom[k]*467/512);
   n++;
  }
  if(n>0){dt/=n;db/=n;}
  for(int y=0;y<H;++y){
   const float span=max(1.f,bottom[x]-top[x]);
   float v=sat((y-top[x])/span);
   float sy=53+y*467.f/512+dt*(1-smooth(v*2))+db*smooth((v-.69f)/.31f);
   if(ps){
    const float row=53+y*467.f/512;
    const float t=smooth((y-top[x])/38)*smooth((bottom[x]-y)/42);
    sy+=(row-19.f-sy)*t;
   }
   if(!ps){
    // Lock the switch plane to the overlay. Only the outer edge needs resampling.
    const float row=53+y*467.f/512;
    const float offset=-23.f-4.f*smooth((row-210)/90)*smooth((x-360.f)/120);
    const float t=smooth((y-top[x])/47)*smooth((bottom[x]-y)/57);
    sy+=(row+offset-sy)*t;
   }
   sy=clamp(sy,min(from[x]+1,to[x]-1),max(from[x]+1,to[x]-1));
   RGB c={};
   for(float dx:{-.25f,.25f})for(float dy:{-.25f,.25f})
    c=c+sample(src[x]+dx,sy+dy)*.25f;
   if(ps){
    const float X=20+.95f*x,Y=53+y*467.f/512;
    for(auto p:{PointF(625,140),PointF(679,194),PointF(570,194),PointF(625,244),PointF(400,296)})
      c=mix(c,{13,15,16},smooth(((p.Y>290?25.f:29.f)-hypotf(X-p.X,Y-p.Y))/2));
    const float grille=hypotf(max(0.f,abs(X-400)-21),max(0.f,abs(Y-246)-7));
    c=mix(c,{16,29,22},smooth((16-grille)/8)*.92f);
   }
   if(!ps){
    const float X=20+.95f*x,Y=53+y*467.f/512;
    // Recess beneath the optional LCD and guide button. No static display or glyphs.
    float recess=smooth((94-abs(X-400))/6)*smooth((231-Y)/8)*smooth((Y-112)/10);
    recess=max(recess,smooth((36-hypotf(X-400,Y-125))/5));
    c=mix(c,{22,26,31},recess);
    for(auto p:{PointF(589,244),PointF(638,196),PointF(540,196),PointF(588,149)})
      c=mix(c,{18,19,22},smooth((27-hypotf(X-p.X,Y-p.Y))/2));
    c=mix(c,{15,17,20},smooth((62-hypotf(X-303,Y-306))/4));
   }
   // The cursor and the backdrop are drawn by the well renderer.
   const float px=20+.95f*x,py=53+y*467.f/512;
   const float dl=hypotf(px-(ps?279.f:212.f),py-(ps?298.f:197.f));
   const float dr=hypotf(px-(ps?520.f:499.f),py-(ps?298.f:305.f));
   const float radius=min(dl,dr);
   c=mix(c,{13,15,18},smooth((61-radius)/3));
   interior[y*W+x]=c;
  }
 }
 const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
 for(bool frost:{false,true}){
  if(frost)for(int i=0;i<3;i++)blur(interior,4);
  Bitmap image(W,H,PixelFormat32bppARGB);
  for(int i=0;i<W*H;++i){
   auto c=interior[i];float d=min(i/W-top[i%W],bottom[i%W]-i/W);
   float edge=clamp(1-abs(d-3)/2,0.f,1.f)*.22f+sat(1-d/20)*.08f;
   c=mix(c,{210,229,255},edge);
   image.SetPixel(i%W,i/W,Color(255,BYTE(c.r),BYTE(c.g),BYTE(c.b)));
  }
  if(image.Save(ps?(frost?L"ps-frost.png":L"ps-inside.png"):(frost?L"xbox-frost.png":L"xbox-inside.png"),&png)!=Ok)exit(3);
 }
}

// Run beside the original shell PNGs and the two 1556x1011 custom interior illustrations.
int main(){
 ULONG_PTR token;GdiplusStartupInput init;GdiplusStartup(&token,&init,nullptr);
 {Photo xb(L"art0.png"),ps(L"art1.png");render(false,xb);render(true,ps);}
 GdiplusShutdown(token);
}