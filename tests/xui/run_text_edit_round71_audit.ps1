param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$revision = '00d7740b'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path.Replace('\', '/')
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$snapshot = "$out/pristine"
$source = 'src/xui/core/xui_text_edit.c'
$object = 'src_xui_core_xui_text_edit.c.o'
$probe = 'xui_text_edit_round71_test'
$tests = @($probe)
$runs = @($baseline)
if (-not $BaselineOnly) {
    $runs += $candidate
    $tests += 'xui_text_edit_test', 'xui_text_edit_find_layout_test', 'xui_text_edit_default_font_test'
}

$link = Get-Content -LiteralPath "$sdk/link.rsp"
$oldObject = @($link | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($oldObject.Count -ne 1) { throw 'Expected exactly one TextEdit object in the baseline response file' }
$baselineFiles = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $oldObject[0]
New-Item -ItemType Directory -Path ($runs + "$out/tmp" + $snapshot) | Out-Null
$baselineFiles | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
if ((Get-FileHash -LiteralPath "$baseline/xge.dll").Hash -ne $baselineFiles[0].Hash) { throw 'Baseline DLL copy differs' }

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$oldTmpDir = $env:TMPDIR
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location $snapshot
try {
    & git -C $repo archive --format=tar "--output=$out/pristine.tar" $revision -- include src config extlibs/xrt modules/xlayout
    if ($LASTEXITCODE -ne 0) { throw 'Could not snapshot the clean baseline headers' }
    & tar -xf "$out/pristine.tar"
    if ($LASTEXITCODE -ne 0) { throw 'Could not extract the baseline headers' }
    if (-not $BaselineOnly) {
        Copy-Item -LiteralPath "$repo/$source" -Destination "$snapshot/$source"
        Get-FileHash -LiteralPath "$snapshot/$source" | Export-Csv -NoTypeInformation -LiteralPath "$out/candidate-source-sha256.csv"
        & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c $source -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw 'TextEdit object build failed' }
        $seen = @{}
        $rsp = foreach ($line in $link) {
            $argument = $line.Trim('"')
            if ($argument -eq $oldObject[0]) {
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
            if ($seen[$entry] -ne 1) { throw "Expected one link entry for $entry" }
        }
        Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
        & gcc "@$candidate/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }
        Get-FileHash -LiteralPath "$candidate/xge.dll" | Export-Csv -NoTypeInformation -LiteralPath "$out/candidate-sha256.csv"
    }

    $results = foreach ($test in $tests) {
        & gcc @flags "$repo/tests/xui/$test.c" "$repo/tests/xui/xui_test_proxy.c" "$sdk/xge.lib" `
            -o "$baseline/$test.exe" '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 `
            -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
        if ($LASTEXITCODE -ne 0) { throw "Test build failed: $test" }
        $hash = (Get-FileHash -LiteralPath "$baseline/$test.exe").Hash
        if (-not $BaselineOnly) {
            Copy-Item -LiteralPath "$baseline/$test.exe" -Destination $candidate
            if ($hash -ne (Get-FileHash -LiteralPath "$candidate/$test.exe").Hash) { throw "Executable differs: $test" }
        }
        foreach ($run in $runs) {
            Push-Location $run
            try {
                & ".\$test.exe" 2>&1 | Tee-Object -FilePath "$run/$test.log" | Out-Host
                $code = $LASTEXITCODE
            } finally { Pop-Location }
            $expected = if ($run -eq $baseline -and $test -eq $probe) { 2 } else { 0 }
            if ($expected -eq 2 -and -not (Select-String -LiteralPath "$run/$test.log" `
                -SimpleMatch 'TextEdit Round 71: 4 failed' -Quiet)) { throw 'Baseline did not reproduce all four expected failures' }
            Write-Host "$run/$test exit=$code expected=$expected"
            [pscustomobject]@{ Test = $test; Run = Split-Path -Leaf $run; SHA256 = $hash; Exit = $code; Expected = $expected }
        }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($file in $baselineFiles) {
        if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "Baseline changed: $($file.Path)" }
    }
    if ($results | Where-Object { $_.Exit -ne $_.Expected }) { exit 1 }
} finally {
    Pop-Location
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
    $env:TMPDIR = $oldTmpDir
}
exit 0
