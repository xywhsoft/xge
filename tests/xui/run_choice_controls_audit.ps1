param(
    [Parameter(Mandatory)][string]$LibraryDir,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9_-]*$')][string]$OutputName = 'choice-controls-audit'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$library = (Resolve-Path -LiteralPath $LibraryDir).Path
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $out = Join-Path $PWD "build/$OutputName"
    if (Test-Path -LiteralPath $out) { throw "Choose a new -OutputName: $out already exists" }
    New-Item -ItemType Directory -Path $out | Out-Null
    Copy-Item -LiteralPath (Join-Path $library 'xge.dll') -Destination $out
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL',
        '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $libs = @((Join-Path $library 'xge.lib'), '-lm', '-lws2_32', '-liphlpapi', '-lgdi32',
        '-luser32', '-lshell32', '-lopengl32', '-lole32', '-loleaut32', '-luuid', '-lwinmm', '-lavrt')
    $tests = @('checkbox_toggle_round25', 'radio_round25', 'checkbox', 'toggle', 'radio',
        'check_card', 'indicator_pixel', 'style_basic_choices')
    foreach ($test in $tests) {
        $exe = Join-Path $out "xui_${test}_test.exe"
        & python tests/xui/run_internal.py --sdk $library --link gcc @flags -UXGE_DLL -UXUI_DLL "tests/xui/xui_${test}_test.c" -o $exe
        if ($LASTEXITCODE) { throw "Compile failed: $test ($LASTEXITCODE)" }
        & $exe
        if ($LASTEXITCODE) { throw "Test failed: $test ($LASTEXITCODE)" }
    }
} finally {
    Pop-Location
}
