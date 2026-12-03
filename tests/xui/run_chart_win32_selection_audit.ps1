param(
    [string]$Baseline = 'E:/codex-build/xge-ui-audit-round112-confirmed/merged',
    [string]$Candidate,
    [switch]$BuildCandidate,
    [switch]$ExpectCandidateReentryFix,
    [string]$Output = 'E:/codex-build/xge-chart-selection-transition/probe'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$Baseline = (Resolve-Path $Baseline).Path.Replace('\', '/')
$baselineDll = (Resolve-Path "$Baseline/xge.dll").Path
$pinned = 'E8BAAF93DDA3D881B49A878E227060CDCA3540D1B43580AA65BB0B7F100A7BA0'
if ((Get-FileHash $baselineDll).Hash -ne $pinned) { throw 'Wrong pinned R112 DLL' }
$dlls = [ordered]@{ baseline = $baselineDll }
if ($Candidate -and $BuildCandidate) { throw 'Choose an existing candidate or build one from the worktree' }
if ($ExpectCandidateReentryFix -and -not $Candidate) {
    throw 'Pass an existing combined Chart/bridge candidate with -Candidate'
}
if ($Candidate) { $dlls.candidate = (Resolve-Path "$Candidate/xge.dll").Path }
$Output = [IO.Path]::GetFullPath($Output)
if (-not $Output.StartsWith('E:\codex-build\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Keep Chart audit outputs below E:/codex-build'
}
foreach ($variant in $dlls.Keys) {
    if ([IO.Path]::GetFullPath("$Output/$variant/xge.dll") -eq $dlls[$variant]) {
        throw 'Use an output directory separate from the input SDKs'
    }
}
$tmp = (New-Item -ItemType Directory -Force "$Output/tmp").FullName
$oldTmp, $oldTemp = $env:TMP, $env:TEMP
Push-Location $root
try {
    $env:TMP = $env:TEMP = $tmp
    $exe = "$Output/chart-accessible-identity.exe"
    $source = "$Baseline/source"
    $flags = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-Wno-unused-parameter',
        '-DXGE_DLL', '-DXUI_DLL', "-I$source/include", "-I$source/src/xui/accessibility", '@config/includes.rsp')
    & gcc @flags -o $exe tests/xui/xui_chart_win32_accessible_identity_test.c tests/xui/xui_test_proxy.c `
        src/xui/core/xui_unicode.c "$Baseline/xge.lib" -lole32 -loleaut32 -luuid -luser32 -lgdi32 -lm
    if ($LASTEXITCODE) { throw "Chart audit compile failed: $LASTEXITCODE" }
    if ($BuildCandidate) {
        $build = (New-Item -ItemType Directory -Force "$Output/build").FullName.Replace('\', '/')
        $unit = 'src/xui/controls/xui_chart.c'
        $link = Get-Content "$Baseline/link.rsp" | Where-Object { $_.Trim() }
        $originalOutput = '"' + "$Baseline/xge.dll" + '"'
        if (@($link | Where-Object { $_ -eq $originalOutput }).Count -ne 1 -or
            @($link | Where-Object { $_ -like '"-Wl,--out-implib,*' }).Count -ne 1) { throw 'Unexpected R112 link outputs' }
        $buildFlags = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-Wno-unused-parameter',
            '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL',
            '-DXGE_DEBUGMODE=0', '-DXGE_BUILD_PROFILE=0', "-I$source/include", "-I$source/src/xui/core", '@config/includes.rsp')
        $object = $unit.Replace('/', '_') + '.o'
        $originalObject = '"' + "$Baseline/$object" + '"'
        if (@($link | Where-Object { $_ -eq $originalObject }).Count -ne 1) { throw "Missing/ambiguous R112 object $object" }
        & gcc @buildFlags -c $unit -o "$build/$object"
        if ($LASTEXITCODE) { throw "Candidate compile failed for ${unit}: $LASTEXITCODE" }
        Write-Output "Recompiled only $unit, object SHA256: $((Get-FileHash "$build/$object").Hash)"
        $link = $link | ForEach-Object {
            if ($_ -like '"-Wl,--out-implib,*') { '"-Wl,--out-implib,' + "$build/xge.lib" + '"' }
            elseif ($_ -eq $originalOutput) { '"' + "$build/xge.dll" + '"' }
            elseif ($_ -eq $originalObject) { '"' + "$build/$object" + '"' }
            else { $_ }
        }
        Set-Content -LiteralPath "$build/link.rsp" -Encoding ascii -Value $link
        & gcc "@$build/link.rsp"
        if ($LASTEXITCODE) { throw "Candidate link failed: $LASTEXITCODE" }
        $dlls.candidate = "$build/xge.dll"
    }
    $exeHash = (Get-FileHash $exe).Hash
    Write-Output "Probe SHA256: $exeHash"
    $unexpected = @()
    foreach ($variant in $dlls.Keys) {
        $directory = (New-Item -ItemType Directory -Force "$Output/$variant").FullName
        Copy-Item $exe "$directory/chart-accessible-identity.exe"
        Copy-Item $dlls[$variant] "$directory/xge.dll"
        Write-Output "$variant DLL SHA256: $((Get-FileHash "$directory/xge.dll").Hash)"
        foreach ($mode in 'selection', 'transitions', 'reentry-gap', 'identity', 'tail-gap') {
            $options = @{
                FilePath = "$directory/chart-accessible-identity.exe"
                WorkingDirectory = $directory
                WindowStyle = 'Hidden'
                RedirectStandardOutput = "$directory/$mode.log"
                RedirectStandardError = "$directory/$mode.stderr.log"
                Wait = $true
                PassThru = $true
            }
            if ($mode -ne 'identity') { $options.ArgumentList = "--$mode" }
            $process = Start-Process @options
            $known = @()
            if ($mode -eq 'reentry-gap' -and ($variant -eq 'baseline' -or -not $ExpectCandidateReentryFix)) {
                # The pinned shared bridge suppresses tracking during an earlier event in the same drain.
                $known += 'FAIL: Tree callback should report the final fallback, not the now-hidden first slice'
            } elseif ($variant -eq 'baseline' -and $mode -eq 'transitions') {
                $known += 'FAIL: Batched hide/show reports removal from the same exposed point',
                    'FAIL: Reentrant show sends one removal from the original point',
                    'FAIL: Batched pie zero/restore reports removal from the same slice at its new index'
            }
            $expected = if ($known.Count) { 1 } else { 0 }
            Write-Output "$variant/$mode exit=$($process.ExitCode), expected=$expected"
            $log = Get-Content -LiteralPath "$directory/$mode.log", "$directory/$mode.stderr.log"
            $log
            $actual = @($log | Where-Object { $_ -like 'FAIL: *' })
            if ($process.ExitCode -ne $expected -or ($actual -join "`n") -cne ($known -join "`n")) {
                $unexpected += "$variant/$mode"
            }
        }
    }
    if ($unexpected) { throw "Unexpected results: $($unexpected -join ', ')" }
} finally {
    $env:TMP, $env:TEMP = $oldTmp, $oldTemp
    Pop-Location
}
