// Only fetch visible native Twitch emotes. No bearer token goes to the CDN.
std::mutex imageLock;
std::condition_variable imageWake;
std::atomic<unsigned> revision{};
std::thread imageWorker;
std::map<W,ImageBytes> images;
std::deque<W> pendingImages,imageOrder;
void loadEmotes(){
    init_apartment();
    while(!closing){
        W id;
        {
            std::unique_lock lock(imageLock);
            imageWake.wait(lock,[]{return closing||!pendingImages.empty();});
            if(closing)break;
            id=pendingImages.front();pendingImages.pop_front();
        }
        ImageBytes result;
        try{
            Filters::HttpBaseProtocolFilter filter;
            filter.AllowAutoRedirect(false);filter.AllowUI(false);
            HttpClient client(filter);
            auto url=L"https://static-cdn.jtvnw.net/emoticons/v2/"+id+L"/static/dark/1.0";
            auto op=client.GetBufferAsync(Windows::Foundation::Uri(url));
            auto buf=finish(op);
            if(buf.Length()>=24 && buf.Length()<=262144){
                auto bytes=std::make_shared<std::vector<unsigned char>>(buf.Length());
                Windows::Storage::Streams::DataReader::FromBuffer(buf).ReadBytes(*bytes);
                if((*bytes)[0]==137 && (*bytes)[1]=='P')result=bytes;
            }
        }catch(...){}
        std::lock_guard lock(imageLock);
        images[id]=result;imageOrder.push_back(id);
        if(imageOrder.size()>96){images.erase(imageOrder.front());imageOrder.pop_front();}
        if(result)++revision;
    }
    uninit_apartment();
}
ImageBytes fetchEmote(const W &id){
    if(closing||id.empty()||id.size()>96||id.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=W::npos)return {};
    std::lock_guard lock(imageLock);
    auto i=images.find(id);
    if(i!=images.end())return i->second;
    if(pendingImages.size()>=20)return {};
    images[id]={};pendingImages.push_back(id);
    if(!imageWorker.joinable())imageWorker=std::thread([]{try{loadEmotes();}catch(...){}});
    imageWake.notify_one();return {};
}
