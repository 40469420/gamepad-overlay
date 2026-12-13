#pragma once
#include <array>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct Track {
    std::wstring title, artist;
    std::vector<unsigned char> cover;
    double progress{}, duration{};
    bool playing{}, from_window{};
    std::wstring status{L"Finding Spotify..."};
};

class SpotifyReader {
    std::mutex lock;
    std::condition_variable wake;
    std::thread worker;
    bool stop{}, changed{};
    Track latest;
    void poll();
public:
    void enable(bool on);
    bool read(Track &track);
    ~SpotifyReader() { enable(false); }
};


