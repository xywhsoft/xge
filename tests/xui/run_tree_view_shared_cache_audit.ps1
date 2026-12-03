param(
    [Parameter(Mandatory)][string]$OutDir,
    [Parameter(Mandatory)][string]$SourceDir,
    [Parameter(Mandatory)][string]$CandidateDir,
    [string]$BaselineRoot = (Join-Path $env:LOCALAPPDATA 'Temp/codex-r123-final'),
    [string]$BaselineCounterDir,
    [string]$CandidateCounterDir
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if ([bool]$BaselineCounterDir -ne [bool]$CandidateCounterDir) { throw 'Supply both counter builds or neither' }
$sdk = (Resolve-Path -LiteralPath $BaselineRoot).Path.Replace('\', '/')
$src = (Resolve-Path -LiteralPath $SourceDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$pins = [ordered]@{
    "$sdk/verified/xge.dll" = '9B6061DD5757FF338485AFE81A6F3D5EA202B4143DC71CB5C55EFED80078E88C'
    "$src/include/xui.h" = '6FEFBB973C2679E518BB8EDF21FC3321B6793A5B6CE3A57BD752F14FD554AFEA'
}
$pins.GetEnumerator() | ForEach-Object {
    if ((Get-FileHash -LiteralPath $_.Key).Hash -cne $_.Value) { throw "Pin mismatch: $($_.Key)" }
}
$sides = [ordered]@{ baseline = "$sdk/verified"; candidate = $CandidateDir }
# For the counter builds, force-include xui_tree_view_cache_probe.h in the
# committed native accessibility TU only, then relink each release object list.
if ($BaselineCounterDir) {
    $sides['baseline-counters'] = $BaselineCounterDir
    $sides['candidate-counters'] = $CandidateCounterDir
}
$test = 'xui_tree_view_win32_shared_cache_test'
$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
New-Item -ItemType Directory -Path (@("$out/tmp") + @($sides.Keys | ForEach-Object { "$out/$_" })) | Out-Null
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
try {
    Get-FileHash -LiteralPath @($pins.Keys + @("$sdk/xge.lib")) |
        Export-Csv -NoTypeInformation -LiteralPath "$out/input-sha256.csv"
    $flags = @(Get-Content -LiteralPath "$src/config/includes.rsp" | ForEach-Object { "-I$src/" + $_.Substring(2) })
    & gcc @flags -O2 -Wall -Wextra -Werror -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 `
        "$PSScriptRoot/$test.c" "$src/tests/xui/xui_test_proxy.c" "$sdk/xge.lib" -o "$out/$test.exe" `
        '-Wl,--no-insert-timestamp' -luser32 -lole32 -loleaut32 -luuid
    if ($LASTEXITCODE) { throw 'Probe compilation failed' }
    $exeHash = (Get-FileHash -LiteralPath "$out/$test.exe").Hash
    foreach ($side in $sides.Keys) {
        $dir = "$out/$side"
        Copy-Item -LiteralPath (Join-Path $sides[$side] 'xge.dll') -Destination $dir
        Copy-Item -LiteralPath "$out/$test.exe" -Destination $dir
    }
    $rows = @(
        foreach ($mode in 'sparse', 'dense') {
            foreach ($side in $sides.Keys) {
                $dir = "$out/$side"
                $log = "$dir/$mode.log"
                $testArgs = @("--$mode")
                if ($side.EndsWith('-counters')) { $testArgs += '--counters' }
                if ((Get-FileHash -LiteralPath "$dir/$test.exe").Hash -cne $exeHash) { throw "Probe changed: $dir" }
                Push-Location -LiteralPath $dir
                try {
                    & ".\$test.exe" @testArgs 2>&1 | Tee-Object -FilePath $log | Out-Host
                    $code = $LASTEXITCODE
                } finally { Pop-Location }
                $native = Select-String -LiteralPath $log -Pattern '^Shared cache native assertions: 8/8$' -Quiet
                $failures = @(Get-Content -LiteralPath $log | Where-Object { $_ -clike '*: FAIL' })
                if ($side -eq 'baseline-counters') {
                    $expected = @('Initial population skips publication scan: FAIL',
                        'Repopulation before update skips publication scan: FAIL')
                    $matched = $native -and $code -eq 1 -and ($failures -join "`n") -ceq ($expected -join "`n") -and
                        (Select-String -LiteralPath $log -Pattern '^Shared cache counter assertions: 4/6$' -Quiet)
                } else {
                    $matched = $native -and $code -eq 0 -and !$failures.Count
                    if ($side -eq 'candidate-counters') {
                        $matched = $matched -and (Select-String -LiteralPath $log -Pattern '^Shared cache counter assertions: 6/6$' -Quiet)
                    }
                }
                Write-Host "[$side] $mode exit=$code matched=$matched"
                [pscustomobject]@{ Side = $side; Warm = $mode; Exit = $code; Matched = $matched
                    ExeSHA256 = $exeHash; DllSHA256 = (Get-FileHash -LiteralPath "$dir/xge.dll").Hash }
            }
        }
    )
    $rows | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    if ($rows | Where-Object { !$_.Matched }) { exit 1 }
} finally {
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
