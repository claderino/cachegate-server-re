# CacheGate release (reconstructed build)

Drop-in replacement for the production install `D:\service\CacheGate\bin`
(NCSoft Blade & Soul CacheGate, x64, build 0.0.210.400, Garena `210GRN`).

## Layout

```
release/
  bin/
    CacheGate.exe            <- reconstructed C++17 build (see ../src)
    cachegate.config.xml     <- BYTE-IDENTICAL copy of the production config
    bsConsole_sv64.dll       <- original companion DLL (production copy)
    XmlReader_sv64.dll, dbghelp.dll, GeoData_sv64.dll, ggauth64_53.dll,
    ncguardserver64.dll, StsMsgSrv64.dll
    console_launch.exe       <- AllocConsole wrapper (the daemon needs a console)
    start.bat                <- start.bat [--conf=<dir>]
  config/cached-list.config.xml <- BYTE-IDENTICAL copy of the production cached list
  log/                       <- daemon writes logs here when pointed at a private config
  data/                      <- unused (CacheGate has no DB; it is a pure relay)
```

## Run

```bat
cd C:\serverside_re\cachegate\release\bin
start.bat                       :: production config (public port 20800, cached 127.0.0.1:20202)
start.bat --conf=<dir>          :: custom config dir (e.g. tests on offset ports)
CacheGate.exe --version         :: prints the component/version table in any mode
```

The daemon reads `<conf>\cachegate.config.xml`, connects to every `<cached>` in
`<conf>\cached-list.config.xml` on its `economy-port`, performs the cmd=1 hello handshake
and relays cmd=4/9 packets between public clients and cached servers. With no console it
takes service mode (as the original does); `--text` selects text console mode.

## Safety

The shipped config uses absolute `D:\...` paths exactly like the production install, so it
self-locates only in the production layout. For local testing use a private config with
offset ports (see `../../tests/diff_e2e.ps1`); never point a test instance at the production
ports 20800/20202. No credentials are stored in this repository.
