# Relink the specified verified SDK without rebuilding any shared translation units.
param(
    [Parameter(Mandatory)][string]$VerifiedSdk,
    [Parameter(Mandatory)][string]$BuildReport,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$InjectAllocationFailure,
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$VerifiedSdk = (Resolve-Path -LiteralPath $VerifiedSdk).Path.Replace('\', '/')
$report = Get-Content -LiteralPath $BuildReport -Raw | ConvertFrom-Json
$gcc = $report.compiler[0]
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if ($OutDir -eq $VerifiedSdk -or $OutDir.StartsWith("$VerifiedSdk/", [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Use a separate output directory for the audit.'
}

$template = Get-Content -LiteralPath "$VerifiedSdk/link.rsp" -Raw
$panelPattern = '(?m)^"[^"\r\n]*/src_xui_controls_xui_panel\.c\.o"\r?$'
if ([regex]::Matches($template, $panelPattern).Count -ne 1 -or
    !$template.Contains("$VerifiedSdk/xge.dll") -or !$template.Contains("$VerifiedSdk/xge.lib")) {
    throw 'The verified response file must name its own DLL, import library, and one Panel object.'
}

function Invoke-Compiler([string[]]$Arguments, [string]$Log) {
    & $gcc @Arguments 2>&1 | Tee-Object -FilePath $Log | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Compiler exited $LASTEXITCODE; see $Log" }
}

function Build-Relink([string]$Destination, [switch]$ReplacePanel, [switch]$WithFault) {
    New-Item -ItemType Directory -Force -Path $Destination | Out-Null
    $rsp = $template.Replace("$VerifiedSdk/xge.dll", "$Destination/xge.dll").Replace("$VerifiedSdk/xge.lib", "$Destination/xge.lib")
    if ($ReplacePanel) {
        $rsp = [regex]::Replace($rsp, $panelPattern, ('"' + "$OutDir/candidate/src_xui_controls_xui_panel.c.o" + '"'))
    }
    if ($WithFault) {
        $rsp = $rsp.TrimEnd() + "`n`"-Wl,--wrap=xrtMalloc,--wrap=xrtOwnershipMutationBegin,--wrap=xuiInternalFontSlotBegin,--wrap=xuiInternalResourceSlotRestore`"`n`"$OutDir/test/font_alloc_wrap.o`"`n"
    }
    Set-Content -LiteralPath "$Destination/link.rsp" -Value $rsp -Encoding ascii
    Invoke-Compiler @("@$Destination/link.rsp") "$Destination/link.log"
}

function Invoke-Test([string]$Sdk, [string]$Name, [string]$Test, [string[]]$Arguments = @()) {
    $previousPath = $env:PATH
    try {
        $env:PATH = "$Sdk;$previousPath"
        & "$OutDir/test/$Test.exe" @Arguments 2>&1 | Tee-Object -FilePath "$OutDir/test/$Name-$Test.log" | Out-Host
        $status = $LASTEXITCODE
        Write-Host "$Name $Test exit=$status ($Sdk/xge.dll)"
        return $status
    } finally {
        $env:PATH = $previousPath
    }
}

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    New-Item -ItemType Directory -Force -Path "$OutDir/test", "$OutDir/candidate" | Out-Null
    if ((Test-Path -LiteralPath "$OutDir/test/xge.dll") -or (Test-Path -LiteralPath 'xge.dll')) {
        throw 'A local xge.dll would override the test SDK.'
    }
    $font = 'res/xui/document_web/fonts/KaTeX_Main-Regular.ttf'
    $tests = @('xui_panel_font_failure_test', 'xui_panel_font_pixel_test', 'xui_panel_test',
        'xui_panel_round37_test', 'xui_panel_round42_test', 'xui_panel_win32_accessibility_test')
    $testFlags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    foreach ($test in $tests) {
        Invoke-Compiler ($testFlags + @('-o', "$OutDir/test/$test.exe", "tests/xui/$test.c",
            'tests/xui/xui_test_proxy.c', "$VerifiedSdk/xge.lib", '-lm', '-luser32',
            '-lole32', '-loleaut32', '-luuid', '-limm32')) "$OutDir/test/$test-build.log"
    }
    Get-FileHash -LiteralPath ($tests | ForEach-Object { "$OutDir/test/$_.exe" }) |
        Export-Csv -LiteralPath "$OutDir/test/exe-sha256.csv" -NoTypeInformation

    if (!$BaselineOnly) {
        Invoke-Compiler ($report.flags + @('-c', 'src/xui/controls/xui_panel.c', '-o',
            "$OutDir/candidate/src_xui_controls_xui_panel.c.o")) "$OutDir/candidate/panel-build.log"
        Build-Relink "$OutDir/candidate" -ReplacePanel
    }
    foreach ($test in $tests) {
        $testArgs = if ($test -eq 'xui_panel_font_pixel_test') { @($font) } else { @() }
        $baseline = Invoke-Test $VerifiedSdk 'baseline' $test $testArgs
        $candidate = if ($BaselineOnly) { 0 } else { Invoke-Test "$OutDir/candidate" 'candidate' $test $testArgs }
        if ($baseline -ne 0 -or $candidate -ne 0) { throw "A production DLL failed $test." }
    }

    if ($InjectAllocationFailure) {
        Invoke-Compiler ($report.flags + @('-Werror', '-c', 'tests/xui/xui_panel_font_alloc_wrap.c',
            '-o', "$OutDir/test/font_alloc_wrap.o")) "$OutDir/test/font-alloc-wrap-build.log"
        Build-Relink "$OutDir/baseline-fault" -WithFault
        if (!$BaselineOnly) { Build-Relink "$OutDir/candidate-fault" -ReplacePanel -WithFault }
        foreach ($test in $tests[0..1]) {
            $testArgs = if ($test -eq 'xui_panel_font_pixel_test') { @($font, '--alloc-fault') } else { @('--alloc-fault') }
            $baselineFault = Invoke-Test "$OutDir/baseline-fault" 'baseline-fault' $test $testArgs
            $candidateFault = if ($BaselineOnly) { 0 } else { Invoke-Test "$OutDir/candidate-fault" 'candidate-fault' $test $testArgs }
            if (($BaselineOnly -and $baselineFault -ne 0) -or $baselineFault -notin @(0, 1) -or
                $candidateFault -ne 0) { throw "The fault comparison failed for $test." }
        }
    }
} finally {
    Pop-Location
}
