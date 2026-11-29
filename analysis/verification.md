# CacheGate reconstruction — verification

All tests used **private copies** of the original binary and **offset ports**.
`D:\service\CacheGate` was never run, stopped or modified; the production CacheGate
(PID 27136) stayed alive throughout. No production port (20800 / 20202) was bound by a
test process.

## Evidence (latest run, `tests/diff_e2e.ps1`)

```
orig pid=22684  ours pid=23288
WIRE_REPLIES_IDENTICAL = True
EDGE_REPLIES_IDENTICAL = True
LOG_DIFF_LINES = 0
```

The full command output is saved in `analysis/diff_run.txt`; the normalized logs are
`analysis/diff_norm_orig.txt` / `analysis/diff_norm_ours.txt`; the raw packet reports are
`analysis/diff_e2e_orig.json` / `analysis/diff_e2e_ours.json` and
`analysis/diff_edge_orig.json` / `analysis/diff_edge_ours.json`.

| check | result | evidence |
|---|---|---|
| `--version` | byte-identical, 4 lines | `analysis/orig_version.txt` vs `analysis/our_version.txt` (`Compare-Object` empty) |
| listener | both listen only on test ports | `Get-NetTCPConnection`: 20810 (orig copy), 20820 (ours); production 20800 PID 27136 untouched |
| client Hello | reply `04 00 02 00` (both) | `diff_e2e_*.json` |
| Relay client->cached | forwarded bytes identical | `diff_orig_cached.log` / `diff_ours_cached.log` |
| Relay cached->client | reply `1e 00 04 00 79 1e 4c 27 02 ... 61 62 63 64` (both) | `diff_e2e_*.json` |
| bad packet version | `06 00 03 00 05 00` (both) | `diff_edge_*.json` `bad_ver` |
| bad economy version | `06 00 03 00 05 00` (both) | `diff_edge_*.json` `bad_econ` |
| relay to unknown cached | RelayFail `1c 00 05 00 4c 27 4c 27 07 ... 08 00` (both) | `diff_edge_*.json` `relay_unknown_cached` |
| short packet | no reply, no crash (both) | `diff_edge_*.json` `short_packet` |
| duplicate wid | HelloFail `06 00 03 00 07 00` (both) | `diff_edge_*.json` `duplicate_wid` |
| startup + relay + teardown logs | 0 differences after normalization | `diff_norm_*.txt` |
| release exe | identical to build output (same SHA-256) | `Get-FileHash` on both |
| release folder smoke test | release exe listens on 20830, connects to fake cached 20232, sends hello `0a 00 01 00 04 00 0a 00 79 1e` and replies `04 00 02 00` to a client hello | `analysis/release_smoke/` (stdout/fake logs) |
| double-click (no args, window console), 2 minutes | 24 log records each; same records, one ordering hunk from async handshake timing | `analysis/doubleclick_final2.txt`, `analysis/doubleclick/log_diff.txt` |
| double-click window | same 1024x480 outer size, same title in runs where the original uses its DLL default, same control rows, log pane and status text; small font/spacing differences remain | `analysis/doubleclick/orig_120s.png` vs `ours_120s.png` |

## Normalization

`tests/normalize_logs.py` strips wall-clock timestamps, PIDs, 64-bit pointers, session
ids, ports, run paths and loading time. Source file names, line numbers, levels, tags and
all message text are compared verbatim.

## Reproduce

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File C:\serverside_re\cachegate\tests\diff_e2e.ps1
```

It kills only its own test processes, starts two fake cached peers (20212 / 20222),
starts the original copy on 20810 and the reconstruction on 20820, runs the client
scenarios, compares replies and logs, and stops the test processes again.

## Double-click / window-console notes

`python tests/doubleclick_compare.py 120` launches both executables with **no arguments**
and `CREATE_NEW_CONSOLE` (the Explorer double-click equivalent), with private configs in
each exe directory and identical fake cached peers. It captures both windows at 5 s and
120 s with `PrintWindow`, then compares normalized logs.

The original's caption is nondeterministic: across runs it is either the bsConsole
default `BnS Console` or `Blade&Soul OuterWorld CacheGate 0.0.210.400`; our window uses
`BnS Console`. The log pane, counters row, checkbox/filter row, command buttons and status
bar are laid out to match the captured original, but because the original DLL's
`EnqueueLogRecord` ABI is incompatible with this framework's `LogBuffer` (it crashes on
the first record), our window is drawn natively. Text font metrics and a few control
offsets differ by a few pixels — visually close, not pixel-identical.

## Known deviations / limitations

- Unknown commands (e.g. cmd=99) crash the **original** with ACCESS_VIOLATION
  (`analysis/orig_run/log/fatal/...`); the reconstruction ignores them. Excluded from the
  differential suite because a crash is not a feature to reproduce.
- Rejected-session teardown logs (after HelloFail/RelayFail) differ from the original;
  the reconstruction deliberately keeps the session alive instead of using the
  framework's failed-event teardown, which was unstable on recycled sessions. The
  observable wire replies are identical.
- The framework's `test, reconnect` line prints the remote port while the original
  prints the local socket port; pointers/session ids necessarily differ between runs.
- FragmentRelay (cmd=9) was implemented from the recovered format string and handler
  decompilation but was not exercised by the wire suite.
- No production DB is involved (CacheGate has no ODBC import).
