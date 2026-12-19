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
    $test = Join-Path $Sdk 'xui_tree_grid_test.exe'
    & gcc @flags 'tests/xui/xui_tree_grid_test.c' $library -o $test
    if ($LASTEXITCODE) { throw 'TreeGrid compilation failed' }
    & $test
    if ($LASTEXITCODE) { throw 'TreeGrid regression failed' }
    $example = Join-Path $Sdk 'xui_treegrid.exe'
    & gcc @flags 'examples/xui/xui_treegrid/main.c' $library -o $example
    if ($LASTEXITCODE) { throw 'TreeGrid example compilation failed' }
    foreach ($dpi in 100, 125, 150, 200) {
        foreach ($theme in 'light', 'dark') {
            $path = Join-Path $Sdk "xui-treegrid-$theme-$dpi.png"
            & $example --capture $path $Font $dpi $theme
            if ($LASTEXITCODE) { throw "Offscreen capture failed for $theme at $dpi%" }
            Write-Output $path
        }
    }
} finally {
    Pop-Location
}
