param(
    [Parameter(Mandatory)][string]$BaselineSdk,
    [Parameter(Mandatory)][string]$CandidateSdk,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateRange(1, 10)][int]$Repeat = 1
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$gcc = (Get-Command gcc -CommandType Application).Source
$baseline = (Resolve-Path -LiteralPath $BaselineSdk).Path
$candidate = (Resolve-Path -LiteralPath $CandidateSdk).Path
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
foreach ($sdk in $baseline, $candidate) {
    foreach ($file in 'xge.dll', 'xge.lib') {
        if (!(Test-Path -LiteralPath "$sdk/$file" -PathType Leaf)) { throw "Missing $sdk/$file" }
    }
}
New-Item -ItemType Directory -Path $out | Out-Null
$exe = Join-Path $out 'xui_cascader_win32_events_test.exe'
$originalPath = $env:PATH

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    if (Test-Path -LiteralPath 'xge.dll') { throw 'A repository-local xge.dll would override the selected SDK.' }
    & $gcc -std=c11 -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 '@config/includes.rsp' `
        -o $exe tests/xui/xui_cascader_win32_events_test.c tests/xui/xui_test_proxy.c "$baseline/xge.lib" `
        -lgdi32 -luser32 -lole32 -loleaut32 -luuid -lm 2>&1 | Tee-Object -FilePath "$out/build.log"
    if ($LASTEXITCODE -ne 0) { throw "Probe compilation failed: $LASTEXITCODE" }
    $binaries = @($exe, "$baseline/xge.dll", "$candidate/xge.dll")
    $hashes = Get-FileHash -LiteralPath $binaries
    $hashes | Export-Csv -LiteralPath "$out/binaries.csv" -NoTypeInformation

    $failed = $false
    for ($trial = 1; $trial -le $Repeat; $trial++) {
        foreach ($run in 'baseline', 'candidate') {
            $sdk = if ($run -eq 'baseline') { $baseline } else { $candidate }
            $env:PATH = "$sdk;$originalPath"
            $log = "$out/$run-$trial.log"
            & $exe 2>&1 | Tee-Object -FilePath $log
            $code = $LASTEXITCODE
            "$run trial=$trial exit=$code" | Tee-Object -FilePath "$out/results.txt" -Append
            $expected = "provider DLL: $(Join-Path $sdk 'xge.dll')"
            if (!(Select-String -LiteralPath $log -SimpleMatch $expected -Quiet) -or
                ($run -eq 'baseline' -and $code -notin 0, 1) -or ($run -eq 'candidate' -and $code -ne 0)) {
                $failed = $true
            }
        }
    }
    if (Compare-Object $hashes (Get-FileHash -LiteralPath $binaries) -Property Path, Hash) {
        throw 'The executable or a selected DLL changed during the comparison.'
    }
    if ($failed) { exit 1 }
} finally {
    $env:PATH = $originalPath
    Pop-Location
}
