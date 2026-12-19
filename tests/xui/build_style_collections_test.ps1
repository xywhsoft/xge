param(
    [ValidateSet('list', 'table', 'tree', 'message', 'timeline')][string]$Family = 'list',
    [ValidateSet('style', 'regression', 'audit')][string]$Mode = 'style'
)
$ErrorActionPreference = 'Stop'
$previousPath = $env:PATH
Push-Location (Join-Path $PSScriptRoot '..\..')
try {
    $outDir = Join-Path 'build' 'style_collections'
    New-Item -ItemType Directory -Force -Path $outDir | Out-Null
    $control = @{ list = 'list_view'; table = 'table_view'; tree = 'tree_view'; message = 'message_list'; timeline = 'timeline_view' }[$Family]
    $test = "xui_style_collections_${Family}_test"
    $extraFlags = @()
    if ($Mode -eq 'regression') {
        $test = "xui_${control}_test"
    } elseif ($Mode -eq 'audit') {
        $suffix = @{ table = 'index'; tree = 'scale'; message = 'audit' }[$Family]
        if (-not $suffix) { throw "No audit suite for $Family" }
        $test = "xui_${control}_${suffix}_test"
        if ($Family -eq 'tree') { $extraFlags = @('-Wl,--stack,262144') }
    }
    $out = Join-Path $outDir "$test.exe"
    & python tests/xui/run_internal.py --link gcc -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type @extraFlags -o $out "tests/xui/$test.c"
    if ($LASTEXITCODE -ne 0) { throw "Build failed: $Family" }
    & $out
    if ($LASTEXITCODE -ne 0) { throw "Test failed: $Family" }
} finally {
    $env:PATH = $previousPath
    Pop-Location
}
