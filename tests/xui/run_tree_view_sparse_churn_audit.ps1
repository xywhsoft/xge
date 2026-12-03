param(
    [Parameter(Mandatory)][string]$OutDir,
    [Parameter(Mandatory)][string]$CandidateDir,
    [string]$BaselineDir = (Join-Path $env:LOCALAPPDATA 'Temp/codex-r116-confirmed/merged'),
    [string]$InstrumentedDir,
    [ValidateRange(1, 10)][int]$Repeats = 3,
    [switch]$VerifyMemory,
    [switch]$SkipBatch
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if ($VerifyMemory -and $Repeats -lt 3) { throw 'Memory calibration requires at least three pairs per DLL' }
$root = (Resolve-Path "$PSScriptRoot/../..").Path.Replace('\', '/')
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$pins = [ordered]@{
    "$sdk/xge.dll" = '3DC6EF9A448272B2B62FA467E16505CC5D9056A19A1BEC6D40FDA4E1318D0DF9'
    "$sdk/xge.lib" = '7A86101DCAB40418756B5D4DC0A934904FE5745537C13DBF7ED97A2448F5BD2C'
    "$sdk/link.rsp" = '4D55AD34938FA4F3BDD551E99FE5B974BBED80653C3FCF78EEE69BF55BA448CB'
}
$inputs = Get-FileHash -LiteralPath @($pins.Keys)
foreach ($entry in $inputs) {
    if ($pins[$entry.Path.Replace('\', '/')] -cne $entry.Hash) { throw "Pin mismatch: $($entry.Path)" }
}
$sides = [ordered]@{baseline = $sdk; candidate = (Resolve-Path -LiteralPath $CandidateDir).Path}
if ($InstrumentedDir) { $sides.instrumented = (Resolve-Path -LiteralPath $InstrumentedDir).Path }
$identity = 'xui_tree_view_round77_accessible_identity_test'
$batch = 'xui_tree_view_win32_batch_state_test'
$tests = @($identity)
if (!$SkipBatch) { $tests += $batch }
New-Item -ItemType Directory -Path (@("$out/tmp", "$out/pinned") + @($sides.Keys | ForEach-Object { "$out/$_" })) | Out-Null
$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
$exeHashes, $dllHashes = @{}, @{}

function Run-Probe($side, $test, $mode, $trial, [string[]]$arguments) {
    $dir = "$out/$side"
    $log = "$dir/$mode-$trial.log"
    if ((Get-FileHash -LiteralPath "$dir/$test.exe").Hash -cne $exeHashes[$test]) { throw "EXE changed: $dir/$test.exe" }
    if ((Get-FileHash -LiteralPath "$dir/xge.dll").Hash -cne $dllHashes[$side]) { throw "DLL changed: $dir/xge.dll" }
    Push-Location -LiteralPath $dir
    try {
        & ".\$test.exe" @arguments 2>&1 | Tee-Object -FilePath $log | Out-Host
        $code = $LASTEXITCODE
    } finally { Pop-Location }
    $growth = $null
    $matched = $code -eq 0
    if ($mode -in 'stable', 'replace') {
        $final = @(Select-String -LiteralPath $log -Pattern '^Churn .* rounds=1024 .* provider-private-growth=(-?\d+) bytes')
        $matched = $matched -and $final.Count -eq 1
        if ($final.Count -eq 1) { $growth = [long]$final[0].Matches[0].Groups[1].Value }
    }
    if ($mode -eq 'batch' -and $side -eq 'baseline') {
        $expected = @('mixed enabled (ancestor first): mask transfers from row to ancestor: FAIL',
            'mixed enabled + publication (ancestor first): Toggle only: FAIL')
        $failures = @(Get-Content -LiteralPath $log | Where-Object { $_ -clike '*: FAIL' })
        $matched = $code -eq 1 -and (($expected -join "`n") -ceq ($failures -join "`n"))
    }
    Write-Host "[$side] $mode trial=$trial exit=$code matched=$matched"
    [pscustomobject]@{ Side = $side; Mode = $mode; Trial = $trial; Exit = $code; Matched = $matched
        ProviderPrivateGrowth = $growth; ExeSHA256 = $exeHashes[$test]; DllSHA256 = $dllHashes[$side] }
}

try {
    $inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0',
        "-I$sdk/source/include", "-I$sdk/source/src/xui/accessibility")
    $flags += @(Get-Content -LiteralPath "$root/config/includes.rsp" | ForEach-Object { "-I$root/" + $_.Substring(2) })
    Push-Location -LiteralPath "$out/pinned"
    try {
        foreach ($test in $tests) {
            & gcc @flags "$root/tests/xui/$test.c" "$root/tests/xui/xui_test_proxy.c" "$sdk/xge.lib" `
                -o "$out/pinned/$test.exe" '-Wl,--no-insert-timestamp' -luser32 -lole32 -loleaut32 -luuid
            if ($LASTEXITCODE) { throw "Compilation failed: $test" }
            $exeHashes[$test] = (Get-FileHash -LiteralPath "$out/pinned/$test.exe").Hash
        }
    } finally { Pop-Location }
    foreach ($side in $sides.Keys) {
        $dll = Join-Path $sides[$side] 'xge.dll'
        $dllHashes[$side] = (Get-FileHash -LiteralPath $dll).Hash
        Copy-Item -LiteralPath $dll -Destination "$out/$side"
        foreach ($test in $tests) { Copy-Item -LiteralPath "$out/pinned/$test.exe" -Destination "$out/$side" }
    }
    $rows = @(
        for ($i = 1; $i -le $Repeats; ++$i) {
            $order = if ($i % 2) { 'baseline', 'candidate' } else { 'candidate', 'baseline' }
            foreach ($side in $order) {
                $modes = if (($i % 2) -eq ($side -eq 'baseline')) { 'stable', 'replace' } else { 'replace', 'stable' }
                foreach ($mode in $modes) { Run-Probe $side $identity $mode $i @("--churn-$mode") }
            }
        }
        foreach ($side in 'baseline', 'candidate') {
            Run-Probe $side $identity 'retirement' 1 @('--retirement')
            if (!$SkipBatch) { Run-Probe $side $batch 'batch' 1 @() }
        }
        if ($InstrumentedDir) {
            foreach ($mode in 'stable', 'replace') {
                Run-Probe 'instrumented' $identity $mode 1 @("--churn-$mode", '--cache-counters')
            }
        }
    )
    $rows | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    $mismatch = @($rows | Where-Object { !$_.Matched })
    $memoryStatus = 'diagnostic only'
    if ($VerifyMemory) {
        $memoryStatus = 'inconclusive: missing or failing churn runs'
        $churn = @($rows | Where-Object { $_.Side -ne 'instrumented' -and $_.Mode -in 'stable', 'replace' })
        if (!($churn | Where-Object { !$_.Matched })) {
            $stable = @($churn | Where-Object Mode -eq 'stable' | ForEach-Object ProviderPrivateGrowth)
            $stableRange = $stable | Measure-Object -Minimum -Maximum
            $maxStable = ($stable | ForEach-Object { [math]::Abs($_) } | Measure-Object -Maximum).Maximum
            $noise = [math]::Max(4 * [Environment]::SystemPageSize,
                [math]::Max(2 * $maxStable, 4 * ($stableRange.Maximum - $stableRange.Minimum)))
            $excess = foreach ($side in 'baseline', 'candidate') {
                foreach ($i in 1..$Repeats) {
                    $pair = $churn | Where-Object { $_.Side -eq $side -and $_.Trial -eq $i }
                    $delta = ($pair | Where-Object Mode -eq 'replace').ProviderPrivateGrowth -
                        ($pair | Where-Object Mode -eq 'stable').ProviderPrivateGrowth
                    [pscustomobject]@{ Side = $side; Trial = $i; ExcessBytes = $delta }
                }
            }
            $excess | Export-Csv -NoTypeInformation -LiteralPath "$out/memory-pairs.csv"
            $baselineMin = ($excess | Where-Object Side -eq 'baseline' | Measure-Object ExcessBytes -Minimum).Minimum
            $candidateMax = ($excess | Where-Object Side -eq 'candidate' | ForEach-Object { [math]::Abs($_.ExcessBytes) } |
                Measure-Object -Maximum).Maximum
            $memoryStatus = if ($baselineMin -lt 4 * $noise) { 'inconclusive: R116 signal did not clear calibration' }
                elseif ($candidateMax -le $noise) { 'pass' } else { 'fail: candidate outside calibrated band' }
            Write-Host "Memory calibration (bytes): envelope=$noise R116-min-excess=$baselineMin candidate-max-abs-excess=$candidateMax"
        }
    }
    Write-Host "Provider private bytes: $memoryStatus"
    Set-Content -LiteralPath "$out/memory-status.txt" -Value $memoryStatus -Encoding ascii
    if ($mismatch.Count -or ($VerifyMemory -and $memoryStatus -cne 'pass')) { exit 1 }
} finally {
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
