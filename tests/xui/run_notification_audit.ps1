param(
    [Parameter(Mandatory)][string]$LibraryDir,
    [Parameter(Mandatory)][string]$OutputDir,
    [string]$ReferenceDir,
    [switch]$Win32
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDir)
if (Test-Path -LiteralPath $out) { throw "Use a new output directory: $out" }
$variants = [ordered]@{}
if ($ReferenceDir) { $variants['baseline'] = (Resolve-Path -LiteralPath $ReferenceDir).Path }
$variants['current'] = (Resolve-Path -LiteralPath $LibraryDir).Path
$compiled = Join-Path $out 'compiled'
New-Item -ItemType Directory -Path $compiled | Out-Null
$tests = @('toast', 'msgtip')
if ($Win32) { $tests += 'msgtip_win32_accessibility' }

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL',
        '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $libs = @((Join-Path $variants['current'] 'xge.lib'), '-lm', '-lws2_32', '-liphlpapi',
        '-lgdi32', '-luser32', '-lshell32', '-lopengl32', '-lole32', '-lwinmm', '-lavrt')
    if ($Win32) { $libs += '-loleaut32', '-luuid' }
    foreach ($test in $tests) {
        & gcc @flags "tests/xui/xui_${test}_test.c" 'tests/xui/xui_test_proxy.c' @libs `
            -o (Join-Path $compiled "xui_${test}_test.exe")
        if ($LASTEXITCODE -ne 0) { throw "Compile failed: $test" }
    }
} finally {
    Pop-Location
}

foreach ($variant in $variants.Keys) {
    $run = Join-Path $out $variant
    New-Item -ItemType Directory -Path $run | Out-Null
    Copy-Item -LiteralPath (Join-Path $variants[$variant] 'xge.dll') -Destination $run
    Write-Output "${variant}: $($variants[$variant])"
    $failed = @()
    Push-Location $run
    try {
        foreach ($test in $tests) {
            $exe = "xui_${test}_test.exe"
            Copy-Item -LiteralPath (Join-Path $compiled $exe) -Destination $run
            & ".\$exe" 2>&1 | Tee-Object -FilePath "$test.log"
            if ($LASTEXITCODE -ne 0) { $failed += $test }
        }
    } finally {
        Pop-Location
    }
    Write-Output "${variant}: $($failed.Count) failed [$($failed -join ', ')]"
    if ($variant -eq 'current' -and $failed.Count) { throw "Current failures: $($failed -join ', ')" }
}
