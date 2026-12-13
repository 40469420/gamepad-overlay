#include <windows.h>
#include <ole2.h>
#include <UIAutomation.h>
#include "media.hpp"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <algorithm>
#include <cwctype>


#include <cmath>

using namespace winrt;
using namespace Windows::Media::Control;
using namespace Windows::Storage::Streams;
using namespace std::chrono_literals;

template<class T> static auto result_of(T task) {
    if (task.wait_for(750ms) != Windows::Foundation::AsyncStatus::Completed) {
        task.Cancel();
        throw hresult_canceled();
    }
    return task.GetResults();
}

static Track current_track(const GlobalSystemMediaTransportControlsSessionManager &manager,
                           std::wstring &cached, std::vector<unsigned char> &cover) {
    Track track;
    for (auto session : manager.GetSessions()) {
        try {
        std::wstring id(session.SourceAppUserModelId().c_str());
        std::transform(id.begin(), id.end(), id.begin(), [](wchar_t c){ return std::towlower(c); });
        if (id.find(L"spotify") == std::wstring::npos) continue;
        auto props = result_of(session.TryGetMediaPropertiesAsync());
        if (props.Title().empty()) continue;
        bool playing = true;
        try {
            if (auto info = session.GetPlaybackInfo())
                playing = info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
        } catch (...) {}
        if (!playing && !track.title.empty()) continue;
        track = {};
        track.playing = playing;
        track.title = props.Title().c_str();
        track.artist = props.Artist().c_str();
        try {
        auto timeline = session.GetTimelineProperties();
        const auto duration = timeline.EndTime() - timeline.StartTime();
        auto pos = timeline.Position() - timeline.StartTime();
        if (track.playing && timeline.LastUpdatedTime().time_since_epoch().count())
            pos += winrt::clock::now() - timeline.LastUpdatedTime();
        if (duration.count()>0) {
            track.duration = std::chrono::duration<double>(duration).count();
            track.progress = std::clamp(double(pos.count()) / duration.count(), 0., 1.);
        }
        } catch (...) {} // A missing timeline must not discard metadata.
        const auto key = track.title + L"\n" + track.artist;
        if (key != cached || cover.empty()) {
            cover.clear();
            cached = key;
            try {
                if (auto thumb = props.Thumbnail()) {
                    auto stream = result_of(thumb.OpenReadAsync());
                    if (stream.Size() && stream.Size() <= 4*1024*1024) {
                        DataReader reader(stream.GetInputStreamAt(0));
                        auto bytes = result_of(reader.LoadAsync(uint32_t(stream.Size())));
                        cover.resize(bytes);
                        reader.ReadBytes(cover);
                    }
                }
            } catch (...) { cover.clear(); }
        }
        track.cover = cover;
        if (track.playing) break;
        } catch (...) { continue; }
    }
    return track;
}

static bool parse_caption(const std::wstring &caption, Track &out) {
    for (auto separator : {L" - ", L" \u2013 ", L" \u2014 "}) {
        const auto split = caption.find(separator);
        if (!split || split == std::wstring::npos || split+3 >= caption.size()) continue;
        auto artist = caption.substr(0,split);
        if (artist == L"Spotify" || artist == L"Spotify Premium" || artist == L"Spotify Free") continue;
        out = {};
        out.artist = artist;
        out.title = caption.substr(split+3);
        out.playing = out.from_window = true;
        return true;
    }
    return false;
}

struct WindowTrack {
    Track track;
    HWND hwnd{};
};

// Read only Spotify's playback slider. A percentage alone cannot give remaining time.
static bool read_clock_pair(const std::wstring &text, Track &track) {
    int seconds[2]{};
    size_t n=0;
    for (size_t i=0;i<text.size() && n<2;) {
        if (!iswdigit(text[i])) { ++i; continue; }
        int minutes=0;
        while (i<text.size() && iswdigit(text[i]))
            minutes=std::min(10000,minutes*10+int(text[i++]-L'0'));
        if (i+2>=text.size() || text[i]!=L':' || !iswdigit(text[i+1]) || !iswdigit(text[i+2])) continue;
        int sec=(text[i+1]-L'0')*10+text[i+2]-L'0';
        if (sec>=60 || minutes>=10000 || (i+3<text.size() && text[i+3]==L':')) return false;
        seconds[n++]=minutes*60+sec;
        i+=3;
    }
    if (n!=2 || !seconds[1] || seconds[0]>seconds[1]) return false;
    track.duration=seconds[1];
    track.progress=double(seconds[0])/seconds[1];
    return true;
}

static std::wstring property_text(IUIAutomationElement *node, PROPERTYID key) {
    VARIANT v{};
    node->GetCurrentPropertyValue(key,&v);
    std::wstring value;
    if (v.vt==VT_BSTR && v.bstrVal) value=v.bstrVal;
    VariantClear(&v);
    return value;
}

static bool slider_time(IUIAutomationElement *node,Track &track) {
    auto name=property_text(node,UIA_NamePropertyId);
    std::transform(name.begin(),name.end(),name.begin(),[](wchar_t c){return std::towlower(c);});
    if (name.find(L"volume")!=std::wstring::npos) return false;
    for (auto key : {UIA_ValueValuePropertyId,UIA_AriaPropertiesPropertyId,UIA_NamePropertyId})
        if (read_clock_pair(property_text(node,key),track)) return true;
    if (name.find(L"seek")==std::wstring::npos && name.find(L"playback")==std::wstring::npos &&
        name.find(L"progress")==std::wstring::npos && name.find(L"position")==std::wstring::npos) return false;
    com_ptr<IUIAutomationRangeValuePattern> range;
    if (FAILED(node->GetCurrentPatternAs(UIA_RangeValuePatternId,guid_of<IUIAutomationRangeValuePattern>(),range.put_void())) || !range) return false;
    double max=0,pos=0;
    if (FAILED(range->get_CurrentMaximum(&max)) || FAILED(range->get_CurrentValue(&pos)) ||
        !(max>1 && max!=100 && pos>=0 && pos<=max && max<86400000)) return false;
    track.duration=max>=10000 ? max/1000 : max;
    track.progress=pos/max;
    return true;
}

struct SeekReader {
    com_ptr<IUIAutomation2> api;
    com_ptr<IUIAutomationElement> slider;
    HWND window{};
    unsigned retry{};
    void sample(HWND hwnd,Track &track) {
        if (window!=hwnd) { window=hwnd; slider=nullptr; retry=0; }
        if (slider && slider_time(slider.get(),track)) return;
        slider=nullptr;
        if (retry) { --retry; return; }
        retry=4;
        if (!api) {
            if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8),nullptr,CLSCTX_INPROC_SERVER,
                                        __uuidof(IUIAutomation2),api.put_void()))) return;
            api->put_ConnectionTimeout(400);
            api->put_TransactionTimeout(400);
        }
        com_ptr<IUIAutomationElement> root;
        if (FAILED(api->ElementFromHandle(hwnd,root.put())) || !root) return;
        VARIANT v{}; v.vt=VT_I4; v.lVal=UIA_SliderControlTypeId;
        com_ptr<IUIAutomationCondition> condition;
        if (FAILED(api->CreatePropertyCondition(UIA_ControlTypePropertyId,v,condition.put()))) return;
        com_ptr<IUIAutomationElementArray> list;
        if (FAILED(root->FindAll(TreeScope_Descendants,condition.get(),list.put())) || !list) return;
        int count=0;
        list->get_Length(&count);
        for (int i=0;i<std::min(count,10);++i) {
            com_ptr<IUIAutomationElement> item;
            if (SUCCEEDED(list->GetElement(i,item.put())) && item && slider_time(item.get(),track)) {
                slider=item; retry=0; return;
            }
        }
    }
};

static BOOL CALLBACK spotify_window(HWND hwnd, LPARAM data) {
    if (GetWindow(hwnd, GW_OWNER)) return TRUE;
    DWORD pid{};
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid || pid == GetCurrentProcessId() || !GetWindowTextLengthW(hwnd)) return TRUE;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return TRUE;
    wchar_t path[1024];
    DWORD size = 1024;
    const bool found = QueryFullProcessImageNameW(process, 0, path, &size) != FALSE;
    CloseHandle(process);
    if (!found || size < 12 || _wcsicmp(path+size-12, L"\\Spotify.exe")) return TRUE;
    auto &foundWindow = *reinterpret_cast<WindowTrack *>(data);
    auto &out=foundWindow.track;
    try {
        out.status = L"No track info";
        wchar_t caption[1024]{};
        if (GetWindowTextW(hwnd, caption, 1024) && parse_caption(caption, out)) { foundWindow.hwnd=hwnd; return FALSE; }
    } catch (...) {}
    return TRUE;
}

void SpotifyReader::poll() {
    bool ready = false;
    try { init_apartment(apartment_type::multi_threaded); ready = true; } catch (...) {}
    {
        GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
        SeekReader seek;
        std::wstring cached;
        std::vector<unsigned char> cover;
        for (;;) {
            Track t;
            try {
                if (ready && !manager) manager = result_of(GlobalSystemMediaTransportControlsSessionManager::RequestAsync());
                if (manager) t = current_track(manager, cached, cover);
            } catch (...) { manager = nullptr; }
            if (t.title.empty() || !t.playing || !t.duration) {
                WindowTrack desktop;
                auto &fallback=desktop.track;
                fallback.status = L"Spotify not found";
                EnumWindows(spotify_window, reinterpret_cast<LPARAM>(&desktop));
                if (t.title.empty() || (!fallback.title.empty() && fallback.title != t.title))
                    t = std::move(fallback);
                if (ready && desktop.hwnd && !t.duration && (t.from_window || t.title==fallback.title)) {
                    try { seek.sample(desktop.hwnd,t); } catch (...) {}
                }
            }
            std::unique_lock guard(lock);
            if (stop) break;
            if (latest.status != t.status || latest.from_window != t.from_window || latest.title != t.title || latest.artist != t.artist || latest.duration != t.duration || latest.progress != t.progress ||
                latest.playing != t.playing || latest.cover.size()!=t.cover.size()) {
                latest = std::move(t);
                changed = true;
            }
            if (wake.wait_for(guard, 1s, [&]{return stop;})) break;
        }
    }
    if (ready) uninit_apartment();
}

bool SpotifyReader::read(Track &track) {
    std::lock_guard guard(lock);
    if (!changed) return false;
    track = latest;
    changed = false;
    return true;
}

void SpotifyReader::enable(bool on) {
    if (on == worker.joinable()) return;
    if (on) {
        stop = false;
        try { worker = std::thread(&SpotifyReader::poll, this); } catch (...) {}
    } else {
        { std::lock_guard guard(lock); stop = true; }
        wake.notify_one();
        worker.join();
        latest = {};
        changed = false;
    }
}







