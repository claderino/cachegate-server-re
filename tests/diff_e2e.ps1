# Differential E2E: run a private copy of the original CacheGate and our reconstruction
# on offset ports with identical fake cached peers, then compare wire replies and logs.
# The production D:\service install is never run, stopped or modified.
param([switch]$KeepRunning)

$ErrorActionPreference = 'Stop'
$root = 'C:\serverside_re\cachegate'
$py = 'python'
$env:PYTHONIOENCODING = 'utf-8'

function Stop-TestProcesses {
    Get-Process CacheGate -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -like "$root\analysis\*" } |
        ForEach-Object { Stop-Process -Id $_.Id -Force -ErrorAction SilentlyContinue }
    Get-CimInstance Win32_Process -Filter "name='python.exe'" |
        Where-Object { $_.CommandLine -like '*fake_cached.py*' } |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
    Start-Sleep -Milliseconds 500
}

Stop-TestProcesses
Remove-Item "$root\analysis\diff_*.log" -Force -ErrorAction SilentlyContinue
Remove-Item "$root\analysis\diff_*.json" -Force -ErrorAction SilentlyContinue
Remove-Item "$root\analysis\diff_norm_*.txt" -Force -ErrorAction SilentlyContinue

# Identical fake cached peers (one per instance so they cannot cross-talk).
Start-Process -FilePath $py -ArgumentList @("$root\tests\fake_cached.py", '20212', "$root\analysis\diff_orig_cached.log", "$root\analysis\test_reply.hex") -WindowStyle Hidden -RedirectStandardOutput "$root\analysis\diff_fake1.out" -RedirectStandardError "$root\analysis\diff_fake1.err" | Out-Null
Start-Process -FilePath $py -ArgumentList @("$root\tests\fake_cached.py", '20222', "$root\analysis\diff_ours_cached.log", "$root\analysis\test_reply.hex") -WindowStyle Hidden -RedirectStandardOutput "$root\analysis\diff_fake2.out" -RedirectStandardError "$root\analysis\diff_fake2.err" | Out-Null
Start-Sleep -Milliseconds 800

$orig = Start-Process -FilePath "$root\analysis\orig_run\CacheGate.exe" `
    -ArgumentList '--text', '--conf=C:\serverside_re\cachegate\analysis\orig_run\config' `
    -WindowStyle Hidden -WorkingDirectory "$root\analysis\orig_run" `
    -RedirectStandardOutput "$root\analysis\diff_orig_stdout.log" `
    -RedirectStandardError "$root\analysis\diff_orig_stderr.log" -PassThru
$ours = Start-Process -FilePath "$root\analysis\our_run\CacheGate.exe" `
    -ArgumentList '--text', '--conf=C:\serverside_re\cachegate\analysis\our_run\config' `
    -WindowStyle Hidden -WorkingDirectory "$root\analysis\our_run" `
    -RedirectStandardOutput "$root\analysis\diff_ours_stdout.log" `
    -RedirectStandardError "$root\analysis\diff_ours_stderr.log" -PassThru
Write-Output "orig pid=$($orig.Id)  ours pid=$($ours.Id)"

# Wait until both public ports accept.
foreach ($port in 20810, 20820) {
    for ($i = 0; $i -lt 100; $i++) {
        $c = Get-NetTCPConnection -State Listen -LocalPort $port -ErrorAction SilentlyContinue
        if ($c) { break }
        Start-Sleep -Milliseconds 100
    }
}

& $py "$root\tests\e2e_client.py" 20810 "$root\analysis\diff_e2e_orig.json" | Select-Object -First 4
& $py "$root\tests\e2e_client.py" 20820 "$root\analysis\diff_e2e_ours.json" | Select-Object -First 4

$a = Get-Content "$root\analysis\diff_e2e_orig.json" -Raw | ConvertFrom-Json
$b = Get-Content "$root\analysis\diff_e2e_ours.json" -Raw | ConvertFrom-Json
$wireOk = ($a.exchanges[0].replies -join ',') -eq ($b.exchanges[0].replies -join ',') -and
          ($a.exchanges[1].replies -join ',') -eq ($b.exchanges[1].replies -join ',')
Write-Output "WIRE_REPLIES_IDENTICAL = $wireOk"

Start-Sleep -Seconds 1   # let both peers finish the socket-close record
# Snapshot logs after the core scenario (edge scenarios add original-specific teardown logs).
$of = (Get-ChildItem "$root\analysis\orig_run\log" -Filter *.log | Sort-Object LastWriteTime -Descending | Select-Object -First 1).FullName
$nf = (Get-ChildItem "$root\analysis\our_run\log" -Filter *.log | Sort-Object LastWriteTime -Descending | Select-Object -First 1).FullName
Copy-Item $of "$root\analysis\diff_snapshot_orig.log" -Force
Copy-Item $nf "$root\analysis\diff_snapshot_ours.log" -Force

& $py "$root\tests\edge_client.py" 20810 "$root\analysis\diff_edge_orig.json" safe | Out-Null
& $py "$root\tests\edge_client.py" 20820 "$root\analysis\diff_edge_ours.json" safe | Out-Null
$ea = Get-Content "$root\analysis\diff_edge_orig.json" -Raw | ConvertFrom-Json
$eb = Get-Content "$root\analysis\diff_edge_ours.json" -Raw | ConvertFrom-Json
$edgeOk = $true
# NOTE: cmd=99 is excluded: the original itself crashes on unknown commands (see SUMMARY.md).
foreach ($name in @('bad_ver','bad_econ','relay_unknown_cached','short_packet','duplicate_wid')) {
    $x = ($ea.$name | ForEach-Object { $_ -join ',' }) -join '|'
    $y = ($eb.$name | ForEach-Object { $_ -join ',' }) -join '|'
    if ($x -ne $y) {
        $edgeOk = $false
        Write-Output "EDGE DIFF [$name]: orig=[$x] ours=[$y]"
    }
}
Write-Output "EDGE_REPLIES_IDENTICAL = $edgeOk"

& $py "$root\tests\normalize_logs.py" "$root\analysis\diff_snapshot_orig.log" > "$root\analysis\diff_norm_orig.txt"
& $py "$root\tests\normalize_logs.py" "$root\analysis\diff_snapshot_ours.log" > "$root\analysis\diff_norm_ours.txt"
$d = Compare-Object (Get-Content "$root\analysis\diff_norm_orig.txt") (Get-Content "$root\analysis\diff_norm_ours.txt")
Write-Output "LOG_DIFF_LINES = $($d.Count)"
$d | ForEach-Object { $_.SideIndicator + ' ' + $_.InputObject }

if (-not $KeepRunning) { Stop-TestProcesses }
