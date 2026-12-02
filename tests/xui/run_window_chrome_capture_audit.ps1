# Compare one build of the Window tests against an SDK and a Window-only relink.
param(
    [Parameter(Mandatory)][string]$BaselineSdk,
    [Parameter(Mandatory)][string]$BuildReport,
    [Parameter(Mandatory)][string]$OutDir
)

$ErrorActionPreference = 'Stop'
$BaselineSdk = (Resolve-Path -LiteralPath $BaselineSdk).Path.Replace('\', '/')
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if ($OutDir -eq $BaselineSdk -or $OutDir.StartsWith("$BaselineSdk/", [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Use a separate output directory for the audit.'
}
$report = Get-Content -LiteralPath $BuildReport -Raw | ConvertFrom-Json
$gcc = $report.compiler[0]
$objdump = Join-Path (Split-Path $gcc) 'objdump.exe'
$object = 'src_xui_controls_xui_window.c.o'
$candidate = "$OutDir/candidate"
$testDir = "$OutDir/test"
$inputs = @('xge.dll', 'xge.lib', 'link.rsp', $object) | ForEach-Object { "$BaselineSdk/$_" }
$before = Get-FileHash -LiteralPath $inputs
$template = Get-Content -LiteralPath "$BaselineSdk/link.rsp" -Raw
foreach ($name in @('xge.dll', 'xge.lib', $object)) {
    $match = [regex]::Escape("$BaselineSdk/$name") + '"'
    if ([regex]::Matches($template, $match).Count -ne 1) {
        throw "The baseline response file must name exactly one baseline $name."
    }
}

function Invoke-Compiler([string[]]$Arguments, [string]$Log) {
    & $gcc @Arguments 2>&1 | Tee-Object -FilePath $Log | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Compiler exited $LASTEXITCODE; see $Log" }
}

function Invoke-WindowTest([string]$Sdk, [string]$Label, [string]$Test) {
    $oldPath = $env:PATH
    try {
        $env:PATH = "$Sdk;$oldPath"
        & "$testDir/$Test.exe" 2>&1 | Tee-Object -FilePath "$testDir/$Label-$Test.log" | Out-Host
        $status = $LASTEXITCODE
        Write-Host "$Label $Test exit=$status ($Sdk/xge.dll)"
        return $status
    } finally {
        $env:PATH = $oldPath
    }
}

function Get-ExportTable([string]$Dll) {
    $dump = & $objdump -p $Dll
    if ($LASTEXITCODE -ne 0) { throw "Cannot inspect exports: $Dll" }
    $dump | ForEach-Object {
        if ($_ -match '^\s*\[\s*\d+\]\s+\+base\[\s*(\d+)\]\s+[0-9a-f]+\s+(\S+)$') {
            '{0}:{1}' -f $Matches[1], $Matches[2]
        }
    }
}

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    New-Item -ItemType Directory -Force -Path $candidate, $testDir | Out-Null
    if ((Test-Path -LiteralPath "$testDir/xge.dll") -or (Test-Path -LiteralPath 'xge.dll')) {
        throw 'A local xge.dll would override the test SDK.'
    }
    $tests = @('xui_window_test', 'xui_window_default_font_test', 'xui_window_pixel_test', 'xui_window_win32_test')
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    foreach ($test in $tests) {
        $sources = @("tests/xui/$test.c", 'tests/xui/xui_test_proxy.c')
        if ($test -eq 'xui_window_pixel_test') { $sources += 'src/xui/controls/xui_window_frame.c' }
        Invoke-Compiler ($flags + @('-o', "$testDir/$test.exe") + $sources +
            @("$BaselineSdk/xge.lib", '-lm', '-luser32', '-lole32')) "$testDir/$test-build.log"
    }
    $executables = $tests | ForEach-Object { "$testDir/$_.exe" }
    $testHashes = Get-FileHash -LiteralPath $executables
    $testHashes | Export-Csv -LiteralPath "$testDir/exe-sha256.csv" -NoTypeInformation

    Invoke-Compiler ($report.flags + @('-Werror', '-c', 'src/xui/controls/xui_window.c', '-o',
        "$candidate/$object")) "$candidate/window-build.log"
    $rsp = $template.Replace("$BaselineSdk/xge.dll", "$candidate/xge.dll").Replace(
        "$BaselineSdk/xge.lib", "$candidate/xge.lib").Replace("$BaselineSdk/$object", "$candidate/$object")
    [IO.File]::WriteAllText("$candidate/link.rsp", $rsp)
    Invoke-Compiler @("@$candidate/link.rsp") "$candidate/link.log"

    $baselineExports = @(Get-ExportTable "$BaselineSdk/xge.dll")
    $candidateExports = @(Get-ExportTable "$candidate/xge.dll")
    if (!$baselineExports.Count -or (($baselineExports -join "`n") -cne ($candidateExports -join "`n"))) {
        throw 'Window relink changed the export names or ordinals, or no exports were parsed.'
    }
    $candidateExports | Set-Content -Encoding ascii -LiteralPath "$candidate/exports.txt"
    $results = foreach ($test in $tests) {
        $old = Invoke-WindowTest $BaselineSdk 'baseline' $test
        $new = Invoke-WindowTest $candidate 'candidate' $test
        $logs = Get-FileHash -LiteralPath @("$testDir/baseline-$test.log", "$testDir/candidate-$test.log")
        [pscustomobject]@{ Test = $test; Baseline = $old; Candidate = $new; SameLogBytes = $logs[0].Hash -eq $logs[1].Hash }
    }
    $results | Export-Csv -LiteralPath "$OutDir/results.csv" -NoTypeInformation
    if (Compare-Object $before (Get-FileHash -LiteralPath $inputs) -Property Path, Hash) {
        throw 'The baseline SDK inputs changed during the audit.'
    }
    if (Compare-Object $testHashes (Get-FileHash -LiteralPath $executables) -Property Path, Hash) {
        throw 'A test executable changed during the DLL comparison.'
    }
    $before | Export-Csv -LiteralPath "$OutDir/baseline-inputs-sha256.csv" -NoTypeInformation
    Write-Host "Identical named exports and ordinals: $($candidateExports.Count)"
    if ($results | Where-Object { $_.Candidate -ne 0 -or ($_.Test -ne 'xui_window_test' -and $_.Baseline -ne 0) -or $_.Baseline -notin @(0, 1) }) {
        throw "Window audit failed; see $OutDir/results.csv"
    }
} finally {
    Pop-Location
}
