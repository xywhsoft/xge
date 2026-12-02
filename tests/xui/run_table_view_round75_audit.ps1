#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$Compiler = 'gcc',
    [string]$VerifiedTestsDir,
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$test = 'xui_table_view_win32_selection_mode_test'
$checks = @($test)
if ($VerifiedTestsDir -and !$BaselineOnly) {
    $verified = (Resolve-Path -LiteralPath $VerifiedTestsDir).Path
    $checks += 'xui_table_view_test', 'xui_table_view_win32_test', 'xui_table_view_win32_accessibility_test',
        'xui_table_view_column_visibility_test', 'xui_table_view_context_reveal_test', 'xui_table_view_default_font_test',
        'xui_table_view_pixel_test', 'xui_table_provider_lifetime_test', 'xui_table_grid_test',
        'xui_table_grid_target_test', 'xui_grid_focus_test'
}
$object = 'src_xui_controls_xui_table_view.c.o'
$link = Get-Content -LiteralPath "$sdk/link.rsp"
$old = @($link | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($old.Count -ne 1) { throw 'Expected one baseline TableView object' }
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
    # Exclude the unrelated working-tree header edits from both builds.
    & git archive --format=tar "--output=$out/tmp/header.tar" 1d0f8aaa include/xui.h
    if ($LASTEXITCODE -ne 0) { throw 'Could not archive the baseline header' }
    & tar -xf "$out/tmp/header.tar" -C $out
    if ($LASTEXITCODE -ne 0) { throw 'Could not extract the baseline header' }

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
    & $Compiler @flags "tests/xui/$test.c" "$sdk/xge.lib" -o $exe `
        '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
    if ($LASTEXITCODE -ne 0) { throw 'Test compilation failed' }
    $results = foreach ($check in $checks) {
        $filename = "$check.exe"
        $origin = if ($check -eq $test) { $exe } else { Join-Path $verified $filename }
        $exeHash = (Get-FileHash -LiteralPath $origin).Hash
        foreach ($run in $runs) {
            $dir = "$out/$run"
            if ($run -ne 'baseline' -or $check -ne $test) { Copy-Item -LiteralPath $origin -Destination $dir }
            if ((Get-FileHash -LiteralPath "$dir/$filename").Hash -ne $exeHash) { throw "Test EXE changed: $dir/$filename" }
            $log = "$dir/$check.log"
            Push-Location -LiteralPath $dir
            try {
                $testArgs = @()
                if ($check -eq 'xui_table_view_pixel_test') {
                    New-Item -ItemType Directory -Path "$dir/pixels" | Out-Null
                    $testArgs = @('pixels', 'strict')
                }
                & ".\$filename" @testArgs 2>&1 | Tee-Object -FilePath $log | Out-Host
                $code = $LASTEXITCODE
            } finally { Pop-Location }
            $repro = $check -eq $test -and $run -eq 'baseline'
            $expected = if ($repro) { 2 } else { 0 }
            $expectedFailures = if ($repro) { 'FAIL row-to-cell-0', 'FAIL row-to-cell-1', 'FAIL row-to-cell-2' }
            $actualFailures = @(Get-Content -LiteralPath $log | Where-Object { $_ -clike 'FAIL *' })
            $matched = $code -eq $expected -and (($actualFailures -join "`n") -ceq ($expectedFailures -join "`n"))
            Write-Host "[$run] $check exit=$code expected=$expected"
            [pscustomobject]@{ Test = $check; Run = $run; ExeSHA256 = $exeHash;
                DllSHA256 = (Get-FileHash -LiteralPath "$dir/xge.dll").Hash;
                Exit = $code; Expected = $expected; Matched = $matched }
        }
        if ($check -eq 'xui_table_view_pixel_test') {
            foreach ($file in 'grid.rgba', 'pixels.json') {
                $hash = (Get-FileHash -LiteralPath "$out/baseline/pixels/$file").Hash
                if ($hash -ne (Get-FileHash -LiteralPath "$out/candidate/pixels/$file").Hash) {
                    throw "Pixel output differs: $file"
                }
                Write-Host "$file identical SHA256=$hash"
            }
        }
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
