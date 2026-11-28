// CacheGate configuration — the original cachegate.config.xml options.
#pragma once
#include <winsock2.h>
#include <windows.h>
#include <wchar.h>
#include <string>

namespace cachegate {

class Config {
public:
    Config();
    bool Load(const wchar_t* pathOrDir);
    void PrintAll() const;

    const std::wstring& RootPath() const { return rootPath_; }
    const std::wstring& LogPath() const { return logPath_; }
    const std::wstring& ConfigPath() const { return configPath_; }
    int WorkerThread() const { return workerThread_; }
    int DumpType() const { return dumpType_; }
    int MaxCachedSessionCount() const { return maxCachedSessionCount_; }
    int MaxPublicSessionCount() const { return maxPublicSessionCount_; }
    unsigned short PublicPort() const { return publicPort_; }
    int Wid() const { return wid_; }

private:
    std::wstring rootPath_;
    std::wstring logPath_;
    std::wstring configPath_;
    int workerThread_;
    int dumpType_;
    int maxCachedSessionCount_;
    int maxPublicSessionCount_;
    unsigned short publicPort_;
    int wid_;
};

} // namespace cachegate
