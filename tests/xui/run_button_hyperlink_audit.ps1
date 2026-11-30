param(
    [Parameter(Mandatory)][string]$LibraryDir,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9_-]*$')][string]$OutputName = 'button-hyperlink-tests',
    [switch]$NativeSmoke
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$library = (Resolve-Path -LiteralPath $LibraryDir).Path
Push-Location (Join-Path $PSScriptRoot '..\..')
try {
    $out = Join-Path $PWD "build/$OutputName"
    if (Test-Path -LiteralPath $out) { throw "Choose a new -OutputName: $out already exists" }
    New-Item -ItemType Directory -Path $out | Out-Null
    Copy-Item -LiteralPath (Join-Path $library 'xge.dll') -Destination $out
    $importLibrary = Join-Path $library 'xge.lib'
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL',
        '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $libs = @($importLibrary, '-lm', '-lws2_32', '-liphlpapi', '-lgdi32', '-luser32',
        '-lshell32', '-lopengl32', '-lole32', '-loleaut32', '-luuid', '-lwinmm', '-lavrt')
    $tests = @('button_hyperlink_audit', 'button', 'button_pixel', 'hyperlink',
        'hyperlink_acceptance', 'text_dpi', 'accessibility', 'style_basic_buttons')
    if ($NativeSmoke) { $tests += 'hyperlink_win32' }
    foreach ($test in $tests) {
        $proxy = @(if ($test -notin 'button', 'hyperlink_win32') { 'tests/xui/xui_test_proxy.c' })
        $exe = Join-Path $out "xui_${test}_test.exe"
        & gcc @flags "tests/xui/xui_${test}_test.c" @proxy @libs -o $exe
        if ($LASTEXITCODE -ne 0) { throw "Compile failed: $test" }
    }
    $failed = @()
    foreach ($test in $tests) {
        & (Join-Path $out "xui_${test}_test.exe")
        if ($LASTEXITCODE -ne 0) { $failed += $test }
    }
    if ($NativeSmoke) {
        foreach ($control in @('button', 'hyperlink')) {
            $exe = Join-Path $out "xui_$control.exe"
            & gcc @flags "examples/xui/xui_$control/main.c" @libs -o $exe
            if ($LASTEXITCODE -ne 0) { throw "Compile failed: $control native example" }
            & $exe --frames 30
            if ($LASTEXITCODE -ne 0) { $failed += "$control native smoke" }
        }
    }
    if ($failed.Count) { throw "Failed: $($failed -join ', ')" }
} finally {
    Pop-Location
}
