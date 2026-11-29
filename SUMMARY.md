# CacheGate reconstruction — SUMMARY

## What the original is

`D:\service\CacheGate\bin\CacheGate.exe` (NCSoft Blade & Soul, Garena `210GRN`, x64,
version 0.0.210.400, VS2010 CRT, custom `.bns0/.bns1` packed PE) is the economy
**gateway/relay**. It has no database and no GameGuard dependency: it opens one public
listener (config `public-port`, production 20800), connects out to every world in
`cached-list.config.xml` on its `economy-port` (production 127.0.0.1:20202), performs a
cmd=1 hello handshake with each peer, and relays cmd=4/9 packets both ways. Publisher/world
id is 7801 for the cached peer; the gateway's own wid is 10060.

## How it was reverse engineered

1. On-disk PE triage (`pefile`): packed sections, import table (no `odbc32`, no
   `ConnectEx`; plain `connect`/`WSASend`/`WSARecv` + IOCP), version resource.
2. Read-only `ReadProcessMemory` dump of the live production process (PID 27136) rebuilt
   into `analysis/mem/CacheGate.mem.exe` (`analysis/dump_process.py`). Production was never
   stopped, modified or written to.
3. Ghidra 12.2 headless decompilation (742 functions) into `analysis/decomp/unknown.c`,
   with a discovered-function table in `analysis/functions_discovered.tsv`.
4. Command/handler table recovered from the dumped image at RVA `0x36268` (cmd 1..9):
   `Hello`, `HelloOk`, `HelloFail`, `Relay`, `RelayInvalid`, `RelayFail`, `FragmentRelay`.
   All wide log strings and format strings were extracted and their call sites located.
5. `--version` captured from a **private copy** (exact oracle).
6. Wire protocol recovered by differential probing of a private copy on offset ports
   (20810 / cached 20212) with Python fake peers: `analysis/orig_run`,
   `tests/fake_cached.py`, `tests/probe_client.py`, `tests/e2e_client.py`.

## Wire protocol (confirmed byte-for-byte)

All packets are LE `[u16 total-size][u16 command][fields...]`.

| cmd | name | body | direction |
|---|---|---|---|
| 1 | Hello | `u16 packetVer=4`, `u16 economyVer=10`, `u16 wid` | both |
| 2 | HelloOk | none (client side) / arbitrary (cached side) | both |
| 3 | HelloFail | `u16 reason` (5=version mismatch, 7=duplicate wid) | gateway -> client |
| 4 | Relay | `u16 dstWid`, `u16 srcWid`, `u64 tid`, `u16`, `u64`, payload... | both |
| 5 | RelayFail | relay header + `u16 reason` (8=no route) | both |
| 9 | FragmentRelay | same field layout as Relay | both |

A gateway->cached Hello observed on the wire: `0a 00 01 00 04 00 0a 00 79 1e`.
The gateway replies to a client Hello with `04 00 02 00`. Relayed packets are forwarded
byte-identically; the original's `hhhqhq` decompose format is 2+2+8+2+8 = 22 bytes.

## Reconstruction layout (`C:\serverside_re\cachegate`)

- `src/BloodLib` — the proven IOCP/network/config/log framework reused from the
  already-reconstructed `marketdealeragent` sibling (it has both listening ports and
  outgoing `ConnectTo` sessions, exactly what CacheGate needs).
- `src/CacheGate` — `CacheGateConfig` (option parser + `DaemonConfig.cpp` log lines),
  `CacheGateApp` (cached list, two ports, hello/relay handlers, `CacheDChannel.cpp` /
  `CacheGateSessionHandler.cpp` log strings), `CacheGateDaemon` (CLI, service life cycle,
  exact version output) and `version.rc` (0.0.210.400 resource so `Version()` matches).
- `build.bat` — MSVC 14.44 `/MT /O2 /std:c++17`, compiles all sources, compiles the
  version resource, links `build/CacheGate.exe`.
- `release/` — ready-to-run folder: reconstructed exe, byte-identical production configs,
  the DLLs actually used, `console_launch.exe` and `start.bat`.
- `tests/` — fake cached peer, raw/e2e/edge clients, normalized log diff and
  `diff_e2e.ps1` (one command runs both the original copy and the reconstruction on
  offset ports and compares wire replies and logs).

Run: `build/CacheGate.exe [--text] [--conf=<dir>]`; `--version` prints the version table.

## Verification

See `analysis/verification.md`. Highlights:

- `--version`: byte-identical to the original (4 lines).
- Wire replies: byte-identical for Hello, Relay in both directions, RelayFail, version
  mismatch, bad economy version, duplicate wid and unknown cached wid.
- Startup + teardown logs: identical after normalization (timestamps/PIDs/pointers/ports).
- No production port bound, no production data modified.

## Known deviations

- The original crashes (ACCESS_VIOLATION) on an unknown command (e.g. cmd=99); the
  reconstruction ignores unknown commands instead. This is an original bug, not a feature.
- The framework's `test, reconnect` record shows the remote port while the original shows
  the local socket port; pointer/session-id values always differ between runs.
- Log record ordering of the cached-channel `connect` line can differ because the
  handshake completion is asynchronous in both binaries.
- The original dynamically loads `bsConsole_sv64.dll`/`XmlReader_sv64.dll`. The
  reconstruction parses XML directly. In window (double-click) mode its console is drawn
  natively to reproduce the original's 1024x480 layout, because the original DLL's
  `EnqueueLogRecord` ABI is incompatible with this framework's `LogBuffer` (it crashes on
  the first debug record) and the sibling's rebuilt DLL has a visibly different control
  strip. The same DLLs are still shipped in `release/` for layout parity.
- The original's window caption is nondeterministic (`BnS Console` or
  `Blade&Soul OuterWorld CacheGate 0.0.210.400` across runs); ours uses `BnS Console`.

## Safety

`D:\service` was read-only throughout. The production CacheGate (PID 27136) was left
running. Tests used offset ports (20810/20820 public, 20212/20222 cached) and private
copies of the original binary; no production port was bound and no production DB exists
for this module.
