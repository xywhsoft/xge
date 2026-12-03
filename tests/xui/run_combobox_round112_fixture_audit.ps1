#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$SdkDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$BaselineDir,
    [ValidateRange(1, 8)][int]$Pairs = 3,
    [ValidateRange(25, 120)][int]$TimeoutSeconds = 30
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $SdkDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$dlls = [ordered]@{ R112 = "$sdk/xge.dll" }
$expected = @{ R112 = 'E8BAAF93DDA3D881B49A878E227060CDCA3540D1B43580AA65BB0B7F100A7BA0' }
if ($BaselineDir) {
    $baseline = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
    $dlls['R111'] = "$baseline/xge.dll"
    $expected['R111'] = '7B7B89AEF9F9F7BFE7DD88123797C335A168135FE936FA937648DE57F37EAE8E'
}
foreach ($label in $dlls.Keys) {
    if ((Get-FileHash -LiteralPath $dlls[$label]).Hash -ne $expected[$label]) { throw "Unpinned $label DLL" }
}

$test = 'xui_combobox_win32_accessibility_test'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$inputs = Get-FileHash -LiteralPath (@($dlls.Values) + @("$sdk/xge.lib", "$sdk/link.rsp",
    "$sdk/source/include/xui.h", "$repo/tests/xui/$test.c", "$repo/tests/xui/xui_test_proxy.c", "$repo/config/includes.rsp"))
New-Item -ItemType Directory -Path "$out/tmp", "$out/bin" | Out-Null
$inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/input-sha256.csv"
$savedTemp = $env:TEMP, $env:TMP, $env:TMPDIR
$env:TEMP = $env:TMP = $env:TMPDIR = "$out/tmp"

function Invoke-Probe($label, $exe, $exeHash, $mode, $iteration, $argument) {
    $tag = "$label-$iteration-$mode"
    $stdout = "$out/$tag.stdout.log"
    $stderr = "$out/$tag.stderr.log"
    $options = @{
        FilePath = $exe; WorkingDirectory = (Split-Path -Parent $exe); WindowStyle = 'Hidden'; PassThru = $true
        RedirectStandardOutput = $stdout; RedirectStandardError = $stderr
    }
    if ($argument) { $options.ArgumentList = $argument }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $process = Start-Process @options
    $code = $null
    try {
        if (!$process.WaitForExit($TimeoutSeconds * 1000)) {
            try { $process.Kill($true) } catch [InvalidOperationException] { if (!$process.HasExited) { throw } }
            if (!$process.WaitForExit(5000)) { throw "Could not reap timed-out test: $tag" }
            $result = 'outer-timeout'
        } else {
            $code = $process.ExitCode
            $result = switch ($code) {
                0 { 'pass' }
                3 {
                    if ($mode -eq 'inherited' -and (Select-String -LiteralPath $stderr -Quiet `
                        -Pattern 'local before COM: .*\(desktop mismatch\)$')) { 'desktop-mismatch' }
                    else { 'desktop-fixture-error' }
                }
                124 { 'host-pump-timeout' }
                default { 'test-failed' }
            }
        }
    } finally { $process.Dispose() }
    $last = Get-Content -LiteralPath $stderr -Tail 1
    Write-Host "$tag $result exit=$code ($($clock.ElapsedMilliseconds) ms): $last"
    [pscustomobject]@{ Sdk = $label; Iteration = $iteration; Mode = $mode; Result = $result; Exit = $code
        Milliseconds = $clock.ElapsedMilliseconds; ExeSHA256 = $exeHash; DllSHA256 = $expected[$label]
        LastStage = $last; Stdout = $stdout; Stderr = $stderr }
}

Push-Location -LiteralPath $repo
try {
    $exe = "$out/bin/$test.exe"
    $compile = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0',
        "-I$sdk/source/include", '@config/includes.rsp', "tests/xui/$test.c", 'tests/xui/xui_test_proxy.c',
        "$sdk/xge.lib", '-o', $exe, '-Wl,--no-insert-timestamp', '-luser32', '-lole32', '-loleaut32', '-luuid')
    & gcc --version | Set-Content -LiteralPath "$out/build.log"
    ('gcc ' + (($compile | ForEach-Object { '"' + $_ + '"' }) -join ' ')) | Add-Content -LiteralPath "$out/build.log"
    & gcc @compile 2>&1 | Add-Content -LiteralPath "$out/build.log"
    if ($LASTEXITCODE -ne 0) { throw "ComboBox UIA build failed; see $out/build.log" }
    $hash = (Get-FileHash -LiteralPath $exe).Hash
    $results = foreach ($label in $dlls.Keys) {
        $dir = "$out/$label"
        New-Item -ItemType Directory -Path $dir | Out-Null
        Copy-Item -LiteralPath $exe -Destination $dir
        Copy-Item -LiteralPath $dlls[$label] -Destination "$dir/xge.dll"
        $runExe = "$dir/$test.exe"
        if ((Get-FileHash -LiteralPath $runExe).Hash -ne $hash -or
            (Get-FileHash -LiteralPath "$dir/xge.dll").Hash -ne $expected[$label]) { throw "Copied artifacts differ: $label" }
        for ($i = 1; $i -le $Pairs; $i++) {
            if ($i % 2 -eq 0) { Invoke-Probe $label $runExe $hash 'attached' $i $null }
            Invoke-Probe $label $runExe $hash 'inherited' $i '--check-inherited-desktop'
            if ($i % 2 -ne 0) { Invoke-Probe $label $runExe $hash 'attached' $i $null }
        }
        Invoke-Probe $label $runExe $hash 'model' 1 '--model'
        Invoke-Probe $label $runExe $hash 'remote' 1 '--remote'
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($inputFile in $inputs) {
        if ((Get-FileHash -LiteralPath $inputFile.Path).Hash -ne $inputFile.Hash) { throw "Input changed: $($inputFile.Path)" }
    }
    if ($results | Where-Object Result -NotIn @('pass', 'desktop-mismatch')) {
        throw "ComboBox fixture audit failed; see $out/results.csv"
    }
} finally {
    Pop-Location
    $env:TEMP, $env:TMP, $env:TMPDIR = $savedTemp
}
