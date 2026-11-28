# Ghidra headless for CacheGate.mem.exe (recovered from the read-only memory dump).
#   run_ghidra.ps1                       import + analyze + apply names + decompile everything
#   run_ghidra.ps1 -Reanalyze            re-import the PE from scratch
#   run_ghidra.ps1 -Export               only re-run names+export on the existing project
#   run_ghidra.ps1 -PrototypeFile <file> use a different prototypes header
param([switch]$Reanalyze, [switch]$Export, [string]$PrototypeFile = "")
$an = "C:\serverside_re\cachegate\analysis"
$env:JAVA_HOME = "C:\serverside_re\_tools\jdk25\jdk-25.0.5.1+2"   # Ghidra 12.2 requires JDK 25+
$gh = "C:\serverside_re\_tools\ghidra\ghidra_12.2_PUBLIC\support\analyzeHeadless.bat"
$exe = "CacheGate.mem.exe"
$file = "$an\mem\$exe"
$proj = "$an\ghidra_proj"
$tsv = "$an\functions.tsv"
$out = "$an\decomp"
$progName = [IO.Path]::GetFileName($file)
if ($PrototypeFile -eq "") { $PrototypeFile = "$an\prototypes.txt" }
New-Item -ItemType Directory -Force -Path $proj, $out | Out-Null
$common = @("$proj", "proj", "-scriptPath", "$an\ghidra", "-max-cpu", "8")
$proto = @()
if (Test-Path $PrototypeFile) { $proto = @($PrototypeFile) }
if ($Export -and -not $Reanalyze -and (Test-Path "$proj\proj.gpr")) {
    & $gh @common -process $progName -noanalysis `
        -postScript ApplyNames.java $tsv `
        -postScript ExportDecomp.java $out $tsv @proto 2>&1 | ForEach-Object { "$_" }
} else {
    & $gh @common -import $file -overwrite `
        -postScript ApplyNames.java $tsv `
        -postScript ExportDecomp.java $out $tsv @proto 2>&1 | ForEach-Object { "$_" }
}

