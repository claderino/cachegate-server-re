#include "CacheGateConfig.h"
#include "../BloodLib/Log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <shlwapi.h>

namespace cachegate {

using blood::LogWrite;

namespace {

bool IsXmlFile(const wchar_t* p) {
    if (!p) return false;
    size_t n = wcslen(p);
    return n >= 4 && _wcsicmp(p + n - 4, L".xml") == 0;
}

// The original reads the config as an XML file through XmlReader. We accept the same
// name='...' value='...' option pairs by scanning the text, which is byte-equivalent
// for the shipped config (single-quoted attributes, one option per line).
const wchar_t* FindOptionValue(const std::wstring& text, const wchar_t* name) {
    const wchar_t* cursor = text.c_str();
    for (;;) {
        const wchar_t* p = StrStrIW(cursor, L"name=");
        if (!p) return NULL;
        const wchar_t* q = p + 5;
        while (*q == L' ' || *q == L'\t') ++q;
        wchar_t quote = *q;
        if (quote == L'\'' || quote == L'"') {
            ++q;
            const wchar_t* start = q;
            while (*q && *q != quote) ++q;
            if (*q && (size_t)(q - start) == wcslen(name) &&
                _wcsnicmp(start, name, wcslen(name)) == 0) {
                const wchar_t* v = StrStrIW(q, L"value=");
                if (v) {
                    v += 6;
                    while (*v == L' ' || *v == L'\t') ++v;
                    if (*v == L'\'' || *v == L'"') return v + 1;
                }
            }
            cursor = q + 1;
        } else {
            cursor = p + 1;
        }
    }
}

std::wstring GetString(const std::wstring& text, const wchar_t* name, const wchar_t* fallback) {
    const wchar_t* v = FindOptionValue(text, name);
    if (!v) return fallback ? fallback : L"";
    std::wstring out;
    while (*v && *v != L'\'' && *v != L'"') out.push_back(*v++);
    return out;
}

int GetInt(const std::wstring& text, const wchar_t* name, int fallback) {
    const wchar_t* v = FindOptionValue(text, name);
    if (!v) return fallback;
    wchar_t buffer[64];
    size_t n = 0;
    while (v[n] && v[n] != L'\'' && v[n] != L'"' && n < 63) { buffer[n] = v[n]; ++n; }
    buffer[n] = 0;
    return n ? (int)_wcstoi64(buffer, NULL, 10) : fallback;
}

} // anonymous namespace

Config::Config()
    : workerThread_(0), dumpType_(2), maxCachedSessionCount_(1000),
      maxPublicSessionCount_(100), publicPort_(20800), wid_(10060) {}

bool Config::Load(const wchar_t* pathOrDir) {
    wchar_t file[MAX_PATH * 2];
    if (!pathOrDir || !*pathOrDir) {
        wcscpy_s(file, L"cachegate.config.xml");
    } else if (IsXmlFile(pathOrDir)) {
        wcsncpy_s(file, pathOrDir, _TRUNCATE);
    } else {
        _snwprintf_s(file, _countof(file), _TRUNCATE, L"%s\\%s", pathOrDir, L"cachegate.config.xml");
    }
    FILE* fp = NULL;
    if (_wfopen_s(&fp, file, L"rb") != 0 || !fp) return false;
    char bytes[0x8000];
    size_t n = fread(bytes, 1, sizeof(bytes) - 1, fp);
    fclose(fp);
    bytes[n] = 0;
    int wideLen = MultiByteToWideChar(CP_UTF8, 0, bytes, (int)n, NULL, 0);
    std::wstring text;
    text.resize((size_t)wideLen);
    if (wideLen > 0)
        MultiByteToWideChar(CP_UTF8, 0, bytes, (int)n, &text[0], wideLen);

    rootPath_ = GetString(text, L"root-path", NULL);
    logPath_ = GetString(text, L"log-path", NULL);
    configPath_ = GetString(text, L"config-path", NULL);
    if (!configPath_.empty() && configPath_[configPath_.size() - 1] != L'\\')
        configPath_.push_back(L'\\');
    workerThread_ = GetInt(text, L"worker-thread", 0);
    dumpType_ = GetInt(text, L"dump-type", 2);
    maxCachedSessionCount_ = GetInt(text, L"max-cached-session-count", 1000);
    maxPublicSessionCount_ = GetInt(text, L"max-public-session-count", 100);
    publicPort_ = (unsigned short)GetInt(text, L"public-port", 20800);
    wid_ = GetInt(text, L"wid", 10060);
    return true;
}

void Config::PrintAll() const {
    const wchar_t* tag = L"cachegate config";
    LogWrite(1, L"DaemonConfig.cpp", 132, L"[%s], ==== %s ====", tag, L"path");
    LogWrite(1, L"DaemonConfig.cpp", 156, L"[%s], %s : %s", tag, L"root-path", rootPath_.c_str());
    LogWrite(1, L"DaemonConfig.cpp", 156, L"[%s], %s : %s", tag, L"log-path", logPath_.c_str());
    LogWrite(1, L"DaemonConfig.cpp", 156, L"[%s], %s : %s", tag, L"config-path", configPath_.c_str());
    LogWrite(1, L"DaemonConfig.cpp", 132, L"[%s], ==== %s ====", tag, L"system configuration");
    LogWrite(1, L"DaemonConfig.cpp", 141, L"[%s], %s : %d", tag, L"worker-thread", workerThread_);
    LogWrite(1, L"DaemonConfig.cpp", 141, L"[%s], %s : %d", tag, L"dump-type", dumpType_);
    LogWrite(1, L"DaemonConfig.cpp", 141, L"[%s], %s : %d", tag, L"max-cached-session-count", maxCachedSessionCount_);
    LogWrite(1, L"DaemonConfig.cpp", 141, L"[%s], %s : %d", tag, L"max-public-session-count", maxPublicSessionCount_);
    LogWrite(1, L"DaemonConfig.cpp", 132, L"[%s], ==== %s ====", tag, L"network configuration");
    LogWrite(1, L"DaemonConfig.cpp", 141, L"[%s], %s : %d", tag, L"public-port", (int)publicPort_);
    LogWrite(1, L"DaemonConfig.cpp", 132, L"[%s], ==== %s ====", tag, L"economy service configuration");
    LogWrite(1, L"DaemonConfig.cpp", 141, L"[%s], %s : %d", tag, L"wid", wid_);
}

} // namespace cachegate
