param(
    [string]$Sdk = 'build',
    [string]$Font = "$env:SystemRoot/Fonts/msyh.ttc"
)
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $Sdk = (Resolve-Path -LiteralPath $Sdk).Path
    $Font = (Resolve-Path -LiteralPath $Font).Path
    $flags = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DXGE_DLL', '-DXUI_DLL',
        '-include', (Join-Path $Sdk 'xge_build_config.h'), '@config/includes.rsp')
    $library = Join-Path $Sdk 'xge.lib'
    foreach ($name in 'circular_progress', 'loading', 'hotkey_input', 'curve_editor') {
        $exe = Join-Path $Sdk "xui_${name}_test.exe"
        & gcc @flags "tests/xui/xui_${name}_test.c" $library -o $exe
        if ($LASTEXITCODE) { throw "$name compilation failed" }
        & $exe
        if ($LASTEXITCODE) { throw "$name regression failed" }
    }

    $gallery = Join-Path $Sdk 'xui_editors_indicators.exe'
    & gcc @flags 'examples/xui/xui_editors_indicators/main.c' $library -o $gallery
    if ($LASTEXITCODE) { throw 'Gallery compilation failed' }
    foreach ($dpi in 100, 125, 150, 200) {
        foreach ($theme in 'light', 'dark') {
            $path = Join-Path $Sdk "xui-new-$theme-$dpi.png"
            & $gallery --capture $path $Font $dpi $theme
            if ($LASTEXITCODE) { throw "Offscreen capture failed for $theme at $dpi%" }
            Write-Output $path
        }
    }
} finally {
    Pop-Location
}
