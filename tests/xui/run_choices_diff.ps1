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
    foreach ($name in 'transfer','multi_select','tree_select','diff_view') {
        $test = Join-Path $Sdk "xui_${name}_test.exe"
        & gcc @flags "tests/xui/xui_${name}_test.c" $library -o $test
        if ($LASTEXITCODE) { throw "$name compilation failed" }
        & $test
        if ($LASTEXITCODE) { throw "$name regression failed" }
    }
    $example = Join-Path $Sdk 'xui_choices_diff.exe'
    & gcc @flags 'examples/xui/xui_choices_diff/main.c' $library -o $example
    if ($LASTEXITCODE) { throw 'Choices example compilation failed' }
    foreach ($dpi in 100, 125, 150, 200) {
        foreach ($theme in 'light', 'dark') {
            $path = Join-Path $Sdk "xui-choices-$theme-$dpi.png"
            & $example --capture $path $Font $dpi $theme
            if ($LASTEXITCODE) { throw "Offscreen capture failed for $theme at $dpi%" }
            Write-Output $path
        }
    }
    foreach ($panel in 'multi','tree','unified') {
        $path = Join-Path $Sdk "xui-choices-$panel.png"
        & $example --capture $path $Font 125 dark $panel
        if ($LASTEXITCODE) { throw "$panel capture failed" }
        Write-Output $path
    }
} finally {
    Pop-Location
}
