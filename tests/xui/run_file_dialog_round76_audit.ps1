param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$VerifiedDir,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$verified = (Resolve-Path -LiteralPath $VerifiedDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if ($out -notmatch '^E:/codex-build/xge-ui-audit-round76/[^/]+(?:/.*)?$') { throw 'Use the round 76 E: output tree' }
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$runs = if ($BaselineOnly) { @($baseline) } else { @($baseline, $candidate) }
$source = 'src/xui/controls/xui_file_dialog.c'
$object = 'src_xui_controls_xui_file_dialog.c.o'
$probe = 'xui_file_dialog_win32_stale_click_test'
$regressions = @('xui_file_dialog_address_tab_test', 'xui_file_dialog_default_font_test',
    'xui_file_dialog_session_test', 'xui_file_dialog_win32_name_test')
$baselineFiles = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp"
New-Item -ItemType Directory -Path (@($runs) + "$out/tmp") | Out-Null
$baselineFiles | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
if ((Get-FileHash -LiteralPath "$baseline/xge.dll").Hash -ne $baselineFiles[0].Hash) { throw 'Baseline DLL copy differs' }

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$env:TMP = $env:TEMP = "$out/tmp"
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    if (-not $BaselineOnly) {
        & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c $source -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw 'FileDialog object build failed' }
        $seen = @{}
        $rsp = foreach ($line in Get-Content -LiteralPath "$sdk/link.rsp") {
            $argument = $line.Trim('"')
            if ([IO.Path]::GetFileName($argument) -eq $object) {
                $seen['object']++
                $oldObject = $argument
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
        $baselineFiles += Get-FileHash -LiteralPath $oldObject
        $baselineFiles | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
        Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
        & gcc "@$candidate/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }
    }

    & gcc @flags "tests/xui/$probe.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" `
        -o "$baseline/$probe.exe" '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 `
        -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
    if ($LASTEXITCODE -ne 0) { throw 'Probe build failed' }

    $names = @($probe)
    if (-not $BaselineOnly) { $names += $regressions }
    $failed = $false
    $results = foreach ($name in $names) {
        $exe = "$baseline/$name.exe"
        if ($name -ne $probe) {
            $original = "$verified/$name.exe"
            Copy-Item -LiteralPath $original -Destination $baseline
            if ((Get-FileHash -LiteralPath $exe).Hash -ne (Get-FileHash -LiteralPath $original).Hash) {
                throw "Verified executable copy differs: $name"
            }
        }
        $hash = (Get-FileHash -LiteralPath $exe).Hash
        if (-not $BaselineOnly) {
            Copy-Item -LiteralPath $exe -Destination $candidate
            if ((Get-FileHash -LiteralPath "$candidate/$name.exe").Hash -ne $hash) { throw "Executable differs: $name" }
        }
        foreach ($run in $runs) {
            Push-Location $run
            try {
                & ".\$name.exe" 2>&1 | Tee-Object -FilePath "$run/$name.log" | Out-Host
                $code = $LASTEXITCODE
            } finally { Pop-Location }
            $expected = if ($run -eq $baseline -and $name -eq $probe) { 2 } else { 0 }
            Write-Host "$run/$name exit=$code expected=$expected"
            if ($code -ne $expected) { $failed = $true }
            [pscustomobject]@{ Test = $name; Run = Split-Path -Leaf $run; SHA256 = $hash; Exit = $code; Expected = $expected }
        }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($file in $baselineFiles) {
        if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "Baseline changed: $($file.Path)" }
    }
    if ($failed) { exit 1 }
} finally {
    Pop-Location
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
}
