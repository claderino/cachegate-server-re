// CacheGate application implementation.
// Wire protocol and log strings recovered from CacheGate.exe 0.0.210.400 by a read-only
// memory dump + Ghidra and confirmed with differential probes against a private copy
// of the original on offset ports.
#include "CacheGateApp.h"
#include "../BloodLib/Log.h"
#include "../BloodLib/Packet.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <shlwapi.h>

namespace cachegate {

using blood::LogWrite;
using blood::Session;
using blood::Packet;
using blood::u8;
using blood::u16;
using blood::u32;
using blood::u64;

namespace {

const int kPacketCacheGateVersion = 4;
const int kEconomyPacketVersion = 10;
const wchar_t* const kCG = L"cg";
const wchar_t* const kHandler = L"CacheGateSessionHandler::PacketHandler";
const wchar_t* const kHandlerFile = L"CacheGateSessionHandler.cpp";

// ip-address / port attribute parsing of cached-list.config.xml.
bool ReadAttr(const std::wstring& line, const wchar_t* name, std::wstring* text) {
    std::wstring key = std::wstring(name) + L"='";
    size_t p = line.find(key);
    if (p == std::wstring::npos) {
        key = std::wstring(name) + L"=\"";
        p = line.find(key);
    }
    if (p == std::wstring::npos) return false;
    p += key.size();
    size_t q = line.find(L'\'', p);
    size_t dq = line.find(L'"', p);
    if (dq != std::wstring::npos && (q == std::wstring::npos || dq < q)) q = dq;
    if (q == std::wstring::npos) return false;
    *text = line.substr(p, q - p);
    return true;
}

int AttrInt(const std::wstring& line, const wchar_t* name, int fallback) {
    std::wstring s;
    if (!ReadAttr(line, name, &s) || s.empty()) return fallback;
    return (int)_wcstoi64(s.c_str(), NULL, 10);
}

const wchar_t* IpText(Session* s) { return blood::IpToWideString(s->peerAddress.S_un.S_addr); }

int configWid(App* app) { return app->config()->Wid(); }

u32 IpFromWide(const std::wstring& ip) {
    char ansi[64];
    int n = WideCharToMultiByte(CP_ACP, 0, ip.c_str(), (int)ip.size(), ansi, (int)sizeof(ansi) - 1, NULL, NULL);
    ansi[n > 0 ? n : 0] = 0;
    return inet_addr(ansi);
}

} // anonymous namespace

// =============================================================================================
// App
// =============================================================================================
App::App(Config* config)
    : config_(config), clientMgr_(NULL), cachedMgr_(NULL) {}

App::~App() { Shutdown(); }

bool App::Initialize() { return LoadCachedList(); }

bool App::LoadCachedList() {
    cached_.clear();
    std::wstring dir = config_->ConfigPath();
    if (!dir.empty() && dir[dir.size() - 1] == L'\\') dir.erase(dir.size() - 1);
    if (dir.empty()) dir = config_->RootPath();
    std::wstring file = dir + L"\\cached-list.config.xml";
    FILE* fp = NULL;
    if (_wfopen_s(&fp, file.c_str(), L"rb") != 0 || !fp) {
        LogWrite(0, L"CacheGate.cpp", 0xcd,
                 L"[cg], failed to load cached list config file, configFilePath:%s",
                 kCG, L"CacheGate::LoadCachedList", file.c_str());
        return false;
    }
    char bytes[0x8000];
    size_t n = fread(bytes, 1, sizeof(bytes) - 1, fp);
    fclose(fp);
    bytes[n] = 0;
    int wideLen = MultiByteToWideChar(CP_UTF8, 0, bytes, (int)n, NULL, 0);
    std::wstring text;
    text.resize((size_t)wideLen);
    if (wideLen > 0) MultiByteToWideChar(CP_UTF8, 0, bytes, (int)n, &text[0], wideLen);

    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(L'/>', start);
        if (end == std::wstring::npos) break;
        std::wstring tag = text.substr(start, end - start + 2);
        start = end + 2;
        if (tag.find(L"<cached ") == std::wstring::npos) continue;
        CachedEntry e;
        e.wid = AttrInt(tag, L"wid", 0);
        ReadAttr(tag, L"ip-address", &e.ip);
        e.internalPort = AttrInt(tag, L"internal-port", 0);
        e.economyPort = AttrInt(tag, L"economy-port", 0);
        if (e.wid == 0 || e.ip.empty() || e.economyPort == 0) {
            LogWrite(0, L"CacheD.cpp", 0x1cc,
                     L"[cached list], failed to add new cached, wid:%d, ip-address:%s, port:%d",
                     L"cached list", L"CacheD::Load", e.wid, e.ip.c_str(), e.economyPort);
            continue;
        }
        cached_.push_back(e);
    }
    return true;
}

bool App::InitNetwork() {
    blood::Network* net = blood::Network::Instance();
    if (!net) return false;
    clientMgr_ = new ClientMgr(this);
    cachedMgr_ = new CachedMgr(this);

    // Port 2 (cached, outgoing) is opened before port 1 (public listener).
    int cachedSessions = config_->MaxCachedSessionCount();
    if (cachedSessions < 1) cachedSessions = 0; else ++cachedSessions;
    if (!net->OpenPort(2, 0, 2, cachedMgr_, (u32)cachedSessions)) {
        LogWrite(0, L"CacheGate.cpp", 0x99, L"[cg], cannot open cached port, port-id:%d",
                 kCG, L"CacheGate::InitNetwork", 2);
        return false;
    }
    net->StartPort(2);

    blood::Port* cachedPort = net->FindPort(2);
    for (size_t i = 0; i < cached_.size(); ++i) {
        CachedEntry& e = cached_[i];
        u64 sid = 0;
        in_addr addr;
        memset(&addr, 0, sizeof(addr));
        addr.S_un.S_addr = IpFromWide(e.ip);
        Session* s = cachedPort ? cachedPort->CreateOutgoingSession(&sid, addr,
                                                                    (u16)e.economyPort, 2) : NULL;
        if (!s) continue;
        CachedChannel* channel = new CachedChannel(e.wid);
        channel->Bind(s);
        e.channel = channel;
        // The original logs the channel connect before the ConnectEx records.
        LogWrite(1, L"CacheDChannel.cpp", 64,
                 L"Session(%I64X), Cached channel connected",
                 L"cg", L"CacheDChannel::OnConnect", s->id);
        e.connectedLogged = true;
        if (!s->ConnectTo(e.ip.c_str(), (u16)e.economyPort, true, NULL, e.wid, 0))
            continue;
        LogWrite(1, L"CacheD.cpp", 169, L"[cached list], connect, wid:%d, ipAddress:%s",
                 L"cached list", L"CacheD::Connect", e.wid, e.ip.c_str());
    }

    int publicSessions = config_->MaxPublicSessionCount();
    if (publicSessions > 0) ++publicSessions;
    if (!net->OpenPort(1, config_->PublicPort(), 2, clientMgr_, (u32)publicSessions) ||
        !net->StartPort(1)) {
        LogWrite(0, L"CacheGate.cpp", 0xaa, L"[cg], cannot open cachegate port, %d",
                 kCG, L"CacheGate::InitNetwork", (int)config_->PublicPort());
        return false;
    }
    LogWrite(1, L"CacheGate.cpp", 174, L"[cg], network initialize ok.",
             kCG, L"CacheGate::InitNetwork");
    return true;
}

void App::Shutdown() {
    for (size_t i = 0; i < cached_.size(); ++i) {
        if (cached_[i].channel) {
            cached_[i].channel->Release();
            cached_[i].channel = NULL;
        }
    }
    for (std::map<int, Session*>::iterator it = clients_.begin(); it != clients_.end(); ++it)
        it->second->Release();
    clients_.clear();
    delete clientMgr_; clientMgr_ = NULL;
    delete cachedMgr_; cachedMgr_ = NULL;
}

bool App::Reload() { return LoadCachedList(); }
bool App::Cooldown() { return true; }

CachedEntry* App::FindCached(int wid) {
    for (size_t i = 0; i < cached_.size(); ++i)
        if (cached_[i].wid == wid) return &cached_[i];
    return NULL;
}

Session* App::CachedSession(CachedEntry* entry) {
    if (!entry || !entry->channel) return NULL;
    return entry->channel->GetSession();
}

Session* App::FindClientSession(int wid) {
    std::map<int, Session*>::iterator it = clients_.find(wid);
    if (it == clients_.end()) return NULL;
    Session* s = it->second;
    s->AddRef();
    return s;
}

void App::RegisterClient(int wid, Session* session) {
    if (!session) return;
    UnregisterClient(session);
    session->AddRef();
    clients_[wid] = session;
}

void App::UnregisterClient(Session* session) {
    if (!session) return;
    for (std::map<int, Session*>::iterator it = clients_.begin(); it != clients_.end(); ++it) {
        if (it->second == session) {
            it->second->Release();
            clients_.erase(it);
            return;
        }
    }
}

void App::MarkHelloOk(Session* session) {
    for (size_t i = 0; i < cached_.size(); ++i) {
        CachedEntry& e = cached_[i];
        if (e.channel && e.channel->session == session) { e.helloOk = true; return; }
    }
}

// =============================================================================================
// Port 1 — public client sessions
// =============================================================================================
bool ClientMgr::OnAccept(Session*) { return true; }

void ClientMgr::OnClose(Session* session) {
    LogWrite(1, L"CacheGateSessionHandler.h", 30,
             L"[cachegate session handler], on close, portid : %d",
             L"cachegate session handler", L"CacheGateSessionHandler::OnClose",
             session ? (int)session->portId : 0);
    if (session) app_->UnregisterClient(session);
}

bool ClientMgr::PacketHandler(Session* session, Packet* packet) {
    if (!session || !packet || !packet->current) return false;
    u16 cmd = blood::Packet_GetCommand(packet);
    int recvSize = (int)packet->current->size - 2;
    const u8* fields = packet->current->Fields();

    switch (cmd) {
    case 1: { // Hello
        u16 gotCmd = 0, ver = 0, econ = 0, wid = 0;
        short read = blood::Packet_Decompose(packet, "hhhh", &gotCmd, &ver, &econ, &wid);
        if (!read) {
            LogWrite(0, kHandlerFile, 0x17, L"[cg], Hello Recv, packet decompose fail",
                     kCG, kHandler);
            return false;
        }
        if (ver != kPacketCacheGateVersion) {
            LogWrite(0, kHandlerFile, 0x1f,
                     L"[cg], Hello Recv, Missmatch CurrPacketVersion:%d, RecvPacketVersion:%d, wid:%d, ipAddress:%s",
                     kCG, kHandler, kPacketCacheGateVersion, (int)ver, (int)wid, IpText(session));
            Session::SendFmt(session, "hh", 3, 5);
            return true;
        }
        if (econ != kEconomyPacketVersion) {
            LogWrite(0, kHandlerFile, 0x26,
                     L"[cg], Hello Recv, Missmatch EconomyPacketVersion EconomyPacketVersion:%d, RecvPacketVersion:%d, wid:%d, ipAddress:%s",
                     kCG, kHandler, kEconomyPacketVersion, (int)econ, (int)wid, IpText(session));
            Session::SendFmt(session, "hh", 3, 5);
            return true;
        }
        Session* old = app_->FindClientSession(wid);
        if (old) {
            u64 oldId = old->id;
            old->Release();
            LogWrite(0, kHandlerFile, 0x3f,
                     L"[cg], Hello Recv, Duplicate ServerID:%d, CurrSessionId:0x%.16I64X, NewSessionId:0x%.16I64X",
                     kCG, kHandler, (int)wid, oldId, session->id);
            Session::SendFmt(session, "hh", 3, 7);
            return true;
        }
        app_->RegisterClient(wid, session);
        Session::SendFmt(session, "h", 2); // HelloOK
        LogWrite(1, kHandlerFile, 0x44,
                 L"[cg], HelloOK Send, sessionId:0x%.16I64X, wid:%d, ipAddress:%s",
                 kCG, kHandler, session->id, (int)wid, IpText(session));
        return true;
    }
    case 2: // HelloOk (unexpected from a client)
        LogWrite(0, kHandlerFile, 0x58, L"[cg], unknow hello ok, wid:xx, ipAddress:%s",
                 kCG, kHandler, IpText(session));
        return false;
    case 3: { // HelloFail
        u16 cmd2 = 0, reason = 0;
        blood::Packet_Decompose(packet, "hh", &cmd2, &reason);
        LogWrite(0, kHandlerFile, 0x6f,
                 L"[cg], hellofail recv, ipAddress:%s, wid:%d, error-reason:%d",
                 kCG, kHandler, IpText(session), 0, (int)reason);
        return true;
    }
    case 4: { // Relay client -> cached
        u16 c2 = 0, dstWid = 0, srcWid = 0, f3 = 0;
        u64 tid = 0, f5 = 0;
        short read = blood::Packet_Decompose(packet, "hhhqhq", &c2, &dstWid, &srcWid, &tid, &f3, &f5);
        if (!read) {
            LogWrite(0, kHandlerFile, 0x81, L"[cg], relay recv, packet decompose fail",
                     kCG, kHandler);
            return false;
        }
        LogWrite(1, kHandlerFile, 0x8a,
                 L"[cg], relay recv, client(wid:%d) -> cached(wid:%d), tid:0x%.16I64X, recvDataSize:%d",
                 kCG, kHandler, (int)dstWid, (int)srcWid, tid, recvSize);
        CachedEntry* e = app_->FindCached(srcWid);
        Session* peer = e ? app_->CachedSession(e) : NULL;
        if (!peer) {
            Session::SendFmt(session, "hhhqhqh", 5, (int)configWid(app_), (int)dstWid,
                             tid, 0, (u64)0, 8);
            LogWrite(0, kHandlerFile, 0xc1,
                     L"[cg], relay fail, cachegate(wid:%d) -> client(wid:%d), tid:0x%.16I64X, reason:%d",
                     kCG, kHandler, (int)configWid(app_), (int)dstWid, tid, 8);
            return true;
        }
        Session::SendRawFields(peer, fields, (int)packet->current->size - 2);
        LogWrite(1, kHandlerFile, 0xab,
                 L"[cg], relay send, client(wid:%d) -> cached(wid:%d), tid:0x%.16I64X, sendDataSize:%d",
                 kCG, kHandler, (int)dstWid, (int)srcWid, tid, recvSize);
        peer->Release();
        return true;
    }
    case 5: // RelayFail
        LogWrite(0, kHandlerFile, 0xc8,
                 L"[cg], relay fail, cachegate(wid:%d) -> client(wid:%d), tid:0x%.16I64X, reason:%d",
                 kCG, kHandler, 0, 0, 0, 0);
        return true;
    case 9: { // FragmentRelay — same field layout as Relay
        u16 c2 = 0, dstWid = 0, srcWid = 0, f3 = 0;
        u64 tid = 0, f5 = 0;
        blood::Packet_Decompose(packet, "hhhqhq", &c2, &dstWid, &srcWid, &tid, &f3, &f5);
        LogWrite(1, kHandlerFile, 0xf0,
                 L"[cg], fragment relay recv, client(wid:%d) -> cached(wid:%d), tid:0x%.16I64X, recvDataSize:fragment",
                 kCG, kHandler, (int)dstWid, (int)srcWid, tid);
        CachedEntry* e = app_->FindCached(srcWid);
        Session* peer = e ? app_->CachedSession(e) : NULL;
        if (!peer) return true;
        Session::SendRawFields(peer, fields, (int)packet->current->size - 2);
        LogWrite(1, kHandlerFile, 0x102,
                 L"[cg], fragment relay send, client(wid:%d) -> cached(wid:%d), tid:0x%.16I64X, sendDataSize:fragment",
                 kCG, kHandler, (int)dstWid, (int)srcWid, tid);
        peer->Release();
        return true;
    }
    default:
        return true;
    }
}

// =============================================================================================
// Port 2 — cached channels
// =============================================================================================
bool CachedMgr::OnConnect(Session* session) {
    if (!session) return false;
    // Find the entry whose session this is.
    for (size_t i = 0; i < app_->cachedList().size(); ++i) {
        const CachedEntry& e = app_->cachedList()[i];
        if (e.channel && e.channel->session == session) {
            if (const_cast<CachedEntry&>(e).connectedLogged) {
                const_cast<CachedEntry&>(e).connectedLogged = false; // initial connect already logged
            } else {
                LogWrite(1, L"CacheDChannel.cpp", 66,
                         L"Session(%I64X), Cached channel reconnected",
                         L"cg", L"CacheDChannel::OnConnect", session->id);
            }
            Session::SendFmt(session, "hhhh", 1, kPacketCacheGateVersion,
                             kEconomyPacketVersion, e.wid);
            LogWrite(1, L"CacheDChannel.cpp", 80,
                     L"[cg], cached connect, hello send, wid:%d, ip:%s",
                     kCG, L"CacheDChannel::SendHello", e.wid, IpText(session));
            return true;
        }
    }
    return false;
}

void CachedMgr::OnClose(Session* session) {
    if (!session) return;
    u64 channelValue = 0;
    for (size_t i = 0; i < app_->cachedList().size(); ++i) {
        const CachedEntry& e = app_->cachedList()[i];
        if (e.channel && e.channel->session == session) {
            channelValue = (u64)e.wid;
            const_cast<CachedEntry&>(e).helloOk = false;
            break;
        }
    }
    LogWrite(1, L"CacheDChannel.cpp", 0x71,
             L"Session(%I64X), Cached channel(%I64X) trying to reconnect",
             L"cg", L"CacheDChannel::OnClose", session->id, channelValue);
}

bool CachedMgr::PacketHandler(Session* session, Packet* packet) {
    if (!session || !packet || !packet->current) return false;
    u16 cmd = blood::Packet_GetCommand(packet);
    int recvSize = (int)packet->current->size - 2;
    const u8* fields = packet->current->Fields();

    int wid = configWid(app_);
    for (size_t i = 0; i < app_->cachedList().size(); ++i) {
        const CachedEntry& e = app_->cachedList()[i];
        if (e.channel && e.channel->session == session) { wid = e.wid; break; }
    }

    switch (cmd) {
    case 2: // HelloOk
        app_->MarkHelloOk(session);
        LogWrite(1, kHandlerFile, 83,
                 L"[cg], hello ok, cached wid:%d, ipAddress:%s",
                 kCG, kHandler, wid, IpText(session));
        return true;
    case 3: { // HelloFail
        u16 c2 = 0, reason = 0;
        blood::Packet_Decompose(packet, "hh", &c2, &reason);
        LogWrite(0, kHandlerFile, 0x6b,
                 L"[cg], hellofail recv, ipAddress:%s, wid:%d, error-reason:%d",
                 kCG, kHandler, IpText(session), wid, (int)reason);
        return true;
    }
    case 4: { // Relay cached -> client
        u16 c2 = 0, dstWid = 0, srcWid = 0, f3 = 0;
        u64 tid = 0, f5 = 0;
        short read = blood::Packet_Decompose(packet, "hhhqhq", &c2, &dstWid, &srcWid, &tid, &f3, &f5);
        if (!read) {
            LogWrite(0, kHandlerFile, 0x88, L"[cg], relay recv, packet decompose fail",
                     kCG, kHandler);
            return false;
        }
        // On the cached side field1 is the cached (source) wid and field2 is the
        // destination client wid — confirmed by differential probe against the original.
        int clientWid = (int)srcWid;
        int cachedWid = (int)dstWid;
        LogWrite(1, kHandlerFile, 0x94,
                 L"[cg], relay recv, client(wid:%d) <- cached(wid:%d), tid:0x%.16I64X, recvDataSize:%d",
                 kCG, kHandler, clientWid, cachedWid, tid, recvSize);
        Session* peer = app_->FindClientSession(clientWid);
        if (!peer) {
            Session::SendFmt(session, "hhhqhqh", 5, clientWid, wid, tid, 0, (u64)0, 8);
            LogWrite(0, kHandlerFile, 0xc4,
                     L"[cg], relay fail, cachegate(wid:%d) -> cached(wid:%d), tid:0x%.16I64X, reason:%d",
                     kCG, kHandler, clientWid, cachedWid, tid, 8);
            return true;
        }
        Session::SendRawFields(peer, fields, (int)packet->current->size - 2);
        LogWrite(1, kHandlerFile, 0xaf,
                 L"[cg], relay send, client(wid:%d) <- cached(wid:%d), tid:0x%.16I64X, sendDataSize:%d",
                 kCG, kHandler, clientWid, cachedWid, tid, recvSize);
        peer->Release();
        return true;
    }
    case 5: // RelayFail
        LogWrite(0, kHandlerFile, 0xd0,
                 L"[cg], relay fail, cachegate(wid:%d) -> cached(wid:%d), tid:0x%.16I64X, reason:%d",
                 kCG, kHandler, wid, 0, 0, 0);
        return true;
    case 9: { // FragmentRelay
        u16 c2 = 0, dstWid = 0, srcWid = 0, f3 = 0;
        u64 tid = 0, f5 = 0;
        blood::Packet_Decompose(packet, "hhhqhq", &c2, &dstWid, &srcWid, &tid, &f3, &f5);
        int clientWid = (int)srcWid;
        int cachedWid = (int)dstWid;
        LogWrite(1, kHandlerFile, 0x104,
                 L"[cg], fragment relay recv, client(wid:%d) <- cached(wid:%d), tid:0x%.16I64X, recvDataSize:fragment",
                 kCG, kHandler, clientWid, cachedWid, tid);
        Session* peer = app_->FindClientSession(clientWid);
        if (!peer) return true;
        Session::SendRawFields(peer, fields, (int)packet->current->size - 2);
        LogWrite(1, kHandlerFile, 0x116,
                 L"[cg], fragment relay send, client(wid:%d) <- cached(wid:%d), tid:0x%.16I64X, sendDataSize:fragment",
                 kCG, kHandler, clientWid, cachedWid, tid);
        peer->Release();
        return true;
    }
    default:
        return true;
    }
}

} // namespace cachegate



