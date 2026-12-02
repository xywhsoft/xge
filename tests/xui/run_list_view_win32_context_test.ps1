param(
    [string]$BaselineDir = 'E:/codex-build/xge-ui-audit-round74/merged-final',
    [string]$VerifiedDir = 'E:/codex-build/xge-ui-audit-round74/verified-final',
    [string]$OutDir = "E:/codex-build/xge-ui-audit-round75/list-view-native-context/run-$(Get-Date -Format yyyyMMdd-HHmmss-fff)",
    [string]$CandidateDll
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$verified = (Resolve-Path -LiteralPath $VerifiedDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
$area = 'E:/codex-build/xge-ui-audit-round75/list-view-native-context'
if ($out -ne $area -and -not $out.StartsWith("$area/", [StringComparison]::OrdinalIgnoreCase)) {
    throw "Output must stay under $area"
}
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
if ($CandidateDll) { $CandidateDll = (Resolve-Path -LiteralPath $CandidateDll).Path }
$baselineHash = 'CBF7DE5EF90537E8F4EBC15A8F89AEEC5B93E5CBE75358C1EE3B2BFF63EB0CAE'
$probe = 'xui_list_view_win32_context_test'
$object = 'src_xui_controls_xui_list_view.c.o'
$link = Get-Content -LiteralPath "$sdk/link.rsp"
$baselineObject = @($link | ForEach-Object { $_.Trim('"') } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($baselineObject.Count -ne 1) { throw 'Expected exactly one baseline ListView object' }
$baselineFiles = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $baselineObject[0]
if ($baselineFiles[0].Hash -ne $baselineHash -or (Get-FileHash -LiteralPath "$verified/xge.dll").Hash -ne $baselineHash) {
    throw 'Expected exact round-74 merged and verified DLLs for 1d0f8aaa'
}

function Invoke-Check([string]$Phase, [string]$Name) {
    $run = "$out/$Phase"
    $exe = "$run/$Name.exe"
    $stdout = "$run/$Name.log"
    $stderr = "$run/$Name.stderr.log"
    $process = Start-Process -FilePath $exe -WorkingDirectory $run -PassThru -WindowStyle Hidden `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    if (-not $process.WaitForExit(60000)) {
        Stop-Process -Id $process.Id -ErrorAction SilentlyContinue
        throw "$Phase/$Name timed out; logs are under $run"
    }
    Write-Host "[$Phase/$Name] exit $($process.ExitCode)"
    $lines = @(Get-Content -LiteralPath $stdout, $stderr)
    $lines | Out-Host
    $dll = [IO.Path]::GetFullPath("$run/xge.dll")
    if ($Name -eq $probe -and $process.ExitCode -ne 2 -and $lines -notcontains "Loaded DLL: $dll") {
        throw "$Phase probe did not identify the expected DLL: $dll"
    }
    [pscustomobject]@{
        Phase = $Phase
        Test = $Name
        Exit = $process.ExitCode
        ExeSHA256 = (Get-FileHash -LiteralPath $exe).Hash
        DllSHA256 = (Get-FileHash -LiteralPath $dll).Hash
    }
}

New-Item -ItemType Directory -Force -Path "$out/tmp", "$out/baseline", "$out/candidate" | Out-Null
$oldTemp = $env:TEMP
$oldTmp = $env:TMP
$oldTmpDir = $env:TMPDIR
$env:TEMP = $env:TMP = $env:TMPDIR = "$out/tmp"
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    & git archive --format=tar "--output=$out/tmp/header.tar" 1d0f8aaa include/xui.h
    if ($LASTEXITCODE -ne 0) { throw 'Could not archive the pinned public header' }
    & tar -xf "$out/tmp/header.tar" -C $out
    if ($LASTEXITCODE -ne 0) { throw 'Could not extract the pinned public header' }

    $flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', "-I$out/include", '@config/includes.rsp')
    & gcc @flags "tests/xui/$probe.c" "$sdk/xge.lib" -o "$out/$probe.exe" '-Wl,--no-insert-timestamp' -luser32
    if ($LASTEXITCODE -ne 0) { throw 'Probe build failed' }

    $tests = @($probe, 'xui_list_view_context_focus_test', 'xui_list_view_repeat_reentry_test', 'xui_list_view_test')
    foreach ($phase in 'baseline', 'candidate') {
        Copy-Item -LiteralPath "$out/$probe.exe" -Destination "$out/$phase"
        foreach ($test in ($tests | Select-Object -Skip 1)) {
            Copy-Item -LiteralPath "$verified/$test.exe" -Destination "$out/$phase"
        }
    }
    Copy-Item -LiteralPath "$sdk/xge.dll" -Destination "$out/baseline"
    if ((Get-FileHash -LiteralPath "$out/baseline/xge.dll").Hash -ne $baselineHash) { throw 'Baseline copy differs' }
    $base = Invoke-Check 'baseline' $probe
    $base | Export-Csv -LiteralPath "$out/baseline/result.csv" -NoTypeInformation

    if ($CandidateDll) {
        Write-Host "Candidate DLL: $CandidateDll"
        Copy-Item -LiteralPath $CandidateDll -Destination "$out/candidate/xge.dll"
        if ((Get-FileHash -LiteralPath "$out/candidate/xge.dll").Hash -ne (Get-FileHash -LiteralPath $CandidateDll).Hash) {
            throw 'Supplied candidate DLL copy differs'
        }
    } else {
        # Rebuild only ListView; the round-74 bridge and every other object are left in place.
        Write-Host 'Candidate DLL: round-74 link with ListView rebuilt from the workspace'
        $run = "$out/candidate"
        & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c src/xui/controls/xui_list_view.c -o "$run/$object"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate ListView compile failed' }
        $replacements = @{}
        $replacements[$baselineObject[0]] = "$run/$object"
        $replacements["$sdk/xge.dll"] = "$run/xge.dll"
        $replacements["-Wl,--out-implib,$sdk/xge.lib"] = "-Wl,--out-implib,$run/xge.lib"
        $seen = @{}
        $rsp = foreach ($line in $link) {
            $argument = $line.Trim('"')
            if ($replacements.ContainsKey($argument)) {
                $seen[$argument]++
                '"{0}"' -f $replacements[$argument]
            } else { $line }
        }
        foreach ($argument in $replacements.Keys) {
            if ($seen[$argument] -ne 1) { throw "Expected exactly one link entry: $argument" }
        }
        Set-Content -LiteralPath "$run/link.rsp" -Value $rsp -Encoding ascii
        & gcc "@$run/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }
    }

    $results = @($base; Invoke-Check 'candidate' $probe
        foreach ($test in ($tests | Select-Object -Skip 1)) {
            Invoke-Check 'baseline' $test
            Invoke-Check 'candidate' $test
        })
    $results | Export-Csv -LiteralPath "$out/results.csv" -NoTypeInformation
    foreach ($test in $tests) {
        $hashes = @($results | Where-Object Test -eq $test | Select-Object -ExpandProperty ExeSHA256 -Unique)
        if ($hashes.Count -ne 1) { throw "Different executables used for $test" }
    }
    foreach ($file in $baselineFiles) {
        if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "Baseline artifact changed: $($file.Path)" }
    }
    if ($results | Where-Object { $_.Exit -ne 0 }) { throw "Verification failed; see $out/results.csv" }
} finally {
    Pop-Location
    $env:TEMP = $oldTemp
    $env:TMP = $oldTmp
    $env:TMPDIR = $oldTmpDir
}
