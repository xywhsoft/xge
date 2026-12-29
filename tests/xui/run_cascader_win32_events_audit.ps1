param(
    [Parameter(Mandatory)][string]$BaselineSdk,
    [Parameter(Mandatory)][string]$CandidateSdk,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateRange(1, 10)][int]$Repeat = 1,
    [switch]$SelectionCost
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$gcc = (Get-Command gcc.exe -CommandType Application -TotalCount 1).Source
$python = (Get-Command python.exe -CommandType Application -TotalCount 1).Source
$sdks = [ordered]@{
    baseline = (Resolve-Path -LiteralPath $BaselineSdk).Path
    candidate = (Resolve-Path -LiteralPath $CandidateSdk).Path
}
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
foreach ($sdk in $sdks.Values) {
    foreach ($file in 'link.rsp', 'xge_build_config.h') {
        if (!(Test-Path -LiteralPath "$sdk/$file" -PathType Leaf)) { throw "Missing $sdk/$file" }
    }
}
New-Item -ItemType Directory -Path $out | Out-Null
$probes = @{}
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    # Link the test recorder and optional selection counter against each SDK's own objects.
    $flags = @('-std=gnu11', '-O2', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-cast-function-type',
        'tests/xui/xui_cascader_win32_events_test.c')
    if ($SelectionCost) {
        $flags += @('-DXUI_AUDIT_SELECTION_COST', 'tests/xui/xui_native_cache_alloc_wrap.c')
    }
    foreach ($run in $sdks.Keys) {
        $exe = Join-Path $out "$run.exe"
        $probes[$run] = $exe
        & $python tests/xui/run_internal.py --sdk $sdks[$run] --link $gcc @flags -o $exe 2>&1 |
            Tee-Object -FilePath "$out/$run-build.log"
        if ($LASTEXITCODE -ne 0) { throw "$run probe compilation failed: $LASTEXITCODE" }
    }
    $binaries = @($probes.Values)
    $hashes = Get-FileHash -LiteralPath $binaries
    $hashes | Export-Csv -LiteralPath "$out/binaries.csv" -NoTypeInformation
    $failed = $false
    for ($trial = 1; $trial -le $Repeat; $trial++) {
        foreach ($run in $sdks.Keys) {
            $exe = $probes[$run]
            $log = "$out/$run-$trial.log"
            & $exe 2>&1 | Tee-Object -FilePath $log
            $code = $LASTEXITCODE
            "$run trial=$trial exit=$code" | Tee-Object -FilePath "$out/results.txt" -Append
            if (!(Select-String -LiteralPath $log -SimpleMatch "provider module: $exe" -Quiet) -or
                ($SelectionCost -and !(Select-String -LiteralPath $log -Pattern '^native selection reads: [0-9]+ in 64 warm queries$' -Quiet)) -or
                ($run -eq 'baseline' -and $code -notin 0, 1) -or ($run -eq 'candidate' -and $code -ne 0)) {
                $failed = $true
            }
        }
    }
    if (Compare-Object $hashes (Get-FileHash -LiteralPath $binaries) -Property Path, Hash) {
        throw 'A linked test executable changed during the comparison.'
    }
    if ($failed) { exit 1 }
} finally {
    Pop-Location
    foreach ($exe in $probes.Values) {
        if (Test-Path -LiteralPath $exe -PathType Leaf) { Remove-Item -LiteralPath $exe }
    }
}
