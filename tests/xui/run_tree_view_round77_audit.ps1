param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$VerifiedDir,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$verified = (Resolve-Path -LiteralPath $VerifiedDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$base = '68620d19ec40cb2f32d2407e7f8dc985509bb8df'
$probe = 'xui_tree_view_round77_accessible_identity_test'
$object = 'src_xui_controls_xui_tree_view.c.o'
$source = 'src/xui/controls/xui_tree_view.c'
$link = @(Get-Content -LiteralPath "$sdk/link.rsp")
$oldObject = @($link | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -ceq $object })
if ($oldObject.Count -ne 1) { throw 'Expected one baseline TreeView link object' }
$inputs = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $oldObject[0], "$verified/xge.dll"
if ($inputs[0].Hash -ne $inputs[-1].Hash) { throw 'Verified test DLL is not the exact baseline' }
$runs = @('baseline')
if (!$BaselineOnly) { $runs += 'candidate' }
New-Item -ItemType Directory -Path (@("$out/tmp", "$out/pinned") + @($runs | ForEach-Object { "$out/$_" })) | Out-Null
$inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination "$out/baseline"
if ((Get-FileHash -LiteralPath "$out/baseline/xge.dll").Hash -ne $inputs[0].Hash) { throw 'Baseline DLL copy differs' }

$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    & git merge-base --is-ancestor $base HEAD
    if ($LASTEXITCODE -ne 0) { throw 'Round 77 base must be an ancestor of HEAD' }
    # Compile against the committed public headers, independently of nearby work.
    & git archive --format=tar "--output=$out/tmp/include.tar" $base include
    if ($LASTEXITCODE -ne 0) { throw 'Cannot archive baseline headers' }
    & tar -xf "$out/tmp/include.tar" -C "$out/pinned"
    if ($LASTEXITCODE -ne 0) { throw 'Cannot unpack baseline headers' }
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0',
        "-I$out/pinned/include", '@config/includes.rsp')
    & gcc @flags "tests/xui/$probe.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" -o "$out/pinned/$probe.exe" '-Wl,--no-insert-timestamp' -lole32 -loleaut32 -luser32
    if ($LASTEXITCODE -ne 0) { throw 'Probe compilation failed' }

    if (!$BaselineOnly) {
        $candidate = "$out/candidate"
        $defines = @('-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL', '-DXGE_BUILD_PROFILE=0', '-DXGE_ENABLE_HARFBUZZ=1')
        & gcc @flags @defines -c $source -o "$candidate/$object"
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

    $tests = [ordered]@{$probe = "$out/pinned/$probe.exe"}
    if (!$BaselineOnly) {
        & gcc @flags tests/xui/xui_tree_view_test.c tests/xui/xui_test_proxy.c "$sdk/xge.lib" -o "$out/pinned/xui_tree_view_test.exe" '-Wl,--no-insert-timestamp' -luser32
        if ($LASTEXITCODE -ne 0) { throw 'TreeView regression compilation failed' }
        $tests['xui_tree_view_test'] = "$out/pinned/xui_tree_view_test.exe"
        foreach ($test in 'xui_tree_adapter_lifetime_test', 'xui_tree_view_reveal_test',
            'xui_tree_view_round68_adapter_focus_test', 'xui_tree_view_win32_context_test',
            'xui_tree_icon_test', 'xui_tree_painter_ownership_test') {
            $tests[$test] = "$verified/$test.exe"
        }
    }
    $baselineFailures = @(
        'FAIL reorder: XUI node and parent IDs changed',
        'FAIL reorder: retained UIA identity, focus or bounds belong to a different row',
        'FAIL reorder: retained Toggle did not affect only its target',
        'FAIL remove: stale actions remained live'
    )
    $results = foreach ($test in $tests.Keys) {
        $exeHash = (Get-FileHash -LiteralPath $tests[$test]).Hash
        foreach ($run in $runs) {
            $dir = "$out/$run"
            Copy-Item -LiteralPath $tests[$test] -Destination $dir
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
                $logged = @(Get-Content -LiteralPath $log | Where-Object { $_ -clike 'FAIL *' })
                $matched = $matched -and (($baselineFailures -join [char]10) -ceq ($logged -join [char]10))
            }
            Write-Host "[$run] $test exit=$code expected=$expected"
            [pscustomobject]@{ Test = $test; Run = $run; ExeSHA256 = $exeHash
                DllSHA256 = (Get-FileHash -LiteralPath "$dir/xge.dll").Hash; Exit = $code
                Expected = $expected; Matched = $matched }
        }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($inputFile in $inputs) {
        if ($inputFile.Hash -ne (Get-FileHash -LiteralPath $inputFile.Path).Hash) { throw "Baseline changed: $($inputFile.Path)" }
    }
    if ($results | Where-Object { !$_.Matched }) { exit 1 }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
exit 0
