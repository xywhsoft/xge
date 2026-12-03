param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateRange(1, 100)][int]$Repeat = 1,
    [switch]$BaselineOnly,
    [switch]$GeometryOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$runs = if ($BaselineOnly) { @($baseline) } else { @($baseline, $candidate) }
$object = 'src_xui_controls_xui_timeline_view.c.o'
$test = 'xui_timeline_win32_events_test'
if (Test-Path -LiteralPath $out) { throw "Use a fresh output directory: $out" }
if (-not (Test-Path -LiteralPath "$sdk/source/include/xui.h")) { throw 'Clean baseline headers are required' }
$baselineFiles = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp"
New-Item -ItemType Directory -Path (@($runs) + "$out/tmp") | Out-Null
$baselineFiles | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
if ((Get-FileHash -LiteralPath "$baseline/xge.dll").Hash -ne $baselineFiles[0].Hash) { throw 'Baseline DLL copy differs' }

$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$oldTrace = $env:XUI_TIMELINE_EVENT_TRACE
$env:TMP = $env:TEMP = "$out/tmp"
$env:XUI_TIMELINE_EVENT_TRACE = '1'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0',
        "-I$sdk/source/include", "-I$sdk/source/src/xui/core", "-I$sdk/source/src/xui/accessibility", '@config/includes.rsp')
    if (-not $BaselineOnly) {
        & gcc @flags -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type `
            -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c src/xui/controls/xui_timeline_view.c -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw 'TimelineView object build failed' }
        $seen = @{}
        $rsp = foreach ($line in Get-Content -LiteralPath "$sdk/link.rsp") {
            $argument = $line.Trim('"')
            if ([IO.Path]::GetFileName($argument) -eq $object) {
                $seen['object']++
                '"{0}/{1}"' -f $candidate, $object
            } elseif ($argument -eq "$sdk/xge.dll") {
                $seen['dll']++
                '"{0}/xge.dll"' -f $candidate
            } elseif ($argument -eq "-Wl,--out-implib,$sdk/xge.lib") {
                $seen['lib']++
                '"-Wl,--out-implib,{0}/xge.lib"' -f $candidate
            } else { $line }
        }
        foreach ($entry in 'object', 'dll', 'lib') {
            if ($seen[$entry] -ne 1) { throw "Expected one baseline link entry for $entry" }
        }
        Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
        & gcc "@$candidate/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }
    }

    & gcc @flags -std=c11 "tests/xui/$test.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" `
        -o "$baseline/$test.exe" '-Wl,--no-insert-timestamp' -lm -luser32 -lole32 -loleaut32 -luuid
    if ($LASTEXITCODE -ne 0) { throw 'Event test build failed' }
    $exeHash = (Get-FileHash -LiteralPath "$baseline/$test.exe").Hash
    if (-not $BaselineOnly) { Copy-Item -LiteralPath "$baseline/$test.exe" -Destination $candidate }

    $failed = $false
    $mode = if ($GeometryOnly) { 'geometry-only' } else { 'subscribed' }
    $testArgs = if ($GeometryOnly) { @{ ArgumentList = '--geometry-only' } } else { @{} }
    $results = foreach ($i in 1..$Repeat) {
        foreach ($run in $runs) {
            if ((Get-FileHash -LiteralPath "$run/$test.exe").Hash -ne $exeHash) { throw 'Test executable differs' }
            $label = "run-{0:D3}" -f $i
            $process = Start-Process @testArgs -FilePath "$run/$test.exe" -WorkingDirectory $run -PassThru -WindowStyle Hidden `
                -RedirectStandardOutput "$run/$label.log" -RedirectStandardError "$run/$label.stderr.log"
            try {
                [void]$process.Handle # Keep the process handle so Windows PowerShell can read ExitCode.
                if ($process.WaitForExit(50000)) { $code = $process.ExitCode } else {
                    # The provider's owner-thread watchdog cannot run while dispatch itself is blocked.
                    & taskkill.exe /PID $process.Id /T /F | Out-Host
                    if (-not $process.WaitForExit(5000)) { throw 'Could not stop test process tree' }
                    $code = 124
                }
            } finally { $process.Dispose() }
            $failed = $failed -or $code -ne 0
            Write-Host "$run/$label exit=$code"
            [pscustomobject]@{ Mode = $mode; Run = Split-Path -Leaf $run; Repeat = $i; SHA256 = $exeHash; Exit = $code }
        }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    if ($failed) { exit 1 }
} finally {
    Pop-Location
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
    $env:XUI_TIMELINE_EVENT_TRACE = $oldTrace
    foreach ($file in $baselineFiles) {
        if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "Baseline changed: $($file.Path)" }
    }
}
