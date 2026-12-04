#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$OutDir,
    [Parameter(Mandatory)][string]$BaselineDir,
    [ValidateRange(1, 5)][int]$Repetitions = 3,
    [switch]$IncludeLegacy
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
$r145 = 'EB94A5A9F114EC82840A18E549F291B97B61C7CB68373DF775394EBC37026A19'
if ((Get-FileHash -LiteralPath "$sdk/xge.dll").Hash -ne $r145) { throw 'Expected pinned R145 DLL' }
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$source = 'src/xui/controls/xui_property_grid.c'
$test = 'tests/xui/xui_property_grid_win32_uia_test.c'
$object = $source.Replace('/', '_') + '.o'
$exe = 'xui_property_grid_win32_uia_test.exe'

function Get-NamedExports([string]$Dll) {
    $inNames = $false
    foreach ($line in (& objdump -p $Dll)) {
        if ($line -match '^\[Ordinal/Name Pointer\] Table -- Ordinal Base (\d+)') { $inNames = $true; continue }
        if ($inNames -and $line -match '^\s*\[\s*\d+\]\s+\+base\[\s*(\d+)\]\s+\S+\s+(\S+)') {
            "$($Matches[1]) $($Matches[2])"
        }
        if ($inNames -and $line -match '^\s*$') { break }
    }
    if ($LASTEXITCODE -ne 0) { throw "Export dump failed: $Dll" }
}

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    New-Item -ItemType Directory -Path $baseline, $candidate | Out-Null
    Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $dllFlags = @('-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL', '-DXGE_BUILD_PROFILE=0', '-DXGE_ENABLE_HARFBUZZ=1')
    & gcc @flags @dllFlags -c $source -o "$candidate/$object"
    if ($LASTEXITCODE -ne 0) { throw "Compile failed: $source" }
    $rsp = Get-Content -LiteralPath "$sdk/link.rsp"
    $old = @($rsp | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
    if ($old.Count -ne 1) { throw "Expected one link object for $source" }
    $replace = @{
        $old[0] = "$candidate/$object"
        "$sdk/xge.dll" = "$candidate/xge.dll"
        "-Wl,--out-implib,$sdk/xge.lib" = "-Wl,--out-implib,$candidate/xge.lib"
    }
    foreach ($key in $replace.Keys) {
        if (@($rsp | Where-Object { $_.Trim('"') -eq $key }).Count -ne 1) { throw "Expected one link entry for $key" }
    }
    $rsp | ForEach-Object {
        $argument = $_.Trim('"')
        if ($replace.ContainsKey($argument)) { '"{0}"' -f $replace[$argument] } else { $_ }
    } | Set-Content -LiteralPath "$candidate/link.rsp" -Encoding ascii
    & gcc "@$candidate/link.rsp"
    if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }
    $oldExports = @(Get-NamedExports "$baseline/xge.dll")
    $newExports = @(Get-NamedExports "$candidate/xge.dll")
    if ($oldExports.Count -ne 6576 -or ($oldExports -join '|') -cne ($newExports -join '|')) {
        throw 'Named exports or ordinals differ'
    }
    $newExports | Set-Content -LiteralPath "$candidate/named-exports.txt"
    Write-Host "$($newExports.Count) named exports and ordinals unchanged"
    $testLibs = @("$sdk/xge.lib", '-Wl,--no-insert-timestamp', '-lole32', '-loleaut32', '-luser32')
    & gcc @flags -std=c11 $test tests/xui/xui_test_proxy.c -o "$baseline/$exe" @testLibs
    if ($LASTEXITCODE -ne 0) { throw 'Probe build failed' }
    Copy-Item -LiteralPath "$baseline/$exe" -Destination $candidate
    Get-FileHash -LiteralPath @("$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $old[0], $source, $test,
        "$baseline/$exe", "$candidate/$exe", "$candidate/xge.dll", "$candidate/xge.lib", "$candidate/$object") |
        Export-Csv -NoTypeInformation -LiteralPath "$out/sha256.csv"

    $modes = @('eligibility', 'values')
    if ($IncludeLegacy) { $modes += 'legacy-private' }
    $results = foreach ($round in 1..$Repetitions) {
        foreach ($dir in @($baseline, $candidate)) {
            foreach ($mode in $modes) {
                $log = "$dir/$mode-$round.log"
                & "$dir/$exe" "--$mode" 2>&1 | Set-Content -LiteralPath $log
                $exitCode = $LASTEXITCODE
                $summary = Get-Content -LiteralPath $log -Tail 1
                $expectedExit = if ($dir -eq $baseline -and $mode -eq 'eligibility') { 2 } else { 0 }
                $expectedFailures = if ($expectedExit -eq 2) { 4 } else { 0 }
                $passed = $exitCode -eq $expectedExit -and $summary -match "checks, $expectedFailures regressions$"
                if ($mode -eq 'eligibility') {
                    $rootPassed = Select-String -LiteralPath $log -SimpleMatch 'Win32 UIA root: 6 checks, 0 regressions' -Quiet
                    $passed = $passed -and $rootPassed
                }
                $build = [IO.Path]::GetFileName($dir)
                Write-Host "[$build] $mode #$round exit=$exitCode $summary"
                [pscustomobject]@{ Build = $build; Scenario = $mode; Round = $round; Exit = $exitCode;
                    ExpectedExit = $expectedExit; Match = $passed; Summary = $summary }
            }
        }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    if ($results | Where-Object { -not $_.Match }) { exit 1 }
} finally { Pop-Location }
