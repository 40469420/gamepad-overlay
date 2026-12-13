#pragma once
#include <string>
#include <cstdint>
#include <memory>
#include <vector>
namespace twitch {
struct Fragment {std::wstring text,emote;};
struct Message {
    uint64_t time{};
    std::wstring id,uid,name,login,color,text;
    std::vector<Fragment> parts;
};
using Chat=std::vector<std::shared_ptr<const Message>>;
using ImageBytes=std::shared_ptr<const std::vector<unsigned char>>;
ImageBytes emote(const std::wstring &id);
unsigned imageRevision();
struct Snapshot {
    Chat chat;
    std::wstring code,activation,login;
    uint64_t expires{};
    bool requesting{},live{};
    std::wstring status=L"Disconnected",follower,subscriber,command,reward;
    uint64_t followAt{},subAt{},chatAt{},rewardAt{},started{},poll{};
    int viewers=-1;
};
Snapshot read();
void connect(std::string id);
void disconnect();
void cancel();
void restore();
void watch(bool active);
void stop();
}
