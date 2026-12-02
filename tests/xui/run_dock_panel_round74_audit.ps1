param(
    [Parameter(Mandatory)][ValidateSet('baseline', 'candidate')][string]$Phase,
    [string]$BaselineDir = 'E:/codex-build/xge-ui-audit-round73/merged-final',
    [string]$VerifiedDir = 'E:/codex-build/xge-ui-audit-round73/verified-final',
    [string]$OutDir = 'E:/codex-build/xge-ui-audit-round74/dock-panel'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if ($out -notlike 'E:/codex-build/xge-ui-audit-round74/*') { throw "Output must be under round 74: $out" }
$run = "$out/$Phase"
$probe = 'xui_dock_panel_win32_autohide_focus_test'
$object = 'src_xui_controls_xui_dock_panel.c.o'
$link = Get-Content -LiteralPath "$sdk/link.rsp"
$oldObject = @($link | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($oldObject.Count -ne 1) { throw 'Expected exactly one baseline DockPanel object' }
$baselineFiles = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $oldObject[0]
if ($baselineFiles[0].Hash -ne '84623576FFF9ABC33902F96BBC15DDCE4B494ED8A45B987DD20EE57AFE54AF0A') {
    throw 'Baseline DLL is not the exact Round 73 merged binary'
}
if (Test-Path -LiteralPath $run) { throw "Run already exists: $run" }
if ($Phase -eq 'candidate' -and -not (Test-Path -LiteralPath "$out/baseline/result.csv")) {
    throw 'Run the baseline phase first'
}
New-Item -ItemType Directory -Force -Path $run, "$out/tmp", "$run/build" | Out-Null
$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', "-I$out/include", '@config/includes.rsp')
$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$oldTmpDir = $env:TMPDIR
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    if ($Phase -eq 'baseline') {
        $baselineFiles | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
        & git archive --format=tar "--output=$out/tmp/header.tar" 6f996506 include/xui.h
        if ($LASTEXITCODE -ne 0) { throw 'Could not archive the baseline public header' }
        & tar -xf "$out/tmp/header.tar" -C $out
        if ($LASTEXITCODE -ne 0) { throw 'Could not extract the baseline public header' }
        Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $run
        if ((Get-FileHash -LiteralPath "$run/xge.dll").Hash -ne $baselineFiles[0].Hash) { throw 'Baseline DLL copy differs' }
        & gcc @flags "tests/xui/$probe.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" `
            -o "$run/$probe.exe" '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 `
            -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
        if ($LASTEXITCODE -ne 0) { throw 'Probe build failed' }
    } else {
        $past = Import-Csv -LiteralPath "$out/baseline/result.csv"
        if ($past.Exit -ne '1' -or $past.DllSHA256 -ne $baselineFiles[0].Hash) { throw 'Baseline did not reproduce' }
        Copy-Item -LiteralPath "$out/baseline/$probe.exe" -Destination $run
        if ((Get-FileHash -LiteralPath "$run/$probe.exe").Hash -ne $past.ProbeSHA256) { throw 'Probe executable differs' }
        & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c src/xui/controls/xui_dock_panel.c -o "$run/$object"
        if ($LASTEXITCODE -ne 0) { throw 'DockPanel object build failed' }
        $seen = @{}
        $rsp = foreach ($line in $link) {
            $argument = $line.Trim('"')
            if ($argument -eq $oldObject[0]) {
                $seen['object']++
                '"{0}/{1}"' -f $run, $object
            } elseif ($argument -eq "$sdk/xge.dll") {
                $seen['dll']++
                '"{0}/xge.dll"' -f $run
            } elseif ($argument -eq "-Wl,--out-implib,$sdk/xge.lib") {
                $seen['lib']++
                '"-Wl,--out-implib,{0}/xge.lib"' -f $run
            } else { $line }
        }
        foreach ($entry in 'object', 'dll', 'lib') {
            if ($seen[$entry] -ne 1) { throw "Expected one link entry for $entry" }
        }
        Set-Content -LiteralPath "$run/link.rsp" -Value $rsp -Encoding ascii
        & gcc "@$run/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }
        if ((Get-FileHash -LiteralPath "$run/xge.dll").Hash -eq $baselineFiles[0].Hash) { throw 'Candidate DLL did not change' }
    }

    Push-Location $run
    try {
        & ".\$probe.exe" 2>&1 | Tee-Object -FilePath "$run/$probe.log" | Out-Host
        $code = $LASTEXITCODE
        [pscustomobject]@{
            ProbeSHA256 = (Get-FileHash -LiteralPath "$run/$probe.exe").Hash
            DllSHA256 = (Get-FileHash -LiteralPath "$run/xge.dll").Hash
            Exit = $code
        } | Export-Csv -NoTypeInformation -LiteralPath "$run/result.csv"
        $expected = if ($Phase -eq 'baseline') { 1 } else { 0 }
        if ($code -ne $expected) { throw "Probe exit $code; expected $expected" }

        if ($Phase -eq 'candidate') {
            $results = foreach ($test in 'xui_dock_panel_autohide_interaction_test', 'xui_dock_panel_test',
                'xui_dock_panel_pixel_test', 'xui_dock_panel_win32_autohide_click_test', 'xui_dock_timeline_default_font_test') {
                Copy-Item -LiteralPath "$VerifiedDir/$test.exe" -Destination $run
                & ".\$test.exe" 2>&1 | Tee-Object -FilePath "$run/$test.log" | Out-Host
                [pscustomobject]@{ Test = $test; Exit = $LASTEXITCODE }
            }
            $results | Export-Csv -NoTypeInformation -LiteralPath "$run/regressions.csv"
            if ($results | Where-Object { $_.Exit -ne 0 }) { throw 'An existing regression failed' }
        }
    } finally { Pop-Location }
    foreach ($file in $baselineFiles) {
        if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "Baseline changed: $($file.Path)" }
    }
} finally {
    Pop-Location
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
    $env:TMPDIR = $oldTmpDir
}
