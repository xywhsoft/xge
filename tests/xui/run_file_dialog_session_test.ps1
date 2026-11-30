param([Parameter(Mandatory = $true)][string]$BuildDir)

$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDir).Path
$dll = Join-Path $build 'xge.dll'
$lib = Join-Path $build 'xge.lib'
if (!(Test-Path -LiteralPath $dll -PathType Leaf) -or !(Test-Path -LiteralPath $lib -PathType Leaf)) {
    throw 'BuildDir must contain an already-built xge.dll and xge.lib.'
}
$run = Join-Path ([System.IO.Path]::GetTempPath()) ('xui-file-dialog-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $run | Out-Null
Copy-Item -LiteralPath $dll -Destination $run
$exe = Join-Path $run 'xui_file_dialog_session_test.exe'
$repo = Join-Path $PSScriptRoot '../..'
Push-Location -LiteralPath $repo
try {
    & gcc '-O2' '-Wall' '-Wextra' '-DXGE_DLL' '-DXUI_DLL' '@config/includes.rsp' `
        'tests/xui/xui_file_dialog_session_test.c' 'tests/xui/xui_test_proxy.c' $lib '-lm' '-o' $exe
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} finally {
    Pop-Location
}
Write-Host "FileDialog session artifacts: $run"
Push-Location -LiteralPath $run
try {
    & $exe
    exit $LASTEXITCODE
} finally {
    Pop-Location
}
