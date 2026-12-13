// GDI+ can reconstruct many intermediate frames while seeking. Only the
// decoder owns the animated image. The overlay swaps two independent surfaces
// and never waits for a seek. A single request replaces any skipped frames.
class GifDecoder {
    std::mutex mutex;
    std::condition_variable wake;
    std::thread thread;
    std::unique_ptr<Image> source;
    std::unique_ptr<Image> buffer;
    static constexpr UINT none = UINT(-1);
    UINT requested{none}, ready{none}, count{};
    bool stopping{};

    static bool copyFrame(Image *src, Image *dst) {
        const int w=int(dst->GetWidth()), h=int(dst->GetHeight());
        Graphics g(dst);
        g.SetCompositingMode(CompositingModeSourceCopy);
        g.SetInterpolationMode(InterpolationModeBilinear);
        return g.DrawImage(src,Rect(0,0,w,h),0,0,src->GetWidth(),src->GetHeight(),UnitPixel)==Ok;
    }
    void run() {
        GUID frames=FrameDimensionTime;
        std::unique_lock guard(mutex);
        for(;;){
            wake.wait(guard,[&]{return stopping || (ready==none && requested!=none);});
            if(stopping)return;
            const auto target=std::exchange(requested,none);
            guard.unlock();
            const bool ok=source->SelectActiveFrame(&frames,target)==Ok &&
                          copyFrame(source.get(),buffer.get());
            guard.lock();
            if(ok)ready=target;
        }
    }
public:
    ~GifDecoder() {
        if(!thread.joinable())return;
        {std::lock_guard guard(mutex);stopping=true;}
        wake.notify_one();
        thread.join();
    }
    bool start(std::unique_ptr<Image> &image,UINT n) {
        const auto w=image->GetWidth(),h=image->GetHeight();
        // Bound memory on high-resolution GIFs. Preserve the aspect ratio.
        const float scale=std::min(1.f,1280.f/std::max(w,h));
        auto make=[&]{return std::make_unique<Bitmap>(std::max(1,int(w*scale+.5f)),
                            std::max(1,int(h*scale+.5f)),PixelFormat32bppPARGB);};
        auto first=make(),other=make();
        if(first->GetLastStatus()!=Ok || other->GetLastStatus()!=Ok ||
           !copyFrame(image.get(),first.get()))return false;
        count=n;
        source=std::move(image);
        buffer=std::move(other);
        try {thread=std::thread([this]{run();});}
        catch(...){image=std::move(source);return false;}
        image=std::move(first);
        return true;
    }
    void advance(UINT target,UINT &displayed,std::unique_ptr<Image> &image) {
        std::lock_guard guard(mutex);
        // Prefetch a single sequential frame. Keep the current frame on screen
        // until its duration expires, even when the next one is already ready.
        if(target!=displayed && ready!=none) {
            const UINT distance=(target+count-displayed)%count;
            if((ready+count-displayed)%count<=distance){
                image.swap(buffer);
                displayed=ready;
            }
            ready=none;
        }
        requested=target==displayed?(target+1)%count:target;
        if(ready==none)wake.notify_one();
    }
};
