param(
    [Parameter(Mandatory)][string]$LibraryDir,
    [string]$ReferenceDir,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9_-]*$')][string]$OutputName = 'image-qrcode-tests',
    [switch]$NativeSmoke,
    [switch]$DecodeQr
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$library = (Resolve-Path -LiteralPath $LibraryDir).Path
$reference = if ($ReferenceDir) { (Resolve-Path -LiteralPath $ReferenceDir).Path }
$decode = Join-Path $PSScriptRoot 'check_qrcode_native_decode.py'
Push-Location (Join-Path $PSScriptRoot '..\..')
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
    $tests = @('image', 'image_icon_pixel', 'qrcode', 'image_qrcode_owned', 'image_qrcode_native', 'accessibility')
    foreach ($test in $tests) {
        $proxy = @(if ($test -notin @('image', 'image_qrcode_native')) { 'tests/xui/xui_test_proxy.c' })
        & gcc @flags "tests/xui/xui_${test}_test.c" @proxy @libs -o (Join-Path $compiled "xui_${test}_test.exe")
        if ($LASTEXITCODE -ne 0) { throw "Compile failed: $test" }
    }
    if ($NativeSmoke) {
        foreach ($control in @('image', 'qrcode')) {
            & gcc @flags "examples/xui/xui_$control/main.c" @libs -o (Join-Path $compiled "xui_$control.exe")
            if ($LASTEXITCODE -ne 0) { throw "Compile failed: $control native example" }
        }
    }

    $variants = [ordered]@{}
    if ($reference) { $variants['baseline'] = $reference }
    $variants['current'] = $library
    $currentFailed = @()
    foreach ($variant in $variants.Keys) {
        $run = Join-Path $out $variant
        New-Item -ItemType Directory -Path $run | Out-Null
        Copy-Item -LiteralPath (Join-Path $variants[$variant] 'xge.dll') -Destination $run
        Copy-Item -Path (Join-Path $compiled '*.exe') -Destination $run
        Push-Location $run
        try {
            $failed = @()
            foreach ($test in $tests) {
                $arguments = @(if ($DecodeQr -and $test -eq 'image_qrcode_native') { '--capture-qr' })
                & ".\xui_${test}_test.exe" @arguments
                if ($LASTEXITCODE -ne 0) { $failed += $test }
            }
            if ($DecodeQr) {
                & python $decode $run
                if ($LASTEXITCODE -ne 0) { $failed += 'qrcode_decode' }
            }
            if ($NativeSmoke) {
                # The IMAGE example generates these PNGs relative to its working directory.
                New-Item -ItemType Directory -Path 'examples/xui/xui_image/assets' | Out-Null
                foreach ($control in @('image', 'qrcode')) {
                    & ".\xui_$control.exe" --frames 30
                    if ($LASTEXITCODE -ne 0) { $failed += "$control smoke" }
                }
            }
            Write-Output "${variant}: $($failed.Count) failed [$($failed -join ', ')]"
            if ($variant -eq 'current') { $currentFailed = $failed }
        } finally {
            Pop-Location
        }
    }
    if ($currentFailed.Count) { throw "Current failures: $($currentFailed -join ', ')" }
} finally {
    Pop-Location
}
