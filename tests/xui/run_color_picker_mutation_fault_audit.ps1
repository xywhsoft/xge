param(
    [Parameter(Mandatory)][string]$VerifiedSdk,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly,
    [switch]$SkipNative
)

$ErrorActionPreference = 'Stop'
$gcc = (Get-Command gcc -CommandType Application).Source
$VerifiedSdk = (Resolve-Path -LiteralPath $VerifiedSdk).Path.Replace('\', '/')
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if ($OutDir -eq $VerifiedSdk -or $OutDir.StartsWith("$VerifiedSdk/", [StringComparison]::OrdinalIgnoreCase)) {
    throw 'The audit must not write inside the verified SDK.'
}
$template = Get-Content -LiteralPath "$VerifiedSdk/link.rsp" -Raw
$object = 'src_xui_controls_xui_color_picker.c.o'
$pattern = '(?m)^"[^"\r\n]*/' + [regex]::Escape($object) + '"\r?$'
if ([regex]::Matches($template, $pattern).Count -ne 1 -or
    !$template.Contains("$VerifiedSdk/xge.dll") -or !$template.Contains("$VerifiedSdk/xge.lib")) {
    throw 'The verified response file must name its own DLL, import library, and one ColorPicker object.'
}

function Invoke-Compiler([string[]]$Arguments, [string]$Log) {
    & $gcc @Arguments 2>&1 | Tee-Object -FilePath $Log | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Compiler exited $LASTEXITCODE; see $Log" }
}

function Build-Relink([string]$Destination, [switch]$ReplacePicker, [switch]$WithFault) {
    New-Item -ItemType Directory -Force -Path $Destination | Out-Null
    $rsp = $template.Replace("$VerifiedSdk/xge.dll", "$Destination/xge.dll").Replace("$VerifiedSdk/xge.lib", "$Destination/xge.lib")
    if ($ReplacePicker) {
        $rsp = [regex]::Replace($rsp, $pattern, ('"' + "$OutDir/candidate/$object" + '"'))
    }
    if ($WithFault) {
        $rsp = $rsp.TrimEnd() + "`n`"-Wl,--wrap=xrtMalloc`"`n`"$OutDir/test/alloc_wrap.o`"`n"
    }
    Set-Content -LiteralPath "$Destination/link.rsp" -Value $rsp -Encoding ascii
    Invoke-Compiler @("@$Destination/link.rsp") "$Destination/link.log"
}

function Invoke-Test([string]$Sdk, [string]$Label, [string]$Test) {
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
        if ($process.WaitForExit(60000)) {
            $result = $process.ExitCode
        } else {
            $process.Kill()
            $process.WaitForExit()
            $result = 124
        }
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
        throw 'A local xge.dll would override the test runtime.'
    }
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $faultTest = 'xui_color_picker_mutation_fault_test'
    $regularTests = @('xui_color_picker_test')
    if (!$SkipNative) { $regularTests += 'xui_color_picker_win32_accessibility_test' }
    $tests = @($faultTest) + $regularTests
    foreach ($test in $tests) {
        Invoke-Compiler ($flags + @('-o', "$OutDir/test/$test.exe", "tests/xui/$test.c",
            'tests/xui/xui_test_proxy.c', "$VerifiedSdk/xge.lib", '-lm', '-luser32',
            '-lole32', '-loleaut32')) "$OutDir/test/$test-build.log"
    }
    Get-FileHash -LiteralPath ($tests | ForEach-Object { "$OutDir/test/$_.exe" }) |
        Export-Csv -LiteralPath "$OutDir/test/exe-sha256.csv" -NoTypeInformation

    Invoke-Compiler ($flags + @('-c', 'tests/xui/xui_color_picker_alloc_wrap.c', '-o',
        "$OutDir/test/alloc_wrap.o")) "$OutDir/test/alloc-wrap-build.log"
    Build-Relink "$OutDir/baseline-fault" -WithFault
    if ((Invoke-Test "$OutDir/baseline-fault" 'baseline-fault' $faultTest) -notin @(0, 1)) {
        throw 'Baseline fault test did not complete normally.'
    }
    if (!$BaselineOnly) {
        Invoke-Compiler ($flags + @('-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL', '-DXGE_BUILD_PROFILE=0',
            '-c', 'src/xui/controls/xui_color_picker.c', '-o', "$OutDir/candidate/$object")) "$OutDir/candidate/build.log"
        Build-Relink "$OutDir/candidate" -ReplacePicker
        Build-Relink "$OutDir/candidate-fault" -ReplacePicker -WithFault
        if ((Invoke-Test "$OutDir/candidate-fault" 'candidate-fault' $faultTest) -ne 0) {
            throw 'The candidate fault test failed.'
        }
    }
    foreach ($test in $regularTests) {
        if ((Invoke-Test $VerifiedSdk 'baseline' $test) -ne 0) { throw "Baseline failed $test." }
        if (!$BaselineOnly -and (Invoke-Test "$OutDir/candidate" 'candidate' $test) -ne 0) {
            throw "Candidate failed $test."
        }
    }
} finally {
    Pop-Location
}
