// CacheGate application: cached-list, the two ports and the relay handlers.
#pragma once
#include "../BloodLib/BloodLib.h"
#include "../BloodLib/Channel.h"
#include "../BloodLib/Network.h"
#include "CacheGateConfig.h"

#include <map>
#include <string>
#include <vector>

namespace cachegate {

class App;

// One <cached> entry of cached-list.config.xml.
struct CachedEntry {
    int wid;
    std::wstring ip;
    int internalPort;
    int economyPort;
    blood::Channel* channel;   // bound to the outgoing session once connected
    bool helloOk;
    bool connectedLogged;      // first OnConnect log already emitted by InitNetwork
    CachedEntry() : wid(0), internalPort(0), economyPort(0), channel(NULL), helloOk(false),
                    connectedLogged(false) {}
};

class CachedChannel : public blood::Channel {
public:
    explicit CachedChannel(int wid) : wid_(wid) {}
    blood::u64 GetChannelValue() override { return (blood::u64)wid_; }
    int wid() const { return wid_; }
private:
    int wid_;
};

// Port 1: public clients.
class ClientMgr : public blood::ChannelManager {
public:
    explicit ClientMgr(App* app) : app_(app) {}
    bool OnAccept(blood::Session* session) override;
    void OnClose(blood::Session* session) override;
    bool PacketHandler(blood::Session* session, blood::Packet* packet) override;
private:
    App* app_;
};

// Port 2: outgoing connections to cached servers.
class CachedMgr : public blood::ChannelManager {
public:
    explicit CachedMgr(App* app) : app_(app) {}
    bool OnConnect(blood::Session* session) override;
    void OnClose(blood::Session* session) override;
    bool PacketHandler(blood::Session* session, blood::Packet* packet) override;
private:
    App* app_;
};

class App {
public:
    explicit App(Config* config);
    ~App();

    bool Initialize();
    bool InitNetwork();
    void Shutdown();
    bool Reload();
    bool Cooldown();

    Config* config() const { return config_; }
    blood::ChannelManager* clientMgr() const { return clientMgr_; }
    blood::ChannelManager* cachedMgr() const { return cachedMgr_; }
    const std::vector<CachedEntry>& cachedList() const { return cached_; }
    blood::Session* FindClientSession(int wid);
    CachedEntry* FindCached(int wid);
    blood::Session* CachedSession(CachedEntry* entry);

    void RegisterClient(int wid, blood::Session* session);
    void UnregisterClient(blood::Session* session);
    void MarkHelloOk(blood::Session* session);

private:
    bool LoadCachedList();

    Config* config_;
    ClientMgr* clientMgr_;
    CachedMgr* cachedMgr_;
    std::vector<CachedEntry> cached_;
    std::map<int, blood::Session*> clients_;
};

} // namespace cachegate
