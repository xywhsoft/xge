param(
    [string]$Baseline = 'E:/codex-build/xge-ui-audit-round111-confirmed/merged',
    [string]$Candidate,
    [switch]$BuildCandidate,
    [string]$Output = 'E:/codex-build/round112-chart/probe'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$Baseline = (Resolve-Path $Baseline).Path.Replace('\', '/')
$baselineDll = (Resolve-Path "$Baseline/xge.dll").Path
$pinned = '7B7B89AEF9F9F7BFE7DD88123797C335A168135FE936FA937648DE57F37EAE8E'
if ((Get-FileHash $baselineDll).Hash -ne $pinned) { throw 'Wrong pinned R111 DLL' }
$dlls = [ordered]@{ baseline = $baselineDll }
if ($Candidate -and $BuildCandidate) { throw 'Choose an existing candidate or build one from the worktree' }
if ($Candidate) { $dlls.candidate = (Resolve-Path "$Candidate/xge.dll").Path }
$Output = [IO.Path]::GetFullPath($Output)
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
        $sources = @('src/xui/controls/xui_chart.c', 'src/xui/accessibility/xui_native_accessibility.c',
            'src/xui/controls/xui_tree_view.c')
        $link = Get-Content "$Baseline/link.rsp" | Where-Object { $_.Trim() }
        $originalOutput = '"' + "$Baseline/xge.dll" + '"'
        if (@($link | Where-Object { $_ -eq $originalOutput }).Count -ne 1 -or
            @($link | Where-Object { $_ -like '"-Wl,--out-implib,*' }).Count -ne 1) { throw 'Unexpected R111 link outputs' }
        $buildFlags = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-Wno-unused-parameter',
            '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL',
            '-DXGE_DEBUGMODE=0', '-DXGE_BUILD_PROFILE=0', "-I$source/include", "-I$source/src/xui/core", '@config/includes.rsp')
        foreach ($unit in $sources) {
            $object = $unit.Replace('/', '_') + '.o'
            if (@($link | Where-Object { $_ -like "*/$object`"" }).Count -ne 1) { throw "Missing/ambiguous R111 object $object" }
            & gcc @buildFlags -c $unit -o "$build/$object"
            if ($LASTEXITCODE) { throw "Candidate compile failed for ${unit}: $LASTEXITCODE" }
            $link = $link | ForEach-Object { if ($_ -like "*/$object`"") { '"' + "$build/$object" + '"' } else { $_ } }
        }
        $link = $link | ForEach-Object {
            if ($_ -like '"-Wl,--out-implib,*') { '"-Wl,--out-implib,' + "$build/xge.lib" + '"' }
            elseif ($_ -eq $originalOutput) { '"' + "$build/xge.dll" + '"' }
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
        foreach ($mode in 'selection', 'identity', 'tail-gap') {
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
            $expected = if ($variant -eq 'baseline' -and $mode -eq 'selection') { 1 } else { 0 }
            Write-Output "$variant/$mode exit=$($process.ExitCode), expected=$expected"
            Get-Content -LiteralPath "$directory/$mode.log", "$directory/$mode.stderr.log"
            if ($process.ExitCode -ne $expected) { $unexpected += "$variant/$mode" }
        }
    }
    if ($unexpected) { throw "Unexpected results: $($unexpected -join ', ')" }
} finally {
    $env:TMP, $env:TEMP = $oldTmp, $oldTemp
    Pop-Location
}
