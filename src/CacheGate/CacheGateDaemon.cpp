// CacheGate process entry and daemon life cycle.
// Original: economy/cachegate/CacheGate.cpp (0.0.210.400) + source/Daemon.cpp.
#include "../BloodLib/Daemon.h"
#include "../BloodLib/Log.h"
#include "../BloodLib/Network.h"
#include "../BloodLib/Thread.h"
#include "CacheGateConfig.h"
#include "CacheGateApp.h"

#include <stdio.h>
#include <wchar.h>

namespace cachegate {

class CacheGateDaemon : public blood::Daemon {
public:
    CacheGateDaemon() : logFile_(NULL), app_(NULL) {}
    ~CacheGateDaemon() override { shutdown(); }

    const wchar_t* GetServiceName() override { return L"BnS CacheGate"; }
    const wchar_t* GetLogTag() override { return L"cacheGate"; }
    const wchar_t* GetName() override { return L"Blade&Soul OuterWorld CacheGate"; }
    const wchar_t* GetDescription() override { return L"Blade&Soul OuterWorld CacheGate"; }
    int GetWorkerThreadCount() override { return config_.WorkerThread(); }

    bool initLog() override;
    bool initialize() override;
    bool initNetwork() override;
    bool onStart() override;
    void shutdown() override;
    bool reload(const wchar_t* what, int kind) override;
    bool cooldown() override;
    void setStatus(int status) override;

private:
    Config config_;
    blood::LogFile* logFile_;
    App* app_;
};

void CacheGateDaemon::setStatus(int status) {
    blood::Console* console = GetConsole();
    if (console) console->SetState(status);
}

bool CacheGateDaemon::initLog() {
    if (!config_.Load(ConfigPath())) return false;
    if (!config_.RootPath().empty()) SetCurrentDirectoryW(config_.RootPath().c_str());
    logFile_ = new blood::LogFile(GetLogTag(), config_.LogPath().c_str(),
                                 StartTime(), GetCurrentProcessId());
    blood::Log* log = GetLog();
    if (log && !log->AddMedia(logFile_)) return false;
    blood::LogMedia* consoleMedia = dynamic_cast<blood::LogMedia*>(GetConsole());
    if (log && consoleMedia && !log->AddMedia(consoleMedia)) return false;
    blood::CrashHandler_Init(config_.LogPath().c_str(), config_.DumpType());
    return true;
}

namespace {
// The original's IO worker tears a session down (OnClose / Close / RemoveFromPort) when a
// completion fails, e.g. on a clean peer disconnect (recv zero). Install that handler before
// Network::Initialize creates the workers.
bool FailedEventHandler(blood::EventObject* obj, OVERLAPPED* ov) {
    blood::Session* session = dynamic_cast<blood::Session*>(obj);
    if (session) session->OnFailedEvent(ov);
    return true;
}
} // anonymous namespace

bool CacheGateDaemon::initialize() {
    config_.PrintAll();
    blood::Network* net = blood::Network::Instance();
    if (!net) net = blood::Network::Create();
    if (net) net->SetFailedEventHandler(&FailedEventHandler);
    app_ = new App(&config_);
    return app_->Initialize();
}

bool CacheGateDaemon::initNetwork() { return app_ && app_->InitNetwork(); }

bool CacheGateDaemon::onStart() {
    // The original keeps the bsConsole caption "BnS Console" (confirmed by enumerating
    // the live window after a no-argument double-click), so restore it after the
    // framework's generic "tag name" title in Daemon::run.
    if (GetConsole()) GetConsole()->SetTitle(L"BnS Console");
    return true;
}

void CacheGateDaemon::shutdown() {
    if (app_) {
        app_->Shutdown();
        delete app_;
        app_ = NULL;
    }
    blood::Network* network = blood::Network::Instance();
    if (network) network->Finalize();
    delete logFile_;
    logFile_ = NULL;
}

bool CacheGateDaemon::reload(const wchar_t*, int) { return app_ && app_->Reload(); }
bool CacheGateDaemon::cooldown() { return app_ && app_->Cooldown(); }

} // namespace cachegate

int wmain(int argc, wchar_t** argv) {
    cachegate::CacheGateDaemon daemon;
    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], L"--version") == 0) {
            wprintf(L"%s\n", L"Blade&Soul OuterWorld CacheGate");
            wprintf(L"%s %s %s / PlatformBinary server %s\n",
                    L"CacheGate", L"service", daemon.Version(), L"0.0.210.359");
            wprintf(L"packet cachegate %d.0\n", 4);
            wprintf(L"lib xmlreader %s.0\n", L"13");
            return 0;
        }
    }
    return blood::DaemonMain(&daemon, argc, argv);
}
