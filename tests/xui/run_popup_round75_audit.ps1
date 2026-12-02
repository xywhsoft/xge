#requires -Version 7.0
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$BaselineDir = 'E:/codex-build/xge-ui-audit-round74/merged-final',
    [string]$VerifiedDir = 'E:/codex-build/xge-ui-audit-round74/verified-final',
    [switch]$BaselineOnly,
    [switch]$FaultInjection
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path.Replace('\', '/')
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$verified = (Resolve-Path -LiteralPath $VerifiedDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$base = "$out/baseline"
$candidate = "$out/candidate"
$pristine = "$out/pristine"
$source = 'src/xui/controls/xui_popup.c'
$object = 'src_xui_controls_xui_popup.c.o'
$probe = 'xui_popup_round75_focus_test'
$matrix = 'xui_native_popup_matrix_test'

$link = Get-Content -LiteralPath "$sdk/link.rsp"
$old = @($link | ForEach-Object { $_.Trim('"') -replace '\\+', '/' } | Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($old.Count -ne 1) { throw 'Expected one baseline Popup object' }
$inputs = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $old[0], "$verified/$matrix.exe"
New-Item -ItemType Directory -Path $base, $pristine, "$out/tmp" | Out-Null
$inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $base
if ((Get-FileHash -LiteralPath "$base/xge.dll").Hash -ne $inputs[0].Hash) { throw 'Baseline DLL differs' }

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
$probeFlags = @()
$objectFlags = @('-DXGE_ENABLE_HARFBUZZ=1')
if ($FaultInjection) {
    $probeFlags = @('-DXUI_POPUP_TEST_FAULT_INJECTION', '-DXRT_MODULE_MEMORY_DEBUG=1')
    $objectFlags = @('-DXGE_ENABLE_HARFBUZZ=0', '-DXRT_MODULE_MEMORY_DEBUG=1')
}
$libs = @("$sdk/xge.lib", '-Wl,--no-insert-timestamp', '-lm', '-lws2_32', '-liphlpapi', '-lgdi32',
    '-luser32', '-lshell32', '-lopengl32', '-lole32', '-loleaut32', '-lwinmm', '-lavrt')
$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location $pristine
try {
    & git -C $repo archive --format=tar "--output=$out/pristine.tar" 1d0f8aaa -- include src config extlibs/xrt modules/xlayout
    if ($LASTEXITCODE -ne 0) { throw 'Could not archive exact baseline sources' }
    & tar -xf "$out/pristine.tar"
    if ($LASTEXITCODE -ne 0) { throw 'Could not extract exact baseline sources' }
    & gcc @flags @probeFlags "$repo/tests/xui/xui_popup_focus_test.c" -o "$base/$probe.exe" @libs
    if ($LASTEXITCODE -ne 0) { throw 'Popup focus test failed to compile' }
    & gcc @flags "$repo/tests/xui/xui_popup_test.c" "$repo/tests/xui/xui_test_proxy.c" -o "$base/xui_popup_test.exe" @libs
    if ($LASTEXITCODE -ne 0) { throw 'Popup behavior test failed to compile' }
    Copy-Item -LiteralPath "$verified/$matrix.exe" -Destination $base

    $runs = @($base)
    if (-not $BaselineOnly) {
        New-Item -ItemType Directory -Path $candidate | Out-Null
        Copy-Item -LiteralPath "$repo/$source" -Destination "$pristine/$source"
        & gcc @flags @objectFlags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 `
            -c $source -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw 'Popup object failed to compile' }
        $replace = @{
            $old[0] = "$candidate/$object"
            "$sdk/xge.dll" = "$candidate/xge.dll"
            "-Wl,--out-implib,$sdk/xge.lib" = "-Wl,--out-implib,$candidate/xge.lib"
        }
        $seen = @{}
        $rsp = foreach ($line in $link) {
            $arg = $line.Trim('"') -replace '\\+', '/'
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
        Copy-Item -LiteralPath "$base/$probe.exe", "$base/xui_popup_test.exe", "$base/$matrix.exe" -Destination $candidate
        $runs += $candidate
    }

    $cases = @(
        @{ Name = 'owner_rebind_modal_focus'; Exe = $probe; Args = @('owner_rebind_modal_focus'); BaseExit = 1 },
        @{ Name = 'escape_replaces_popup'; Exe = $probe; Args = @('escape_replaces_popup'); BaseExit = 0 },
        @{ Name = 'all_focus_cases'; Exe = $probe; Args = @(); BaseExit = 1 },
        @{ Name = 'popup_behavior'; Exe = 'xui_popup_test'; Args = @(); BaseExit = 0 },
        @{ Name = 'native_popup_matrix'; Exe = $matrix; Args = @(); BaseExit = 0 }
    )
    if ($FaultInjection) {
        $cases += @{ Name = 'owner_rebind_focus_oom'; Exe = $probe; Args = @('owner_rebind_focus_oom'); BaseExit = 1 }
    }
    $results = foreach ($run in $runs) {
        Push-Location $run
        try {
            New-Item -ItemType Directory -Path "$run/build" | Out-Null
            $dllHash = (Get-FileHash -LiteralPath "$run/xge.dll").Hash
            foreach ($case in $cases) {
                $exe = "$($case.Exe).exe"
                $argsForCase = $case.Args
                $hash = (Get-FileHash -LiteralPath "$run/$exe").Hash
                if ($hash -ne (Get-FileHash -LiteralPath "$base/$exe").Hash) { throw "Executable differs: $run/$exe" }
                & ".\$exe" @argsForCase 2>&1 | Set-Content -LiteralPath "$run/$($case.Name).log"
                $code = $LASTEXITCODE
                $expected = if ($run -eq $base) { $case.BaseExit } else { 0 }
                Write-Host "$run/$($case.Name) exit=$code expected=$expected"
                [pscustomobject]@{ Run = Split-Path -Leaf $run; Test = $case.Name; Exit = $code; Expected = $expected;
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
