#pragma once
// Windows x64 peers. One authenticated datagram per full state. Discovery
// carries no controller data and input never leaves the sender before pairing.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <Xinput.h>
#include <array>
#include <atomic>
#include <chrono>
#include <thread>
#include <mutex>
#include <string>
#include <cstdint>
#include <cstring>
#include <algorithm>

namespace padlink {
using Clock=std::chrono::steady_clock;
using Key=std::array<unsigned char,16>;
constexpr int remote=-2;
constexpr unsigned short port=47652;
constexpr wchar_t storePath[]=L"Software\\Gamepad Overlay\\LAN";
constexpr wchar_t alphabet[]=L"ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
inline uint64_t nowMs(){
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}
inline bool randomBytes(void *dst,ULONG n){
    return BCryptGenRandom(nullptr,static_cast<PUCHAR>(dst),n,BCRYPT_USE_SYSTEM_PREFERRED_RNG)>=0;
}
inline uint64_t nonce(){
    uint64_t n{};
    return randomBytes(&n,sizeof(n))?n:0;
}
// Twenty independent base32 characters. Separators are for typing only.
inline std::wstring format(const Key &k){
    std::wstring s;
    for(int i=0;i<20;i++){
        if(i && i%5==0)s+=L'-';
        unsigned b=i*5/8,shift=i*5%8;
        s+=alphabet[((k[b]|unsigned(k[b+1])<<8)>>shift)&31];
    }
    return s;
}
inline bool parse(const std::wstring &s,Key &out){
    Key k{};
    int i=0;
    for(auto c:s){
        if(c==L' '||c==L'-'||c==L'\r'||c==L'\n')continue;
        if(c>=L'a' && c<=L'z')c-=32;
        auto p=wcschr(alphabet,c);
        if(!c || !p || i>=20)return false;
        unsigned b=i*5/8,v=unsigned(p-alphabet)<<(i*5%8);
        k[b]|=BYTE(v);k[b+1]|=BYTE(v>>8);
        i++;
    }
    if(i!=20 || k==Key{})return false;
    out=k;return true;
}
inline bool generate(Key &k){
    Key tmp{};
    return randomBytes(tmp.data(),ULONG(tmp.size())) && parse(format(tmp),k);
}
inline bool save(const wchar_t *name,const Key &k){
    DATA_BLOB src{DWORD(k.size()),const_cast<BYTE*>(k.data())},dst{};
    if(!CryptProtectData(&src,L"Gamepad Overlay LAN",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&dst))return false;
    bool ok=RegSetKeyValueW(HKEY_CURRENT_USER,storePath,name,REG_BINARY,dst.pbData,dst.cbData)==ERROR_SUCCESS;
    LocalFree(dst.pbData);return ok;
}
inline Key load(const wchar_t *name){
    BYTE buf[2048];DWORD n=sizeof(buf);
    Key k{};
    if(RegGetValueW(HKEY_CURRENT_USER,storePath,name,RRF_RT_REG_BINARY,nullptr,buf,&n)!=ERROR_SUCCESS)return k;
    DATA_BLOB src{n,buf},dst{};
    if(CryptUnprotectData(&src,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&dst)){
        if(dst.cbData==k.size())memcpy(k.data(),dst.pbData,k.size());
        SecureZeroMemory(dst.pbData,dst.cbData);LocalFree(dst.pbData);
    }
    return k;
}
enum Kind:uint8_t { Hello=1,Challenge,State };
struct Message {
    uint64_t sender{},receiver{},sequence{},ping{};
    uint32_t device{};
    XINPUT_GAMEPAD pad{};
    uint8_t kind{},ps{},battery{},reserved{};
    uint32_t padding{};
};
static_assert(sizeof(Message)==56 && sizeof(XINPUT_GAMEPAD)==12);
struct Packet {
    BYTE magic[4]{'G','P','L',1},iv[12]{},payload[sizeof(Message)]{},tag[16]{};
};
static_assert(sizeof(Packet)==88);
struct Cipher {
    BCRYPT_ALG_HANDLE algorithm{};
    BCRYPT_KEY_HANDLE key{};
    Cipher()=default;
    Cipher(const Cipher&)=delete;
    ~Cipher(){if(key)BCryptDestroyKey(key);if(algorithm)BCryptCloseAlgorithmProvider(algorithm,0);}
    bool init(Key k){
        return k!=Key{} && BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_AES_ALGORITHM,nullptr,0)>=0 &&
            BCryptSetProperty(algorithm,BCRYPT_CHAINING_MODE,(PUCHAR)BCRYPT_CHAIN_MODE_GCM,sizeof(BCRYPT_CHAIN_MODE_GCM),0)>=0 &&
            BCryptGenerateSymmetricKey(algorithm,&key,nullptr,0,k.data(),ULONG(k.size()),0)>=0;
    }
    bool transform(Message &m,Packet &p,bool encode){
        if(!key || memcmp(p.magic,"GPL\1",4)!=0)return false;
        if(encode && !randomBytes(p.iv,sizeof(p.iv)))return false;
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce=p.iv;info.cbNonce=sizeof(p.iv);
        info.pbTag=p.tag;info.cbTag=sizeof(p.tag);
        info.pbAuthData=p.magic;info.cbAuthData=sizeof(p.magic);
        ULONG n=0;
        auto raw=reinterpret_cast<BYTE*>(&m);
        auto result=encode?BCryptEncrypt(key,raw,sizeof(m),&info,nullptr,0,p.payload,sizeof(m),&n,0):
            BCryptDecrypt(key,p.payload,sizeof(m),&info,nullptr,0,raw,sizeof(m),&n,0);
        return result>=0 && n==sizeof(m);
    }
};
inline bool local(const in_addr &a){
    unsigned ip=ntohl(a.s_addr);
    return ip>>24==10 || ip>>24==127 || ip>>20==0xac1 || ip>>16==0xc0a8 || ip>>16==0xa9fe;
}
inline bool same(const sockaddr_in &a,const sockaddr_in &b){
    return a.sin_addr.s_addr==b.sin_addr.s_addr && a.sin_port==b.sin_port;
}
inline bool destination(const std::wstring &ip,sockaddr_in &addr){
    addr={};addr.sin_family=AF_INET;addr.sin_port=htons(port);
    if(ip.empty()){addr.sin_addr.s_addr=INADDR_BROADCAST;return true;}
    return InetPtonW(AF_INET,ip.c_str(),&addr.sin_addr)==1 && local(addr.sin_addr);
}
struct Socket {
    SOCKET fd=INVALID_SOCKET;
    Cipher cipher;
    bool started{};
    ~Socket(){if(fd!=INVALID_SOCKET)closesocket(fd);if(started)WSACleanup();}
    bool open(const Key &k,bool receiver){
        WSADATA w{};
        if(!cipher.init(k) || WSAStartup(MAKEWORD(2,2),&w))return false;
        started=true;fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        if(fd==INVALID_SOCKET)return false;
        BOOL on=TRUE;u_long nonblocking=1;
        if(setsockopt(fd,SOL_SOCKET,receiver?SO_EXCLUSIVEADDRUSE:SO_BROADCAST,(char*)&on,sizeof(on)) ||
           ioctlsocket(fd,FIONBIO,&nonblocking))return false;
        sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(receiver?port:0);
        return bind(fd,(sockaddr*)&addr,sizeof(addr))==0;
    }
    bool sendTo(const sockaddr_in &addr,Message msg){
        Packet p;
        return cipher.transform(msg,p,true) &&
            sendto(fd,(char*)&p,sizeof(p),0,(const sockaddr*)&addr,sizeof(addr))==sizeof(p);
    }
    bool receive(Message &msg,sockaddr_in &from){
        for(int i=0;i<8;++i){
            Packet p;int len=sizeof(from);
            int size=recvfrom(fd,(char*)&p,sizeof(p),0,(sockaddr*)&from,&len);
            if(size==SOCKET_ERROR)return false;
            if(size==sizeof(p) && local(from.sin_addr) && cipher.transform(msg,p,false))return true;
        }
        return false;
    }
    void wait(){
        fd_set set;FD_ZERO(&set);FD_SET(fd,&set);
        timeval limit{0,40000};select(0,&set,nullptr,nullptr,&limit);
    }
};
} // namespace padlink

