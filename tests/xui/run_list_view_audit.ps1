param(
    [Parameter(Mandatory)][string]$LibraryDir,
    [string]$ReferenceDir,
    [string]$OutputRoot,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9_-]*$')][string]$OutputName = 'list-view-audit-tests',
    [switch]$NativeSmoke
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$library = (Resolve-Path -LiteralPath $LibraryDir).Path
$variants = [ordered]@{}
if ($ReferenceDir) { $variants['baseline'] = (Resolve-Path -LiteralPath $ReferenceDir).Path }
$variants['current'] = $library
$oldTemp = @($env:TEMP, $env:TMP, $env:TMPDIR)

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    if (!$OutputRoot) { $OutputRoot = Join-Path $PWD 'build' }
    $outputParent = (New-Item -ItemType Directory -Path $OutputRoot -Force).FullName
    $out = Join-Path $outputParent $OutputName
    if (Test-Path -LiteralPath $out) { throw "Choose a new -OutputName: $out already exists" }
    $compiled = Join-Path $out 'compiled'
    New-Item -ItemType Directory -Path $compiled | Out-Null
    $env:TEMP = $env:TMP = $env:TMPDIR = (New-Item -ItemType Directory -Path (Join-Path $out 'tmp')).FullName
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL',
        '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $libs = @((Join-Path $library 'xge.lib'), '-lm', '-lws2_32', '-liphlpapi', '-lgdi32',
        '-luser32', '-lshell32', '-lopengl32', '-lole32', '-lwinmm', '-lavrt')
    $tests = @('xui_list_view_test', 'xui_list_virtual_test', 'xui_list_view_native_test',
        'xui_list_view_repeat_reentry_test', 'xui_list_view_context_focus_test')
    foreach ($test in $tests) {
        $proxy = @(if ($test -notin 'xui_list_view_native_test', 'xui_list_view_context_focus_test') { 'tests/xui/xui_test_proxy.c' })
        & gcc @flags "tests/xui/${test}.c" @proxy @libs -o (Join-Path $compiled "$test.exe")
        if ($LASTEXITCODE -ne 0) { throw "Compile failed: $test" }
    }
    if ($NativeSmoke) {
        $native = 'xui_list_view_win32_accessibility_test'
        $tests += $native, 'xui_listview_example'
        & gcc @flags "tests/xui/${native}.c" 'tests/xui/xui_test_proxy.c' @libs -loleaut32 -o (Join-Path $compiled "$native.exe")
        if ($LASTEXITCODE -ne 0) { throw 'Compile failed: ListView Win32 accessibility test' }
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
                & ".\$test.exe" @arguments 2>&1 | Tee-Object -FilePath "$test.log"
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
    $env:TEMP, $env:TMP, $env:TMPDIR = $oldTemp
}
