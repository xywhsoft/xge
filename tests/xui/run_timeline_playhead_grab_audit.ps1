param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$source = 'src/xui/controls/xui_timeline_view.c'
$object = 'src_xui_controls_xui_timeline_view.c.o'
$probe = 'xui_timeline_playhead_grab_test'
$names = @($probe)
if (-not $BaselineOnly) {
    $names += 'xui_timeline_view_test', 'xui_timeline_round35_playhead_clamp_test', 'xui_dock_timeline_default_font_test'
}
$runs = if ($BaselineOnly) { @($baseline) } else { @($baseline, $candidate) }
foreach ($run in $runs) {
    if (Test-Path -LiteralPath $run) { throw "Output already exists: $run" }
}
$baselineFiles = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp"
New-Item -ItemType Directory -Path (@($runs) + "$out/tmp") | Out-Null
$baselineFiles | Export-Csv -NoTypeInformation -Path "$out/baseline-sha256.csv"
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

    $failed = $false
    $results = foreach ($name in $names) {
        & gcc @flags "tests/xui/$name.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" `
            -o "$baseline/$name.exe" '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 `
            -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
        if ($LASTEXITCODE -ne 0) { throw "Test build failed: $name" }
        $hash = (Get-FileHash -LiteralPath "$baseline/$name.exe").Hash
        if (-not $BaselineOnly) {
            Copy-Item -LiteralPath "$baseline/$name.exe" -Destination $candidate
            if ($hash -ne (Get-FileHash -LiteralPath "$candidate/$name.exe").Hash) { throw "Executable differs: $name" }
        }
        $modes = if ($name -eq 'xui_timeline_view_test') { @('default', 'audit') } else { 'default' }
        foreach ($mode in $modes) {
            $argsForMode = @()
            $label = $name
            if ($mode -eq 'audit') { $argsForMode += '--audit'; $label += '-audit' }
            foreach ($run in $runs) {
                Push-Location $run
                try {
                    & ".\$name.exe" @argsForMode 2>&1 | Tee-Object -FilePath "$run/$label.log" | Out-Host
                    $code = $LASTEXITCODE
                } finally { Pop-Location }
                $expected = if ($run -eq $baseline -and $name -eq $probe) { 2 } else { 0 }
                Write-Host "$run/$label exit=$code expected=$expected"
                if ($code -ne $expected) { $failed = $true }
                [pscustomobject]@{ Test = $label; Run = Split-Path -Leaf $run; SHA256 = $hash; Exit = $code; Expected = $expected }
            }
        }
    }
    $results | Export-Csv -NoTypeInformation -Path "$out/results.csv"
    foreach ($file in $baselineFiles) {
        if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "Baseline changed: $($file.Path)" }
    }
    if ($failed) { exit 1 }
} finally {
    Pop-Location
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
}
