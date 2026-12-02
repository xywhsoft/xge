param(
    [Parameter(Mandatory)][string]$VerifiedSdk,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly,
    [switch]$ReuseTests
)

$ErrorActionPreference = 'Stop'
$gcc = (Get-Command gcc -CommandType Application).Source
$VerifiedSdk = (Resolve-Path -LiteralPath $VerifiedSdk).Path.Replace('\', '/')
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if ($OutDir -eq $VerifiedSdk -or $OutDir.StartsWith("$VerifiedSdk/", [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Use an isolated output directory.'
}
$template = Get-Content -LiteralPath "$VerifiedSdk/link.rsp" -Raw
$object = 'src_xui_controls_xui_cascader.c.o'
$pattern = '(?m)^"[^"\r\n]*/' + [regex]::Escape($object) + '"\r?$'
if ([regex]::Matches($template, $pattern).Count -ne 1 -or
    !$template.Contains("$VerifiedSdk/xge.dll") -or !$template.Contains("$VerifiedSdk/xge.lib")) {
    throw 'The baseline response file must name its own DLL and import library, and one Cascader object.'
}

function Compile([string[]]$Arguments, [string]$Log) {
    & $gcc @Arguments 2>&1 | Tee-Object -FilePath $Log | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Compiler exited $LASTEXITCODE; see $Log" }
}

function Relink([string]$Destination, [switch]$Candidate, [switch]$Fault) {
    New-Item -ItemType Directory -Force -Path $Destination | Out-Null
    $rsp = $template.Replace("$VerifiedSdk/xge.dll", "$Destination/xge.dll").Replace("$VerifiedSdk/xge.lib", "$Destination/xge.lib")
    if ($Candidate) { $rsp = [regex]::Replace($rsp, $pattern, ('"' + "$OutDir/candidate/$object" + '"')) }
    if ($Fault) {
        $rsp = $rsp.TrimEnd() + "`n`"-Wl,--wrap=xrtStrDup,--wrap=xrtFree,--wrap=xrtCalloc,--wrap=xrtOwnershipMutationBegin,--wrap=xuiScrollViewSetContentSize`"`n`"$OutDir/test/fault_wrap.o`"`n"
    }
    Set-Content -LiteralPath "$Destination/link.rsp" -Value $rsp -Encoding ascii
    Compile @("@$Destination/link.rsp") "$Destination/link.log"
}

function Run-Test([string]$Sdk, [string]$Label, [string]$Test) {
    $log = "$OutDir/test/$Label-$Test.log"
    $info = [System.Diagnostics.ProcessStartInfo]::new("$OutDir/test/$Test.exe")
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.WorkingDirectory = (Get-Location).Path
    $info.Environment['PATH'] = "$Sdk;$env:PATH"
    $process = [System.Diagnostics.Process]::Start($info)
    try {
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if ($process.WaitForExit(60000)) { $result = $process.ExitCode }
        else { $process.Kill(); $process.WaitForExit(); $result = 124 }
        ($stderr.Result + $stdout.Result) | Tee-Object -FilePath $log | Out-Host
        Write-Host "$Label $Test exit=$result ($Sdk/xge.dll)"
        return $result
    } finally {
        $process.Dispose()
    }
}

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    New-Item -ItemType Directory -Force -Path "$OutDir/test", "$OutDir/candidate" | Out-Null
    if ((Test-Path -LiteralPath "$OutDir/test/xge.dll") -or (Test-Path -LiteralPath 'xge.dll')) {
        throw 'A local xge.dll would override the selected audit DLL.'
    }
    $flags = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $faultTest = 'xui_cascader_round51_resources_test'
    $regularTests = @('xui_cascader_test', 'xui_cascader_interaction_test', 'xui_cascader_round35_keyboard_visibility_test',
        'xui_cascader_win32_activation_test', 'xui_cascader_win32_accessibility_test')
    $tests = @($faultTest) + $regularTests
    $hashes = "$OutDir/test/exe-sha256.csv"
    $executables = $tests | ForEach-Object { "$OutDir/test/$_.exe" }
    if (!$ReuseTests) {
        foreach ($test in $tests) {
            Compile ($flags + @('-o', "$OutDir/test/$test.exe", "tests/xui/$test.c", 'tests/xui/xui_test_proxy.c',
                "$VerifiedSdk/xge.lib", '-lm', '-lgdi32', '-luser32', '-lole32', '-loleaut32', '-luuid', '-limm32')) "$OutDir/test/$test-build.log"
        }
        Compile ($flags + @('-c', 'tests/xui/xui_cascader_round51_fault_wrap.c', '-o', "$OutDir/test/fault_wrap.o")) "$OutDir/test/fault-wrap-build.log"
        Get-FileHash -LiteralPath $executables | Export-Csv -LiteralPath $hashes -NoTypeInformation
    } elseif (Compare-Object (Import-Csv -LiteralPath $hashes) (Get-FileHash -LiteralPath $executables) -Property Path,Hash) {
        throw 'The existing test executables do not match the original hashes.'
    }
    Relink "$OutDir/baseline-fault" -Fault
    if ((Run-Test "$OutDir/baseline-fault" baseline-fault $faultTest) -notin @(0,1)) { throw 'Baseline fault test did not complete.' }
    if (!$BaselineOnly) {
        Compile ($flags + @('-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL', '-DXGE_BUILD_PROFILE=0',
            '-c', 'src/xui/controls/xui_cascader.c', '-o', "$OutDir/candidate/$object")) "$OutDir/candidate/build.log"
        Relink "$OutDir/candidate" -Candidate
        Relink "$OutDir/candidate-fault" -Candidate -Fault
        if ((Run-Test "$OutDir/candidate-fault" candidate-fault $faultTest) -ne 0) { throw 'Candidate fault test failed.' }
    }
    foreach ($test in $regularTests) {
        if ((Run-Test $VerifiedSdk baseline $test) -ne 0) { throw "Baseline failed $test." }
        if (!$BaselineOnly -and (Run-Test "$OutDir/candidate" candidate $test) -ne 0) { throw "Candidate failed $test." }
    }
} finally {
    Pop-Location
}
