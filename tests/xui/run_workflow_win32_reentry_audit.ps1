param(
    [Parameter(Mandatory)][string]$BaselineSdk,
    [Parameter(Mandatory)][string]$CandidateDll,
    [Parameter(Mandatory)][string]$OutputDirectory
)

$ErrorActionPreference = 'Stop'
$baseline = (Resolve-Path -LiteralPath $BaselineSdk).Path
$candidate = (Resolve-Path -LiteralPath $CandidateDll).Path
$headers = (Resolve-Path -LiteralPath "$baseline/source/include").Path
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$null = New-Item -ItemType Directory -Path $out, "$out/tmp", "$out/baseline", "$out/candidate"
$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$env:TMP = $env:TEMP = "$out/tmp"
$exe = 'xui_workflow_win32_capture_test.exe'

function Run-Probe([string]$Side, [string]$Dll, [int]$Stale, [int]$ExpectedExit) {
    $dir = Join-Path $out $Side
    $path = Join-Path $dir $exe
    Copy-Item -LiteralPath $Dll -Destination "$dir/xge.dll"
    Copy-Item -LiteralPath "$out/$exe" -Destination $path
    if ((Get-FileHash -LiteralPath $path).Hash -ne $exeHash) { throw "Probe copy changed: $path" }
    Write-Host "$Side DLL SHA256: $((Get-FileHash -LiteralPath "$dir/xge.dll").Hash)"
    $run = Start-Process -FilePath $path -WorkingDirectory $dir -WindowStyle Hidden -Wait -PassThru `
        -RedirectStandardOutput "$dir/probe.log" -RedirectStandardError "$dir/probe.err.log"
    $log = Get-Content -LiteralPath "$dir/probe.log"
    $log | Write-Host
    Get-Content -LiteralPath "$dir/probe.err.log" | Write-Host
    if ($run.ExitCode -ne $ExpectedExit) { throw "$Side probe exit $($run.ExitCode), expected $ExpectedExit" }
    if ($log -notcontains "Loaded DLL: $(Join-Path $dir 'xge.dll')") { throw "$Side loaded an unexpected DLL" }
    $cases = 'Menu key, Hold disable', 'Menu key, Hold hide', 'Menu key, Hold redirect focus', 'Right click, Hold disable'
    foreach ($case in $cases) {
        if ($log -notcontains "${case}: stale calls=$Stale, canvas still focused=0, holds/drops=1/1") {
            throw "$Side missing expected result: $case"
        }
    }
    $summary = @($log -match "^Workflow Win32 capture: (\d+) checks, $($Stale * $cases.Count) failures; XGE status=0$")
    if ($summary.Count -ne 1) { throw "$Side missing expected check summary" }
    return [int]([regex]::Match($summary[0], '\d+').Value)
}

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    & gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 "-I$headers" '@config/includes.rsp' `
        -o "$out/$exe" tests/xui/xui_workflow_win32_capture_test.c tests/xui/xui_test_proxy.c "$baseline/xge.lib" `
        '-Wl,--no-insert-timestamp' -lgdi32 -luser32 -lm
    if ($LASTEXITCODE -ne 0) { throw "Workflow probe compilation failed: $LASTEXITCODE" }
    $exeHash = (Get-FileHash -LiteralPath "$out/$exe").Hash
    Write-Host "Shared EXE SHA256: $exeHash"
    $a = Run-Probe 'baseline' "$baseline/xge.dll" 1 1
    $b = Run-Probe 'candidate' $candidate 0 0
    if ($a -ne $b) { throw "A/B check counts differ: $a versus $b" }
} finally {
    Pop-Location
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
}
