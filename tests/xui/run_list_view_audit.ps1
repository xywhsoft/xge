param(
    [Parameter(Mandatory)][string]$LibraryDir,
    [string]$ReferenceDir,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9_-]*$')][string]$OutputName = 'list-view-audit-tests',
    [switch]$NativeSmoke
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$library = (Resolve-Path -LiteralPath $LibraryDir).Path
$variants = [ordered]@{}
if ($ReferenceDir) { $variants['baseline'] = (Resolve-Path -LiteralPath $ReferenceDir).Path }
$variants['current'] = $library

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $out = Join-Path $PWD "build/$OutputName"
    if (Test-Path -LiteralPath $out) { throw "Choose a new -OutputName: $out already exists" }
    $compiled = Join-Path $out 'compiled'
    New-Item -ItemType Directory -Path $compiled | Out-Null
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL',
        '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $libs = @((Join-Path $library 'xge.lib'), '-lm', '-lws2_32', '-liphlpapi', '-lgdi32',
        '-luser32', '-lshell32', '-lopengl32', '-lole32', '-lwinmm', '-lavrt')
    $tests = @('xui_list_view_test', 'xui_list_virtual_test', 'xui_list_view_native_test',
        'xui_list_view_repeat_reentry_test')
    foreach ($test in $tests) {
        $proxy = @(if ($test -ne 'xui_list_view_native_test') { 'tests/xui/xui_test_proxy.c' })
        & gcc @flags "tests/xui/${test}.c" @proxy @libs -o (Join-Path $compiled "$test.exe")
        if ($LASTEXITCODE -ne 0) { throw "Compile failed: $test" }
    }
    if ($NativeSmoke) {
        $tests += 'xui_listview_example'
        & gcc @flags 'examples/xui/xui_listview/main.c' @libs -o (Join-Path $compiled 'xui_listview_example.exe')
        if ($LASTEXITCODE -ne 0) { throw 'Compile failed: ListView example' }
    }

    foreach ($variant in $variants.Keys) {
        $run = Join-Path $out $variant
        New-Item -ItemType Directory -Path $run | Out-Null
        Copy-Item -LiteralPath (Join-Path $variants[$variant] 'xge.dll') -Destination $run
        Copy-Item -Path (Join-Path $compiled '*.exe') -Destination $run
        Push-Location $run
        try {
            $failed = @()
            foreach ($test in $tests) {
                $arguments = @(if ($test -eq 'xui_listview_example') { '--frames', '30' })
                Write-Output "${variant}: $test"
                & ".\$test.exe" @arguments
                if ($LASTEXITCODE -ne 0) { $failed += $test }
            }
            Write-Output "${variant}: $($failed.Count) failed [$($failed -join ', ')]"
            if ($variant -eq 'current' -and $failed.Count) { throw "Current failures: $($failed -join ', ')" }
        } finally {
            Pop-Location
        }
    }
} finally {
    Pop-Location
}
