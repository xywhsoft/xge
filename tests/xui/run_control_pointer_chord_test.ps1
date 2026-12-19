param(
    [Parameter(Mandatory = $true)][string]$Dll,
    [string]$ImportLibrary,
    [switch]$Win32
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sourceDll = (Resolve-Path -LiteralPath $Dll).Path
if (-not $ImportLibrary) {
    $ImportLibrary = Join-Path (Split-Path -Parent $sourceDll) 'xge.lib'
}
$library = (Resolve-Path -LiteralPath $ImportLibrary).Path
$runDir = (New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ('xui-control-chord-' + [guid]::NewGuid().ToString('N')))).FullName
$testDll = Join-Path $runDir 'xge.dll'
$exe = Join-Path $runDir 'xui_control_pointer_chord_test.exe'

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    Copy-Item -LiteralPath $sourceDll -Destination $testDll
    Write-Host "Testing $sourceDll (SHA256 $((Get-FileHash -LiteralPath $testDll).Hash))"
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $libs = @($library, '-lm', '-lws2_32', '-liphlpapi', '-lgdi32', '-luser32', '-lshell32',
        '-lopengl32', '-lole32', '-lwinmm', '-lavrt')
    & python tests/xui/run_internal.py --sdk (Split-Path -Parent $library) --link gcc @flags -UXGE_DLL -UXUI_DLL -o $exe tests/xui/xui_control_pointer_chord_test.c
    if ($LASTEXITCODE -ne 0) { throw "Compile failed ($LASTEXITCODE)" }
    if ($Win32) { & $exe --win32 } else { & $exe }
    $status = $LASTEXITCODE
} finally {
    Pop-Location
    foreach ($path in @($exe, $testDll, $runDir)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
}
exit $status
