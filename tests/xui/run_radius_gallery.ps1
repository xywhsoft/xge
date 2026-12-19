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
    $exe = Join-Path $Sdk 'xui_radius_gallery.exe'
    & gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -include (Join-Path $Sdk 'xge_build_config.h') '@config/includes.rsp' (Join-Path $PSScriptRoot 'xui_radius_gallery.c') (Join-Path $Sdk 'xge.lib') -o $exe
    if ($LASTEXITCODE) { throw 'Gallery compilation failed' }
    foreach ($theme in 'light','dark') {
        $png = Join-Path $Sdk "xui-$theme-$Dpi.png"
        & $exe $png $Font $theme $Dpi
        if ($LASTEXITCODE) { throw "Gallery failed for $theme" }
        Write-Output $png
    }
} finally {
    Pop-Location
}
