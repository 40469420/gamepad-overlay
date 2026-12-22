// No song or account information is printed. --live checks the two
// metadata paths independently and then exercises the real polling worker.
#include "../src/media.cpp"
#include <cstdio>
int main(int argc,char **argv){
    Track t;
    if(parse_caption(L"Spotify Premium",t) || parse_caption(L"Spotify - Home",t) ||
       parse_caption(L"No artist - ",t) || parse_caption(L" - No title",t))return 1;
    for(auto sep:{L" - ",L" \u2013 ",L" \u2014 "}){
        if(!parse_caption(std::wstring(L"Artist")+sep+L"Song - Mix",t) ||
           t.artist!=L"Artist" || t.title!=L"Song - Mix" || !t.playing)return 2;
    }
    if(!read_clock_pair(L"1:00 / 3:20",t) || t.duration!=200 || t.progress!=.3 ||
       read_clock_pair(L"70%",t) || read_clock_pair(L"4:20 of 3:30",t))return 3;
    SpotifyDesktop desktop;
    t.playing=false;t.cover={1,2};
    desktop.supplement(t);
    if(t.playing || t.cover.size()!=2 || desktop.window || desktop.retryAt)return 4;
    puts("Caption, time and paused-session checks passed");
    if(argc!=2 || strcmp(argv[1],"--live"))return 0;
    init_apartment(apartment_type::multi_threaded);
    {
        std::wstring key;
        std::vector<unsigned char> art;
        Track media;
        try{
            auto manager=result_of(GlobalSystemMediaTransportControlsSessionManager::RequestAsync());
            media=current_track(manager,key,art);
        }catch(...){}
        Track fallback;
        desktop.supplement(fallback);
        const auto window=desktop.window;
        auto start=GetTickCount64();
        Track next;
        bool cached=desktop.read(next) && window==desktop.window;
        printf("media title %d desktop title %d artist %d timing %d cached %d repeat %llu ms\n",
               !media.title.empty(),!fallback.title.empty(),!fallback.artist.empty(),fallback.duration>0,
               cached,GetTickCount64()-start);
        SpotifyReader reader;reader.enable(true);
        Track actual;
        for(int i=0;i<100 && actual.title.empty();++i){Sleep(50);reader.read(actual);}
        reader.enable(false);
        printf("Worker title %d artist %d desktop fallback %d\n",
               !actual.title.empty(),!actual.artist.empty(),actual.status==L"Spotify desktop");
        if(actual.title.empty() || fallback.title.empty() || !cached)return 5;
    }
    uninit_apartment();
    return 0;
}
