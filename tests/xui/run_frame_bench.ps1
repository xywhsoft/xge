param(
    [string]$Sdk = 'build',
    [ValidateRange(2,1000)][int]$Buttons = 1000,
    [ValidateRange(2,512)][int]$Frames = 80,
    [switch]$Rounded
)
$ErrorActionPreference = 'Stop'
if ($Frames % 2) { throw 'Specify an even frame count to complete the popup cycle.' }
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $Sdk = (Resolve-Path -LiteralPath $Sdk).Path
    $exe = Join-Path $Sdk 'xui_frame_bench.exe'
    & gcc -std=gnu11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -include (Join-Path $Sdk 'xge_build_config.h') '@config/includes.rsp' (Join-Path $PSScriptRoot 'xui_frame_bench.c') (Join-Path $Sdk 'xge.lib') -o $exe
    if ($LASTEXITCODE) { throw 'Frame benchmark compilation failed.' }
    & $exe $Buttons $Frames ([int]$Rounded.IsPresent)
    if ($LASTEXITCODE) { throw "Benchmark failed with exit code $LASTEXITCODE." }
} finally {
    Pop-Location
}
