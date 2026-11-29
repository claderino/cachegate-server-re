# SUGGESTIONS — general technique notes from the CacheGate reconstruction

Lessons that saved (or would have saved) time on `CacheGate.exe 0.0.210.400`. Most apply to
any packed NCSoft Blade & Soul daemon in `D:\service\<Module>\bin\`. Concrete paths come from
`C:\serverside_re\cachegate`; reuse the *technique*, re-derive the *values* for your module.

---

## 1. Safety first (never violate)

- `D:\service\` is **read-only**. Read configs/binaries/logs, never run/stop/write there.
  The production daemon stays alive on its production ports.
- Never bind production ports. Use an offset for **both** instances (here: original copy
  20810 / 20212, reconstruction 20820 / 20222; production 20800 / 20202).
- Dump the live process **read-only** (`OpenProcess(QUERY_INFORMATION|VM_READ)` +
  `ReadProcessMemory`), or run a *private copy* with a rewritten config.
- Kill only test processes, identified by PID **and path** (`Get-Process | Where Path -like
  '<workdir>\analysis\*'`; for Python peers match `CommandLine -like '*fake_peer.py*'`).
- Ship placeholder configs (`value='0'`) in source; deploy the byte-identical production
  config in `release/` only. No credentials in git.

## 2. Pick the right sibling framework *before* decompiling

Check `Get-FileHash` across sibling EXEs: identical hashes mean a copy of an existing
reconstruction may transfer wholesale (fix config/build paths and re-verify claims).

For a **gateway/relay**, the `marketdealeragent` BloodLib is a better base than the `cache`
one: it has both a listening port **and** outgoing sessions (`Network::OpenPort(id, 0, ...)`,
`Port::CreateOutgoingSession`, `Session::ConnectTo`). The `cache` framework only listens;
using it would have required reimplementing the outgoing path. Copy just `src/BloodLib/*`
from the chosen sibling; keep one copy per module.

## 3. Packed PE → loadable image

1. `pefile` triage: packed sections have `SizeOfRawData == 0`; note imports. CacheGate had
   **no `odbc32`, no `ConnectEx`** — that alone established "pure relay, no DB".
2. Retarget `dump_process.py`: change the module name **and** the output EXE name.
   PowerShell `-replace` is **case-insensitive** by default — replacing `CacheDaemon.exe`
   also changed the lowercase comparison string and made "main module not found". Edit
   literal strings with the edit tool instead of a case-insensitive regex.
3. Ghidra headless with the sibling's `run_ghidra.ps1`, `ApplyNames.java`, `ExportDecomp.java`
   (set `JAVA_HOME` to the bundled JDK). 742 functions took a few minutes in background.

## 4. From decompilation to behaviour

- `analysis/findxref.py '<string>'` maps original log/format strings to function RVAs —
  the fastest way to identify handlers. Then `analysis/showfn.py <RVA>` for the body.
- Extract **wide** strings too (`(?:[\x20-\x7e]\x00){5,}`); almost all log formats are UTF-16.
- Recover command tables from the dumped image, not from decompilation: scan for 8-byte
  little-endian pointers to candidate handler RVAs. A cluster of consecutive pointers
  (e.g. 0x36268..0x362A8) is the table; the neighbouring wide strings are the command names.
- Keep original `__FILE__`, line, level, tag and format verbatim in every LOG call. That is
  what makes normalized log diffs meaningful.

## 5. Wire protocol: probe, don't guess

Static formats were ambiguous (`hhhqhq` with a count parameter). A private copy + fake peers
settled everything in minutes:

- `tests/fake_cached.py`: accepts connections, logs raw hex, optionally sends scripted
  replies (support a `#ALL` burst mode — sending candidate command IDs 2..12 in one burst
  identified HelloOk/HelloFail/Relay/RelayFail by their log lines in a single run).
- `tests/probe_client.py` / `tests/e2e_client.py` / `tests/edge_client.py`: raw packet scripts
  with JSON output for byte-for-byte comparison.
- **Compose packets in Python with `struct.pack`, never by hand-typing hex.** A hand-typed
  relay packet was 29 bytes while its size field said 30; the original silently dropped it
  and the log stayed empty. `struct.pack('<HHQHQ', ...)` removes that whole class of bug.
- Field direction is not symmetric: on the client port field1=client-wid, field2=cached-wid;
  on the cached port field1=cached-wid, field2=client-wid. Send a deliberately "wrong" packet
  and read the original's error log to learn which field it looks up.
- Relay forwarding is byte-identical: `Session::SendRawFields(peer, packet->Fields(), size-2)`.
  No need to re-compose.
- `Session::SendFmt(s, "hh", cmd, value)` — an extra `h` in the format consumes an uninitialised
  vararg and appends two garbage bytes to the reply. Match the field count exactly.

## 6. Differential harness before changing source

`tests/diff_e2e.ps1` starts original copy and reconstruction on offset ports with identical
fake peers, runs core + edge scenarios, compares JSON replies and normalized logs, and
prints `WIRE_REPLIES_IDENTICAL`, `EDGE_REPLIES_IDENTICAL`, `LOG_DIFF_LINES`.

- Snapshot logs **after the core scenario** and sleep ~1 s: edge scenarios add
  original-specific teardown records and socket-close records land slightly late.
- Normalize timestamps/PIDs/pointers/session IDs/ports/run paths, but compare file names,
  line numbers, levels, tags and text **verbatim**.
- Exclude inputs that crash the original (cmd=99 caused ACCESS_VIOLATION) — a crash is not a
  feature to reproduce. Document it instead.
- If your framework's failed-event teardown path is unstable on recycled sessions, return
  `true` from the packet handler after emitting a rejection reply; the wire reply stays
  identical and the daemon survives. The teardown log lines then differ — note that openly.

## 7. `main.cpp` / CLI details that are easy to miss

- `--version` is parsed **before** console creation; everything else only when
  `GetConsoleWindow() != NULL`. No console → service mode. Do not add a headless `--help`.
- Version is read from the PE resource: add a `version.rc` with `0,0,210,400` and link it
  (`rc.exe` needs `/I` for the SDK `include`, `um` **and** `shared` dirs). Check the original
  subsystem with `pefile` (CacheGate: 3 = CONSOLE) and use the same in `link.exe`.
- Build: compile with `/c` into objects, compile the RC, link **once** (linking twice
  duplicates symbols). Refresh `release/bin/*.exe` after every source fix and compare hashes.

## 8. Double-click / window-console comparison

- Spawn with `subprocess.Popen([exe], creationflags=subprocess.CREATE_NEW_CONSOLE)` and
  **no arguments** — that is the Explorer double-click equivalent. From this harness a plain
  `& exe` has no console and silently takes service mode; `Start-Process -WindowStyle Hidden`
  is fine for `--text` runs but not for a visual comparison.
- Each exe directory needs its own config for a no-argument run (no `--conf=`). Copy the
  private test config into the exe dir.
- Capture with `PrintWindow(hwnd, hdc, PW_RENDERFULLCONTENT)` via ctypes
  (`tests/capture_window_pw.py` from a sibling). Compare title, size, control rows and log
  text — not pixels. A rebuilt/DLL-mismatched console differs in font metrics by a few px.
- **bsConsole ABI trap:** the original DLL may crash on `EnqueueLogRecord` with the sibling's
  `LogBuffer` layout, and the sibling's rebuilt DLL has a completely different control strip.
  If that happens, draw the window natively (Win32 controls + WM_PAINT) using the captured
  screenshot as the spec. Show `<timestamp>,<message>` only — the window omits the
  `file,line,(level),` prefix that the log file contains.
- The original's caption may be nondeterministic (`BnS Console` vs `<name> <version>`
  across runs). Do not chase it; record both observations.
- Redirect stdout/stderr of background helper processes. A child inheriting the shell's
  output handle makes the harness wait forever even after the script's logic finishes.

## 9. Environment / process gotchas

- Multiple fake-peer processes can bind the same port because of `SO_REUSEADDR`; two servers
  with different reply files then steal each other's connections. Kill **all** by command
  line before starting a test, and verify with `Get-CimInstance Win32_Process`.
- PowerShell has no heredocs/`&&`/`||`/`grep`; use the write/edit tools for files,
  `Select-String`, and `$env:PYTHONIOENCODING='utf-8'` before Python.
- `Get-ChildItem ... | Filter` is invalid; use `-Filter`. Avoid `Select-Object -First N` on a
  Python pipeline whose later work matters — it closes stdout and kills the script early.

## 10. Delivery / GitHub

- Follow sibling conventions: `SUMMARY.md`, `analysis/verification.md`, `tests/`, `release/`
  with `bin/`, `config/`, `data/`, `log/`, `README.md`, `start.bat`, `console_launch.exe`.
- `.gitignore` build intermediates, Ghidra project, memory dumps, DLL/EXE copies of the
  original, logs/dumps and test output — but commit the **reconstructed** release EXE.
- Check sibling remotes (`git remote -v`) and use
  `gh repo create <owner>/<module>-server-re --public --source=. --remote=origin --push`.
- Verify the push with `git ls-remote origin HEAD`, not just a local commit.
