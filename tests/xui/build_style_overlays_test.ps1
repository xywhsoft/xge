param(
    [string[]]$Tests = @('style_overlays'),
    [switch]$Regression,
    [string]$Compiler = 'gcc'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$flags = @('-O2', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DEBUGMODE=0', '-DXUI_FILE_DIALOG_TEST=1', '@config/includes.rsp')
if ($Regression) {
    $Tests = @('style_overlays', 'prepare_paint', 'popup', 'popup_focus', 'menu', 'msgtip', 'toast', 'msgbox', 'file_dialog')
}

Push-Location $root
try {
    $cc = (Get-Command $Compiler -ErrorAction Stop).Source
    $out = Join-Path $root 'build/style_overlays'
    $null = New-Item -ItemType Directory -Path $out -Force
    & python tools/build/build.py default
    if ($LASTEXITCODE -ne 0) { throw 'Engine build failed' }
    foreach ($test in $Tests) {
        if ($test -notmatch '^[a-z0-9_]+$') { throw "Invalid test name: $test" }
        $source = "tests/xui/xui_${test}_test.c"
        $exe = Join-Path $out "xui_${test}_test.exe"
        if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing test: $source" }
        Write-Host "[XUI] Build and run: $test"
        & python tests/xui/run_internal.py --sdk build --link $cc @flags $source '-o' $exe
        if ($LASTEXITCODE -ne 0) { throw "Link failed: $test" }
        & $exe
        if ($LASTEXITCODE -ne 0) { throw "Test failed: $test (exit $LASTEXITCODE)" }
    }
    Write-Host "[XUI] PASS $($Tests.Count) overlay test programs"
} finally {
    Pop-Location
}
