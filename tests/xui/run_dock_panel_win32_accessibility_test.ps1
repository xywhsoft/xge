param(
    [string]$SdkDir,
    [string]$OutputDir
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath "$PSScriptRoot/../..").Path
if (!$SdkDir) {
    & "$repo/tools/build/ensure_xge_dll.bat"
    if ($LASTEXITCODE -ne 0) { throw "XGE DLL build failed: $LASTEXITCODE" }
    $SdkDir = Join-Path $repo 'build'
    if (!$OutputDir) { $OutputDir = $SdkDir }
}
$sdk = (Resolve-Path -LiteralPath $SdkDir).Path
if (!$OutputDir) { $OutputDir = Join-Path $env:TEMP "xui-dock-panel-uia-$PID" }
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDir)
$source = if (Test-Path -LiteralPath "$sdk/source/config/includes.rsp") { "$sdk/source" } else { $repo }
$dll = if (Test-Path -LiteralPath "$sdk/verified/xge.dll") { "$sdk/verified/xge.dll" } else { "$sdk/xge.dll" }
$dll = (Resolve-Path -LiteralPath $dll).Path
$lib = (Resolve-Path -LiteralPath "$sdk/xge.lib").Path
$null = New-Item -ItemType Directory -Path $out -Force
$exe = Join-Path $out 'xui_dock_panel_win32_accessibility_test.exe'

Push-Location -LiteralPath $source
try {
    & gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 `
        '@config/includes.rsp' "$PSScriptRoot/xui_dock_panel_win32_accessibility_test.c" `
        "$PSScriptRoot/xui_test_proxy.c" $lib -o $exe -lm -luser32 -lole32 -loleaut32 -luuid -limm32
    if ($LASTEXITCODE -ne 0) { throw "DockPanel UIA probe build failed: $LASTEXITCODE" }
} finally {
    Pop-Location
}

$localDll = Join-Path $out 'xge.dll'
if ($dll -ine $localDll) {
    Copy-Item -LiteralPath $dll -Destination $localDll -Force
    if ((Get-FileHash -LiteralPath $dll).Hash -ne (Get-FileHash -LiteralPath $localDll).Hash) {
        throw 'Copied DLL does not match the SDK DLL.'
    }
}
& $exe
if ($LASTEXITCODE -ne 0) { throw "DockPanel UIA probe failed: $LASTEXITCODE" }
