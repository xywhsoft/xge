param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$BaselineSha256,
    [string]$HeaderRef = 'HEAD',
    [switch]$BaselineOnly,
    [ValidateRange(1, 10)][int]$Repeat = 1
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$probe = 'xui_tree_view_round77_accessible_identity_test'
$object = 'src_xui_controls_xui_tree_view.c.o'
$source = 'src/xui/controls/xui_tree_view.c'
$link = @(Get-Content -LiteralPath "$sdk/link.rsp")
$oldObject = @($link | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -ceq $object })
if ($oldObject.Count -ne 1) { throw 'Expected one baseline TreeView link object' }
$inputs = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $oldObject[0]
if ($BaselineSha256 -and $inputs[0].Hash -ne $BaselineSha256) { throw 'Baseline DLL hash mismatch' }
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
    & git archive --format=tar "--output=$out/tmp/include.tar" $HeaderRef include
    if ($LASTEXITCODE -ne 0) { throw 'Cannot archive pinned headers' }
    & tar -xf "$out/tmp/include.tar" -C "$out/pinned"
    if ($LASTEXITCODE -ne 0) { throw 'Cannot unpack pinned headers' }
    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0',
        "-I$out/pinned/include", '@config/includes.rsp')
    & gcc @flags "tests/xui/$probe.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" -o "$out/pinned/$probe.exe" '-Wl,--no-insert-timestamp' -lole32 -loleaut32 -luser32
    if ($LASTEXITCODE -ne 0) { throw 'Probe compilation failed' }
    $exeHash = (Get-FileHash -LiteralPath "$out/pinned/$probe.exe").Hash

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

    $results = foreach ($run in $runs) {
        $dir = "$out/$run"
        Copy-Item -LiteralPath "$out/pinned/$probe.exe" -Destination $dir
        if ((Get-FileHash -LiteralPath "$dir/$probe.exe").Hash -ne $exeHash) { throw "EXE changed: $dir/$probe.exe" }
        $dllHash = (Get-FileHash -LiteralPath "$dir/xge.dll").Hash
        foreach ($mode in 'identity', 'focus', 'retirement') {
            $arguments = @(if ($mode -ne 'identity') { "--$mode" })
            for ($trial = 1; $trial -le $Repeat; $trial++) {
                $log = "$dir/$mode-$trial.log"
                Push-Location -LiteralPath $dir
                try {
                    & ".\$probe.exe" @arguments 2>&1 | Tee-Object -FilePath $log | Out-Host
                    $code = $LASTEXITCODE
                } finally { Pop-Location }
                $failures = @((Get-Content -LiteralPath $log) -clike 'FAIL *').Count
                $matched = $code -eq 0 -or ($run -eq 'baseline' -and $mode -eq 'retirement' -and $code -eq 1)
                if ($mode -eq 'retirement') {
                    $matched = $matched -and ((Get-Content -LiteralPath $log -Tail 1) -ceq
                        "TreeView UIA retirement: $(6 - $failures)/6 passed, $failures failed")
                }
                Write-Host "[$run] $mode trial=$trial exit=$code failures=$failures"
                [pscustomobject]@{ Run = $run; Mode = $mode; Arguments = $arguments -join ' '; Trial = $trial
                    ExeSHA256 = $exeHash; DllSHA256 = $dllHash; Exit = $code; Failures = $failures; Matched = $matched }
            }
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
