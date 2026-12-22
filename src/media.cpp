#include <windows.h>
#include <ole2.h>
#include <UIAutomation.h>
#include <wbemidl.h>
#include <memory>
#include "media.hpp"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <algorithm>
#include <cwctype>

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

#include "spotify-desktop.inl"

void SpotifyReader::poll() {
    bool ready = false;
    try { init_apartment(apartment_type::multi_threaded); ready = true; } catch (...) {}
    {
        GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
        SpotifyDesktop desktop;
        std::wstring cached;
        std::vector<unsigned char> cover;
        for (;;) {
            Track t;
            try {
                if (ready && !manager) manager = result_of(GlobalSystemMediaTransportControlsSessionManager::RequestAsync());
                if (manager) t = current_track(manager, cached, cover);
            } catch (...) { manager = nullptr; }
            // Keep a complete media session authoritative, including on pause.
            if(ready){
                try { desktop.supplement(t); } catch (...) {}
            }
            if (t.title.empty()) t.status = L"Spotify not found";
            std::unique_lock guard(lock);
            if (stop) break;
            if (latest.status != t.status || latest.title != t.title || latest.artist != t.artist || latest.duration != t.duration || latest.progress != t.progress ||
                latest.playing != t.playing || latest.cover!=t.cover) {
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

