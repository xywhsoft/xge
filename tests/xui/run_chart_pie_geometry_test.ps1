param(
    [string]$Output = 'E:/codex-build/xge-chart-pie-geometry-r113',
    [switch]$SkipBench,
    [switch]$Native
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$baseline = 'E:/codex-build/xge-ui-audit-round113-confirmed/merged'
$source = "$baseline/source"
$pin = '304751AB868FAB37A8631C41CC720C83C855D56A76A88CEB2B924A567A9A8B26'
if ((Get-FileHash "$baseline/xge.dll").Hash -ne $pin) { throw 'Wrong pinned R113 DLL' }
$Output = [IO.Path]::GetFullPath($Output)
if (-not $Output.StartsWith('E:\codex-build\', [StringComparison]::OrdinalIgnoreCase) -or
    (Test-Path -LiteralPath $Output)) { throw 'Use a new private output directory under E:/codex-build' }
if ($Output.StartsWith('E:\codex-build\xge-ui-audit-round113-confirmed\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Do not write into the pinned build'
}
$Output = $Output.Replace('\', '/')
New-Item -ItemType Directory "$Output/tmp", "$Output/baseline", "$Output/candidate" | Out-Null
$oldTmp, $oldTemp = $env:TMP, $env:TEMP

function Invoke-ChartProbe($variant, $exe, $tag, $option) {
    $dir = "$Output/$variant"
    $opts = @{
        FilePath = "$dir/$exe.exe"
        WorkingDirectory = $dir
        WindowStyle = 'Hidden'
        Wait = $true
        PassThru = $true
        RedirectStandardOutput = "$dir/$tag.log"
        RedirectStandardError = "$dir/$tag.stderr.log"
    }
    if ($option) { $opts.ArgumentList = $option }
    $process = Start-Process @opts
    Write-Output "$variant/$tag exit=$($process.ExitCode)"
    Get-Content -LiteralPath "$dir/$tag.log", "$dir/$tag.stderr.log"
    if ($process.ExitCode) { throw "Failed: $variant/$tag" }
}

Push-Location $root
try {
    $env:TMP = $env:TEMP = "$Output/tmp"
    $build = "$Output/candidate"
    $common = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
        '-Wno-unused-parameter', '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0',
        "-I$source/include", "-I$source/src/xui/core", "-I$source/src/xui/accessibility", '@config/includes.rsp')
    $unit = 'src/xui/controls/xui_chart.c'
    $object = $unit.Replace('/', '_') + '.o'
    & gcc @common -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -c $unit -o "$build/$object"
    if ($LASTEXITCODE) { throw "Chart object compile failed: $LASTEXITCODE" }
    $links = [ordered]@{}
    $links['"' + "$baseline/$object" + '"'] = '"' + "$build/$object" + '"'
    $links['"' + "$baseline/xge.dll" + '"'] = '"' + "$build/xge.dll" + '"'
    $links['"-Wl,--out-implib,' + "$baseline/xge.lib" + '"'] = '"-Wl,--out-implib,' + "$build/xge.lib" + '"'
    $rsp = Get-Content -LiteralPath "$baseline/link.rsp"
    foreach ($key in $links.Keys) {
        if (@($rsp | Where-Object { $_ -ceq $key }).Count -ne 1) { throw "Unexpected R113 link entry: $key" }
    }
    $rsp | ForEach-Object { if ($links.Contains($_)) { $links[$_] } else { $_ } } |
        Set-Content -Encoding ascii -LiteralPath "$build/link.rsp"
    & gcc "@$build/link.rsp"
    if ($LASTEXITCODE) { throw "Chart-only link failed: $LASTEXITCODE" }
    Copy-Item "$baseline/xge.dll" "$Output/baseline/xge.dll"
    foreach ($variant in 'baseline', 'candidate') {
        Write-Output "$variant DLL SHA256: $((Get-FileHash "$Output/$variant/xge.dll").Hash)"
    }
    Write-Output "Candidate Chart source SHA256: $((Get-FileHash $unit).Hash)"
    Write-Output "Candidate Chart object SHA256: $((Get-FileHash "$build/$object").Hash)"

    $pie = 'xui_chart_pie_geometry_test'
    $tests = $pie, 'xui_chart_test', 'xui_chart_breadcrumb_keyboard_test', 'xui_chart_audit_test'
    foreach ($exe in $tests) {
        & gcc @common -o "$Output/baseline/$exe.exe" "tests/xui/$exe.c" tests/xui/xui_test_proxy.c `
            "$baseline/xge.lib" -lm -luser32 -lgdi32 -lole32
        if ($LASTEXITCODE) { throw "Probe compile failed for ${exe}: $LASTEXITCODE" }
        Copy-Item "$Output/baseline/$exe.exe" "$build/$exe.exe"
    }

    Write-Output 'Geometry equivalence'
    foreach ($variant in 'baseline', 'candidate') { Invoke-ChartProbe $variant $pie geometry }
    $reference = Get-Content -Raw -LiteralPath "$Output/baseline/geometry.log"
    if ($reference -cne (Get-Content -Raw -LiteralPath "$build/geometry.log")) { throw 'Geometry differs from R113' }
    Write-Output 'Quota and transactional rollback'
    Invoke-ChartProbe baseline $pie rollback '--rollback-reference'
    Invoke-ChartProbe candidate $pie rollback '--rollback'
    $reference = Get-Content -LiteralPath "$Output/baseline/rollback.log" -Tail 1
    if ($reference -cne (Get-Content -LiteralPath "$build/rollback.log" -Tail 1)) { throw 'Retry differs from clean R113 install' }
    foreach ($variant in 'baseline', 'candidate') { Invoke-ChartProbe $variant 'xui_chart_test' 'chart' }
    Write-Output 'Chart regressions'
    foreach ($exe in $tests[2..3]) {
        foreach ($variant in 'baseline', 'candidate') { Invoke-ChartProbe $variant $exe $exe }
    }
    if ($Native) {
        Write-Output 'Offscreen native selection regression'
        $exe = 'xui_chart_win32_accessible_identity_test'
        & gcc @common -o "$Output/baseline/$exe.exe" "tests/xui/$exe.c" tests/xui/xui_test_proxy.c `
            "$source/src/xui/core/xui_unicode.c" "$baseline/xge.lib" -lole32 -loleaut32 -luuid -luser32 -lgdi32 -lm
        if ($LASTEXITCODE) { throw "Native probe compile failed: $LASTEXITCODE" }
        Copy-Item "$Output/baseline/$exe.exe" "$build/$exe.exe"
        # Only this mode uses an offscreen WS_EX_NOACTIVATE window, with a foreground assertion.
        foreach ($variant in 'baseline', 'candidate') { Invoke-ChartProbe $variant $exe 'native-selection' '--selection' }
    }
    if (-not $SkipBench) {
        Write-Output 'Cross-size medians (headless CPU/proxy, excludes install)'
        foreach ($variant in 'baseline', 'candidate') { Invoke-ChartProbe $variant $pie bench '--bench' }
    }
} finally {
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
    Pop-Location
}
