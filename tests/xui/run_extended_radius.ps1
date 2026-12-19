param(
    [string]$Sdk = 'build/xui-lite',
    [string]$Font = "$env:SystemRoot/Fonts/msyh.ttc",
    [ValidateSet(100,125,150,200)][int]$Dpi = 100
)
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $Sdk = (Resolve-Path -LiteralPath $Sdk).Path
    $Font = (Resolve-Path -LiteralPath $Font).Path
    $exe = Join-Path $Sdk 'xui_extended_radius_test.exe'
    & gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -include (Join-Path $Sdk 'xge_build_config.h') '@config/includes.rsp' (Join-Path $PSScriptRoot 'xui_extended_radius_test.c') (Join-Path $Sdk 'xge.lib') -o $exe
    if ($LASTEXITCODE) { throw 'Extended radius test compilation failed' }
    $prefix = Join-Path $Sdk "xui-extended-$Dpi"
    & $exe $prefix $Font $Dpi
    if ($LASTEXITCODE) { throw 'Extended radius comparison failed' }
    Get-ChildItem "$prefix-*.png" | Select-Object -ExpandProperty FullName
} finally {
    Pop-Location
}
