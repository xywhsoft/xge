param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$probe = 'xui_tree_view_win32_context_test'
$object = 'src_xui_controls_xui_tree_view.c.o'
$runs = @('baseline')
if (!$BaselineOnly) { $runs += 'candidate' }
$link = Get-Content -LiteralPath "$sdk/link.rsp"
$oldObject = @($link | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($oldObject.Count -ne 1) { throw 'Expected one baseline TreeView link object' }
$inputs = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $oldObject[0]
New-Item -ItemType Directory -Path (@("$out/tmp") + @($runs | ForEach-Object { "$out/$_" })) | Out-Null
$inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination "$out/baseline"
if ((Get-FileHash -LiteralPath "$out/baseline/xge.dll").Hash -ne $inputs[0].Hash) { throw 'Baseline DLL copy differs' }

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
$oldTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    if (!$BaselineOnly) {
        $candidate = "$out/candidate"
        & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c src/xui/controls/xui_tree_view.c -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate TreeView compilation failed' }
        $seen = @{object = 0; dll = 0; lib = 0}
        $rsp = foreach ($line in $link) {
            $argument = $line.Trim('"')
            if ($argument -ceq $oldObject[0]) {
                $seen.object++
                '"{0}/{1}"' -f $candidate, $object
            } elseif ($argument -ceq "$sdk/xge.dll") {
                $seen.dll++
                '"{0}/xge.dll"' -f $candidate
            } elseif ($argument -ceq "-Wl,--out-implib,$sdk/xge.lib") {
                $seen.lib++
                '"-Wl,--out-implib,{0}/xge.lib"' -f $candidate
            } else { $line }
        }
        foreach ($entry in 'object', 'dll', 'lib') {
            if ($seen[$entry] -ne 1) { throw "Expected one link entry for $entry" }
        }
        Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
        & gcc "@$candidate/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate DLL link failed' }
    }

    $tests = [ordered]@{$probe = @("tests/xui/$probe.c")}
    if (!$BaselineOnly) {
        $tests['xui_tree_view_test'] = @('tests/xui/xui_tree_view_test.c', 'tests/xui/xui_test_proxy.c')
        $tests['xui_tree_view_reveal_test'] = @('tests/xui/xui_tree_view_reveal_test.c')
        $tests['xui_tree_view_round68_adapter_focus_test'] = @('tests/xui/xui_tree_view_round68_adapter_focus_test.c')
    }
    $results = foreach ($test in $tests.Keys) {
        $exe = "$out/baseline/$test.exe"
        $sources = $tests[$test]
        & gcc @flags @sources "$sdk/xge.lib" -o $exe '-Wl,--no-insert-timestamp' -lm -lws2_32 `
            -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
        if ($LASTEXITCODE -ne 0) { throw "Test compilation failed: $test" }
        $exeHash = (Get-FileHash -LiteralPath $exe).Hash
        if (!$BaselineOnly) { Copy-Item -LiteralPath $exe -Destination "$out/candidate" }
        foreach ($run in $runs) {
            $dir = "$out/$run"
            if ((Get-FileHash -LiteralPath "$dir/$test.exe").Hash -ne $exeHash) { throw "EXE changed: $dir/$test.exe" }
            $log = "$dir/$test.log"
            Push-Location -LiteralPath $dir
            try {
                & ".\$test.exe" 2>&1 | Tee-Object -FilePath $log | Out-Host
                $code = $LASTEXITCODE
            } finally { Pop-Location }
            $expected = if ($run -eq 'baseline' -and $test -eq $probe) { 1 } else { 0 }
            $matched = $code -eq $expected
            if ($expected -eq 1) {
                $expectedFailures = @('wheel-above', 'wheel-below', 'adapter-reorder') | ForEach-Object {
                    "FAIL ${_}: keyboard anchor did not follow the row after reveal"
                }
                $expectedFailures += 'FAIL adapter-reorder: keyboard menu changed selection or notified onSelect'
                $actualFailures = @(Get-Content -LiteralPath $log | Where-Object { $_ -clike 'FAIL *' })
                $matched = $matched -and (($expectedFailures -join "`n") -ceq ($actualFailures -join "`n"))
            }
            Write-Host "[$run] $test exit=$code expected=$expected"
            [pscustomobject]@{ Test = $test; Run = $run; ExeSHA256 = $exeHash;
                DllSHA256 = (Get-FileHash -LiteralPath "$dir/xge.dll").Hash; Exit = $code;
                Expected = $expected; Matched = $matched }
        }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($inputFile in $inputs) {
        if ($inputFile.Hash -ne (Get-FileHash -LiteralPath $inputFile.Path).Hash) { throw "Baseline input changed: $($inputFile.Path)" }
    }
    if ($results | Where-Object { !$_.Matched }) { exit 1 }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $oldTemp
}
exit 0
