#pragma once
#include <string>
#include <cstdint>
#include <memory>
#include <vector>
#include <array>
namespace twitch {
enum Reaction { Subscription, Raid, Bits, Redemption, ReactionCount };
struct Trigger {
    uint64_t serial{},time{};
    Reaction kind{};
    unsigned amount{};
    std::wstring reward,input{};
};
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
    std::wstring status=L"Disconnected",follower,subscriber,command;
    uint64_t followAt{},subAt{},chatAt{},started{},poll{};
    std::array<uint64_t,ReactionCount> totals{};
    std::vector<Trigger> recent;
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
