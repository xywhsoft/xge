param(
    [string]$BaselineRoot = (Join-Path $env:TEMP 'codex-r125-final'),
    [string]$OutputDir = (Join-Path $env:TEMP 'codex-r126-dock-uia')
)

$ErrorActionPreference = 'Stop'
$baseline = (Resolve-Path -LiteralPath $BaselineRoot).Path.TrimEnd('\')
$source = Join-Path $baseline 'source'
$dll = Join-Path $baseline 'verified/xge.dll'
$lib = Join-Path $baseline 'xge.lib'
$out = [IO.Path]::GetFullPath($OutputDir).TrimEnd('\')
if ($out -eq $baseline -or $out.StartsWith("$baseline\", [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Use an output directory outside the baseline tree.'
}
$null = New-Item -ItemType Directory -Path $out -Force
$exe = Join-Path $out 'xui_dock_panel_win32_accessibility_test.exe'

# Resolve every include in the baseline tree, while compiling only the probe and its test proxy.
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
Copy-Item -LiteralPath $dll -Destination $localDll -Force
if ((Get-FileHash -LiteralPath $dll).Hash -ne (Get-FileHash -LiteralPath $localDll).Hash) {
    throw 'Copied DLL does not match the verified DLL.'
}
& $exe
if ($LASTEXITCODE -ne 0) { throw "DockPanel UIA probe failed: $LASTEXITCODE" }
