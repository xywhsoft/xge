param(
    [Parameter(Mandatory)][string]$LibraryDir,
    [string]$ReferenceDir,
    [Parameter(Mandatory)][string]$OutputRoot,
    [switch]$FaultInjection
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$library = (Resolve-Path -LiteralPath $LibraryDir).Path
$runs = [ordered]@{}
if ($ReferenceDir) { $runs['baseline'] = (Resolve-Path -LiteralPath $ReferenceDir).Path }
$runs['candidate'] = $library
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
if (Test-Path -LiteralPath $out) { throw "Choose a new output directory: $out" }
$name = 'xui_window_style_capture_test'
$temp = (New-Item -ItemType Directory -Path (Join-Path $out 'tmp') -Force).FullName
$exe = Join-Path $out "$name.exe"
$oldTemp = @($env:TMP, $env:TEMP)
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $env:TMP = $env:TEMP = $temp
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL',
        '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    if ($FaultInjection) { $flags += '-DXUI_WINDOW_STYLE_FAULTS', '-DXRT_MODULE_MEMORY_DEBUG=1' }
    & gcc @flags "tests/xui/$name.c" tests/xui/xui_test_proxy.c (Join-Path $library 'xge.lib') `
        -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -lwinmm -lavrt -o $exe
    if ($LASTEXITCODE -ne 0) { throw 'Window capture probe failed to compile' }
    $results = foreach ($run in $runs.Keys) {
        $dir = (New-Item -ItemType Directory -Path (Join-Path $out $run)).FullName
        Copy-Item -LiteralPath $exe,(Join-Path $runs[$run] 'xge.dll') -Destination $dir
        $probe = Join-Path $dir "$name.exe"
        $log = Join-Path $dir 'probe.log'
        Push-Location $dir
        try { & $probe > $log 2>&1; $status = $LASTEXITCODE } finally { Pop-Location }
        $summary = Get-Content -LiteralPath $log -Tail 1
        Write-Host "${run}: $summary"
        [pscustomobject]@{Run=$run; Exit=$status; Summary=$summary;
            ExeSHA256=(Get-FileHash -LiteralPath $probe).Hash;
            DllSHA256=(Get-FileHash -LiteralPath (Join-Path $dir 'xge.dll')).Hash}
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $out 'results.csv')
    if ($results | Where-Object { $_.Exit -notin 0,2 -or ($_.Run -eq 'candidate' -and $_.Exit -ne 0) }) {
        throw "Window capture probe failed; see $out"
    }
} finally {
    $env:TMP, $env:TEMP = $oldTemp
    Pop-Location
}
