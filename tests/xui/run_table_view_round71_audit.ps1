#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Compiler = 'gcc',
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$object = 'src_xui_controls_xui_table_view.c.o'
$test = 'xui_table_view_context_reveal_test'
$link = Get-Content -LiteralPath "$sdk/link.rsp"
$old = @($link | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($old.Count -ne 1) { throw 'Expected one baseline TableView link object' }
$inputs = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $old[0]
$runs = @('baseline')
if (!$BaselineOnly) { $runs += 'candidate' }
New-Item -ItemType Directory -Path (@("$out/tmp") + @($runs | ForEach-Object { "$out/$_" })) | Out-Null
$inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination "$out/baseline"
if ((Get-FileHash -LiteralPath "$out/baseline/xge.dll").Hash -ne $inputs[0].Hash) { throw 'Baseline DLL copy differs' }

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', "-I$out/include", '@config/includes.rsp')
$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    # Use the public header from Round 70, even when the workspace copy is dirty.
    & git archive --format=tar "--output=$out/tmp/header.tar" 00d7740b include/xui.h
    if ($LASTEXITCODE -ne 0) { throw 'Could not archive the Round 70 header' }
    & tar -xf "$out/tmp/header.tar" -C $out
    if ($LASTEXITCODE -ne 0) { throw 'Could not extract the Round 70 header' }

    if (!$BaselineOnly) {
        $candidate = "$out/candidate"
        & $Compiler @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c src/xui/controls/xui_table_view.c -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate TableView compilation failed' }
        $replace = @{
            $old[0] = "$candidate/$object"
            "$sdk/xge.dll" = "$candidate/xge.dll"
            "-Wl,--out-implib,$sdk/xge.lib" = "-Wl,--out-implib,$candidate/xge.lib"
        }
        $seen = @{}
        $rsp = foreach ($line in $link) {
            $argument = $line.Trim('"')
            if ($replace.ContainsKey($argument)) {
                $seen[$argument]++
                '"{0}"' -f $replace[$argument]
            } else { $line }
        }
        foreach ($entry in $replace.Keys) {
            if ($seen[$entry] -ne 1) { throw "Expected one link entry for $entry" }
        }
        Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
        & $Compiler "@$candidate/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate DLL link failed' }
    }

    $exe = "$out/baseline/$test.exe"
    & $Compiler @flags "tests/xui/$test.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" -o $exe `
        '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
    if ($LASTEXITCODE -ne 0) { throw 'Test compilation failed' }
    $exeHash = (Get-FileHash -LiteralPath $exe).Hash
    if (!$BaselineOnly) { Copy-Item -LiteralPath $exe -Destination "$out/candidate" }

    $results = foreach ($run in $runs) {
        $dir = "$out/$run"
        if ((Get-FileHash -LiteralPath "$dir/$test.exe").Hash -ne $exeHash) { throw "Test EXE changed: $dir" }
        $log = "$dir/$test.log"
        Push-Location -LiteralPath $dir
        try {
            & ".\$test.exe" 2>&1 | Tee-Object -FilePath $log | Out-Host
            $code = $LASTEXITCODE
        } finally { Pop-Location }
        $expected = if ($run -eq 'baseline') { 1 } else { 0 }
        $expectedFailures = if ($run -eq 'baseline') {
            'FAIL wheel-hidden-row', 'FAIL count-reselection', 'FAIL clipped-tall-row',
                'FAIL scrolled-merged-cell', 'FAIL lease-drop-focus-change', 'FAIL no-handler'
        }
        $actualFailures = @(Get-Content -LiteralPath $log | Where-Object { $_ -clike 'FAIL *' })
        $matched = $code -eq $expected -and (($actualFailures -join "`n") -ceq ($expectedFailures -join "`n"))
        Write-Host "[$run] $test exit=$code expected=$expected"
        [pscustomobject]@{ Run = $run; ExeSHA256 = $exeHash; DllSHA256 = (Get-FileHash -LiteralPath "$dir/xge.dll").Hash;
            Exit = $code; Expected = $expected; Matched = $matched }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($inputFile in $inputs) {
        if ($inputFile.Hash -ne (Get-FileHash -LiteralPath $inputFile.Path).Hash) { throw "Baseline input changed: $($inputFile.Path)" }
    }
    if ($results | Where-Object { !$_.Matched }) { exit 1 }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
exit 0
