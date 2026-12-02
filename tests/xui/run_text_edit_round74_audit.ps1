#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$VerifiedDir,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path.Replace('\', '/')
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$verified = (Resolve-Path -LiteralPath $VerifiedDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$pristine = "$out/pristine"
$source = 'src/xui/core/xui_text_edit.c'
$object = 'src_xui_core_xui_text_edit.c.o'
$probe = 'xui_text_edit_round74_test'
$neighbors = @('xui_text_edit_test', 'xui_text_edit_default_font_test', 'xui_text_edit_find_layout_test',
    'xui_text_edit_round71_test', 'xui_ime_focus_handoff_test')

$link = Get-Content -LiteralPath "$sdk/link.rsp"
$old = @($link | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($old.Count -ne 1) { throw 'Expected one baseline TextEdit object' }
$inputs = Get-FileHash -LiteralPath (@("$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $old[0]) +
    @($neighbors | ForEach-Object { "$verified/$_.exe" }))
New-Item -ItemType Directory -Path $baseline, $pristine, "$out/tmp" | Out-Null
$inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
if ((Get-FileHash -LiteralPath "$baseline/xge.dll").Hash -ne $inputs[0].Hash) { throw 'Baseline DLL differs' }

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location $pristine
try {
    & git -C $repo archive --format=tar "--output=$out/pristine.tar" 6f996506 -- include src config extlibs/xrt modules/xlayout
    if ($LASTEXITCODE -ne 0) { throw 'Could not archive exact baseline sources' }
    & tar -xf "$out/pristine.tar"
    if ($LASTEXITCODE -ne 0) { throw 'Could not extract exact baseline sources' }

    & gcc @flags "$repo/tests/xui/$probe.c" "$repo/tests/xui/xui_test_proxy.c" "$sdk/xge.lib" `
        -o "$baseline/$probe.exe" '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 `
        -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
    if ($LASTEXITCODE -ne 0) { throw 'Targeted test failed to compile' }
    $exeHash = (Get-FileHash -LiteralPath "$baseline/$probe.exe").Hash
    $runs = @($baseline)
    $tests = @($probe)

    if (-not $BaselineOnly) {
        New-Item -ItemType Directory -Path $candidate | Out-Null
        Copy-Item -LiteralPath "$repo/$source" -Destination "$pristine/$source"
        & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c $source -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw 'TextEdit object failed to compile' }
        $replace = @{
            $old[0] = "$candidate/$object"
            "$sdk/xge.dll" = "$candidate/xge.dll"
            "-Wl,--out-implib,$sdk/xge.lib" = "-Wl,--out-implib,$candidate/xge.lib"
        }
        $seen = @{}
        $rsp = foreach ($line in $link) {
            $arg = $line.Trim('"')
            if ($replace.ContainsKey($arg)) { $seen[$arg]++; '"{0}"' -f $replace[$arg] }
            else { $line }
        }
        foreach ($arg in $replace.Keys) {
            if ($seen[$arg] -ne 1) { throw "Expected one link entry for $arg" }
        }
        Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
        & gcc "@$candidate/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate DLL failed to link' }
        Get-FileHash -LiteralPath "$pristine/$source", "$candidate/$object", "$candidate/xge.dll" |
            Export-Csv -NoTypeInformation -LiteralPath "$out/candidate-sha256.csv"

        Copy-Item -LiteralPath "$baseline/$probe.exe" -Destination $candidate
        foreach ($test in $neighbors) {
            Copy-Item -LiteralPath "$verified/$test.exe" -Destination $baseline
            Copy-Item -LiteralPath "$verified/$test.exe" -Destination $candidate
        }
        $runs += $candidate
        $tests += $neighbors
    }

    $results = foreach ($run in $runs) {
        $dllHash = (Get-FileHash -LiteralPath "$run/xge.dll").Hash
        Push-Location $run
        try {
            foreach ($test in $tests) {
                $hash = (Get-FileHash -LiteralPath "$run/$test.exe").Hash
                $wanted = if ($test -eq $probe) { $exeHash } else {
                    ($inputs | Where-Object { $_.Path -eq "$verified/$test.exe".Replace('/', '\') }).Hash
                }
                if ($hash -ne $wanted) { throw "Executable differs: $run/$test.exe" }
                & ".\$test.exe" 2>&1 | Set-Content -LiteralPath "$run/$test.log"
                $code = $LASTEXITCODE
                $expected = if ($run -eq $baseline -and $test -eq $probe) { 2 } else { 0 }
                Write-Host "$run/$test exit=$code expected=$expected"
                [pscustomobject]@{ Run = Split-Path -Leaf $run; Test = $test; Exit = $code; Expected = $expected;
                    ExeSHA256 = $hash; DllSHA256 = $dllHash }
            }
        } finally { Pop-Location }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($file in $inputs) {
        if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "Baseline input changed: $($file.Path)" }
    }
    if ($results | Where-Object { $_.Exit -ne $_.Expected }) { exit 1 }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
