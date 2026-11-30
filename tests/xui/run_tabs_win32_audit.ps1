param(
    [Parameter(Mandatory)][string]$LibraryDir,
    [string]$ReferenceDir,
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9_-]*$')][string]$OutputName = 'tabs-win32-audit'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$variants = [ordered]@{ current = (Resolve-Path -LiteralPath $LibraryDir).Path }
if ($ReferenceDir) { $variants.Insert(0, 'baseline', (Resolve-Path -LiteralPath $ReferenceDir).Path) }

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $out = Join-Path $PWD "build/$OutputName"
    if (Test-Path -LiteralPath $out) { throw "Choose a new -OutputName: $out already exists" }
    $compiled = Join-Path $out 'compiled'
    New-Item -ItemType Directory -Path $compiled | Out-Null
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL',
        '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $tests = @('xui_tabs_test', 'xui_tabs_win32_audit_test')
    foreach ($test in $tests) {
        $lib = Join-Path $variants['current'] 'xge.lib'
        & gcc @flags "tests/xui/$test.c" tests/xui/xui_test_proxy.c $lib -luser32 -lm -o (Join-Path $compiled "$test.exe")
        if ($LASTEXITCODE -ne 0) { throw "Compile failed: $test" }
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
                Write-Output ("${variant}: $test")
                & ".\$test.exe" 2>&1 | Tee-Object -FilePath "$test.log"
                $code = $LASTEXITCODE
                Write-Output ("${variant}: $test exited $code")
                if ($code -ne 0 -and $code -ne 1) { throw "${variant}: $test could not run ($code)" }
                if ($code -ne 0) { $failed += $test }
            }
            if ($variant -eq 'current' -and $failed.Count) { throw "Current failures: $($failed -join ', ')" }
        } finally {
            Pop-Location
        }
    }
} finally {
    Pop-Location
}
