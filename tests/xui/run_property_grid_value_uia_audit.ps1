#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$BaselineDir = 'E:/codex-build/xge-ui-audit-round113-confirmed/merged',
    [ValidateRange(1, 5)][int]$Repetitions = 1
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$r113 = '304751AB868FAB37A8631C41CC720C83C855D56A76A88CEB2B924A567A9A8B26'
if ((Get-FileHash -LiteralPath "$sdk/xge.dll").Hash -ne $r113) { throw 'Expected pinned R113 DLL' }
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$test = 'xui_property_grid_win32_uia_test'
$sources = @('src/xui/controls/xui_property_grid.c', 'src/xui/accessibility/xui_native_accessibility.c',
    'src/xui/controls/xui_tree_view.c', 'src/xui/core/xui_widget.c')
$inputs = @("$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", "$sdk/source/include/xui.h") + $sources +
    @("tests/xui/$test.c", 'tests/xui/xui_test_proxy.c', 'src/xui/accessibility/xui_native_accessibility_internal.h')
$rsp = Get-Content -LiteralPath "$sdk/link.rsp"
$replace = @{
    "$sdk/xge.dll" = "$candidate/xge.dll"
    "-Wl,--out-implib,$sdk/xge.lib" = "-Wl,--out-implib,$candidate/xge.lib"
}
New-Item -ItemType Directory -Path "$out/tmp", $baseline, $candidate | Out-Null
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $snapshotIncludes = foreach ($line in Get-Content config/includes.rsp) {
        if ($line -match '^-I(include|src/.+)$' -and (Test-Path -LiteralPath "$sdk/source/$($Matches[1])")) {
            "-I$sdk/source/$($Matches[1])"
        }
    }
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0',
        '-Isrc/xui/accessibility') + @($snapshotIncludes) + '@config/includes.rsp'
    $hashes = Get-FileHash -LiteralPath $inputs
    $hashes | Export-Csv -NoTypeInformation -LiteralPath "$out/input-sha256.csv"
    foreach ($source in $sources) {
        $object = $source.Replace('/', '_') + '.o'
        $old = @($rsp | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
        if ($old.Count -ne 1) { throw "Expected one pinned link object for $source" }
        $replace[$old[0]] = "$candidate/$object"
        $warnings = @(if ($source -eq 'src/xui/core/xui_widget.c') { '-Wno-misleading-indentation' })
        & gcc @flags @warnings -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c $source -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw "Build failed: $source" }
    }
    $seen = @{}
    $link = foreach ($line in $rsp) {
        $argument = $line.Trim('"')
        if ($replace.ContainsKey($argument)) {
            $seen[$argument]++
            '"{0}"' -f $replace[$argument]
        } else { $line }
    }
    foreach ($key in $replace.Keys) {
        if ($seen[$key] -ne 1) { throw "Expected one link entry for $key" }
    }
    Set-Content -LiteralPath "$candidate/link.rsp" -Value $link -Encoding ascii
    & gcc "@$candidate/link.rsp"
    if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }
    foreach ($hash in $hashes) {
        if ((Get-FileHash -LiteralPath $hash.Path).Hash -ne $hash.Hash) { throw "Input changed: $($hash.Path)" }
    }
    & gcc @flags "tests/xui/$test.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" -o "$baseline/$test.exe" `
        '-Wl,--no-insert-timestamp' -lole32 -loleaut32 -luser32
    if ($LASTEXITCODE -ne 0) { throw 'Win32 UIA test build failed' }
    Copy-Item -LiteralPath "$baseline/$test.exe" -Destination $candidate
    $exeHash = (Get-FileHash -LiteralPath "$baseline/$test.exe").Hash
    (Get-ChildItem -LiteralPath $candidate -File | Get-FileHash) |
        Export-Csv -NoTypeInformation -LiteralPath "$out/candidate-sha256.csv"
    $results = foreach ($i in 1..$Repetitions) {
        foreach ($dir in @($baseline, $candidate)) {
            $dllHash = (Get-FileHash -LiteralPath "$dir/xge.dll").Hash
            if ($dir -eq $baseline -and $dllHash -ne $r113) { throw 'Baseline DLL copy differs' }
            if ((Get-FileHash -LiteralPath "$dir/$test.exe").Hash -ne $exeHash) { throw 'Executable differs' }
            Push-Location -LiteralPath $dir
            try {
                foreach ($scenario in @('values', 'legacy')) {
                    $argv = @(if ($scenario -eq 'values') { '--values' })
                    $log = "$dir/$scenario-$i.log"
                    & ".\$test.exe" @argv 2>&1 | Set-Content -LiteralPath $log
                    $exitCode = $LASTEXITCODE
                    $summary = Get-Content -LiteralPath $log -Tail 1
                    $expected = if ($dir -eq $baseline -and $scenario -eq 'values') { 2 } else { 0 }
                    if ($expected -eq 2 -and ($summary -notmatch ': 5 checks, 3 regressions$' -or
                            -not (Select-String -LiteralPath $log -SimpleMatch 'patterns: text/int/float/enum-label/enum-id/readonly/bool-toggle=0/0/0/0/0/0/0'))) {
                        $expected = -1
                    }
                    Write-Host "[$([IO.Path]::GetFileName($dir))] $scenario #$i exit=$exitCode $summary"
                    [pscustomobject]@{ Build = [IO.Path]::GetFileName($dir); Scenario = $scenario;
                        Run = $i; ExeSHA256 = $exeHash; DllSHA256 = $dllHash; Exit = $exitCode;
                        Expected = $expected; Summary = $summary }
                }
            } finally { Pop-Location }
        }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    if ($results | Where-Object { $_.Exit -ne $_.Expected }) { exit 1 }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
exit 0
