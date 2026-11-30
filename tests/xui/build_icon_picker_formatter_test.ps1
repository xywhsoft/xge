# Direct CPU suite. Use -MemoryDiagnostics with a DLL built with
# tools/build/build.py default <sdk-dir> --define XRT_MODULE_MEMORY_DEBUG=1.
# -CompareSdkDir runs the exact same clients against a second DLL.
param(
    [Parameter(Mandatory)][string]$SdkDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$CompareSdkDir,
    [switch]$MemoryDiagnostics,
    [ValidateSet('O0','O2')][string]$Optimization = 'O2'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $SdkDir).Path
$compare = if ($CompareSdkDir) { (Resolve-Path -LiteralPath $CompareSdkDir).Path }
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
if (-not (Test-Path -LiteralPath "$sdk/xge.lib" -PathType Leaf)) { throw "Missing $sdk/xge.lib" }
$primary = New-Item -ItemType Directory -Path "$out/primary" -Force
$images = @(@{ Sdk=$sdk; Run=$primary.FullName })
if ($compare) {
    $secondary = New-Item -ItemType Directory -Path "$out/compare"
    $images += @{ Sdk=$compare; Run=$secondary.FullName }
}
foreach ($image in $images) {
    Copy-Item -LiteralPath "$($image.Sdk)/xge.dll" -Destination $image.Run
}

$flags = @("-$Optimization", '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
           '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
if (-not $MemoryDiagnostics) { $flags += '-DXRT_EXCLUDE_MEMORY_DEBUG' }
$failed = $false
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    foreach ($name in 'xui_icon_picker_format_lifetime_test', 'xui_icon_picker_owned_formatter_test') {
        $exe = Join-Path $primary.FullName "$name.exe"
        & gcc @flags "tests/xui/$name.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" -o $exe 2>&1 | Tee-Object "$out/$name-build.log"
        if ($LASTEXITCODE -ne 0) { throw "Test build failed: $name" }
        foreach ($image in $images) {
            if ($image.Run -ne $primary.FullName) { Copy-Item -LiteralPath $exe -Destination $image.Run }
            & "$($image.Run)/$name.exe" 2>&1 | Tee-Object "$($image.Run)/$name.log"
            $code = $LASTEXITCODE
            Write-Host "$($image.Run)/$name exit=$code"
            if ($code -ne 0) { $failed = $true }
        }
    }
} finally {
    Pop-Location
}
if ($failed) { exit 1 }
