# With -CompareSdkDir, link once against -SdkDir and run the same EXE with each DLL.
param(
    [Parameter(Mandatory)][string]$SdkDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$IncludeDir,
    [string]$CompareSdkDir
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path "$PSScriptRoot/../..").Path
$sdk = (Resolve-Path $SdkDir).Path
if ($CompareSdkDir) { $compare = (Resolve-Path $CompareSdkDir).Path }
if (-not $IncludeDir) {
    $IncludeDir = Join-Path $sdk 'source/include'
    if (-not (Test-Path "$IncludeDir/xui.h")) { $IncludeDir = Join-Path $repo 'include' }
}
$headers = (Resolve-Path $IncludeDir).Path
$out = (New-Item -ItemType Directory -Force $OutDir).FullName
$primary = (New-Item -ItemType Directory -Force (Join-Path $out 'primary')).FullName
$temp = (New-Item -ItemType Directory -Force (Join-Path $out 'tmp')).FullName
$exe = Join-Path $primary 'xui_chart_win32_range_test.exe'
$oldTmp, $oldTemp = $env:TMP, $env:TEMP
try {
    $env:TMP = $env:TEMP = $temp
    Push-Location $repo
    try {
        & gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 `
            "-I$headers" '@config/includes.rsp' -o $exe `
            "$PSScriptRoot/xui_chart_win32_range_test.c" "$sdk/xge.lib" -luser32 -lm
        if ($LASTEXITCODE -ne 0) { throw "Chart range test compile failed: $LASTEXITCODE" }
    } finally { Pop-Location }

    Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $primary
    Write-Host "Primary SDK: $sdk"
    & $exe
    $primaryStatus = $LASTEXITCODE
    if (-not $CompareSdkDir) { exit $primaryStatus }
    if ($primaryStatus -notin 0, 1) { throw "Primary SDK test setup failed: $primaryStatus" }

    $candidate = (New-Item -ItemType Directory -Force (Join-Path $out 'compare')).FullName
    Copy-Item -LiteralPath $exe -Destination $candidate
    Copy-Item -LiteralPath "$compare/xge.dll" -Destination $candidate
    $compareExe = Join-Path $candidate (Split-Path -Leaf $exe)
    $hash = (Get-FileHash -LiteralPath $exe).Hash
    if ($hash -ne (Get-FileHash -LiteralPath $compareExe).Hash) { throw 'Comparison EXE hash mismatch' }
    Write-Host "Same-EXE SHA256: $hash"
    Write-Host "Comparison SDK: $compare"
    & $compareExe
    $candidateStatus = $LASTEXITCODE
    Write-Host "Same-EXE exit codes: primary=$primaryStatus comparison=$candidateStatus"
    exit $candidateStatus
} finally {
    $env:TMP, $env:TEMP = $oldTmp, $oldTemp
}
