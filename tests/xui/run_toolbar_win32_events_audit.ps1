#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$CandidateDir,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateRange(1, 10)][int]$Repeat = 3,
    [switch]$ExpectBaselineFailure
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$baselineDll = (Resolve-Path -LiteralPath (Join-Path $BaselineDir 'xge.dll')).Path
$candidateDll = (Resolve-Path -LiteralPath (Join-Path $CandidateDir 'xge.dll')).Path
$lib = (Resolve-Path -LiteralPath (Join-Path $BaselineDir 'xge.lib')).Path
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
New-Item -ItemType Directory -Path "$out/baseline", "$out/candidate", "$out/headers", "$out/tmp" | Out-Null
Copy-Item -LiteralPath $baselineDll -Destination "$out/baseline/xge.dll"
Copy-Item -LiteralPath $candidateDll -Destination "$out/candidate/xge.dll"
$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    & git archive --format=tar "--output=$out/tmp/include.tar" HEAD include
    if ($LASTEXITCODE) { throw 'Cannot archive committed headers' }
    & tar -xf "$out/tmp/include.tar" -C "$out/headers"
    if ($LASTEXITCODE) { throw 'Cannot unpack committed headers' }
    $options = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '-DXRT_EXCLUDE_MEMORY_DEBUG',
        "-I$out/headers/include", '@config/includes.rsp')
    & gcc @options tests/xui/xui_toolbar_win32_events_test.c tests/xui/xui_test_proxy.c $lib -o "$out/baseline/toolbar-events.exe" '-Wl,--no-insert-timestamp' -lm -luser32 -lole32 -loleaut32
    if ($LASTEXITCODE) { throw 'Probe failed to compile' }
    Copy-Item -LiteralPath "$out/baseline/toolbar-events.exe" -Destination "$out/candidate"
    $exeHash = (Get-FileHash -LiteralPath "$out/baseline/toolbar-events.exe").Hash
    if ((Get-FileHash -LiteralPath "$out/candidate/toolbar-events.exe").Hash -ne $exeHash) { throw 'Probe copies differ' }

    $result = @(foreach ($i in 1..$Repeat) {
        foreach ($phase in 'baseline', 'candidate') {
            $dir = "$out/$phase"
            $log = "$dir/trial-$i"
            $start = @{FilePath="$dir/toolbar-events.exe"; WorkingDirectory=$dir; WindowStyle='Hidden'; PassThru=$true;
                RedirectStandardOutput="$log.log"; RedirectStandardError="$log.stderr.log"}
            $p = Start-Process @start
            if (!$p.WaitForExit(30000)) {
                Stop-Process -Id $p.Id -ErrorAction SilentlyContinue
                throw "Toolbar event probe timed out: $log"
            }
            $expected = [int]($phase -eq 'baseline' -and $ExpectBaselineFailure)
            $tail = Get-Content -LiteralPath "$log.log" | Select-Object -Last 1
            Write-Host "$phase trial $i exit=$($p.ExitCode) expected=$expected $tail"
            [pscustomobject]@{Phase=$phase; Trial=$i; Exit=$p.ExitCode; Expected=$expected; Summary=$tail;
                ExeSHA256=$exeHash; DllSHA256=(Get-FileHash -LiteralPath "$dir/xge.dll").Hash}
        }
    })
    $result | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    if ($result | Where-Object {$_.Exit -ne $_.Expected}) { throw "Event verification failed: $out/results.csv" }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
