#requires -Version 7.0
param(
    [string]$OutDir = "E:/codex-build/xge-ui-audit-round76/popup/run-$(Get-Date -Format yyyyMMdd-HHmmss-fff)",
    [ValidateRange(1, 30)][int]$Repeats = 3,
    [switch]$BaselineOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path.Replace('\', '/')
$revision = '57aff5d5'
$sdk = 'E:/codex-build/xge-ui-audit-round75/merged-final'
$verified = 'E:/codex-build/xge-ui-audit-round75/verified-final'
$area = 'E:/codex-build/xge-ui-audit-round76/popup'
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (-not $out.StartsWith("$area/", [StringComparison]::OrdinalIgnoreCase)) { throw "Output must stay under $area" }
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$base = "$out/baseline"
$current = "$out/current"
$pristine = "$out/pristine"
$probe = 'xui_popup_win32_keys_test'
$source = 'src/xui/controls/xui_popup.c'
$object = 'src_xui_controls_xui_popup.c.o'
$dllHash = 'AB90D0FABAB763CD497EDA68D90E7CD1D7665B6C887243AFEDA1FFE1D4B88294'
$libHash = '3C64E30CDF6063916D932EE537DEBEA294D61C1A063916747A5B9E53D38A9656'
$link = Get-Content -LiteralPath "$sdk/link.rsp"
$oldObject = @($link | ForEach-Object { $_.Trim('"') -replace '\\+', '/' } |
    Where-Object { [IO.Path]::GetFileName($_) -eq $object })
if ($oldObject.Count -ne 1) { throw 'Expected exactly one round-75 Popup object' }
$inputs = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", $oldObject[0], "$verified/xge.dll"
if ($inputs[0].Hash -ne $dllHash -or $inputs[1].Hash -ne $libHash -or $inputs[4].Hash -ne $dllHash) {
    throw "Expected the exact round-75 DLL and import library for $revision"
}
$regressions = @('xui_popup_round75_focus_test', 'xui_native_popup_matrix_test', 'xui_input_test', 'xui_accessibility_test',
    'xui_menu_interaction_audit_test', 'xui_menubar_win32_navigation_test', 'xui_combobox_win32_activation_test',
    'xui_msgbox_win32_keyboard_test', 'xui_file_dialog_session_test')
$regressionInputs = Get-FileHash -LiteralPath @($regressions | ForEach-Object { "$verified/$_.exe" })
$allInputs = $inputs + $regressionInputs

function Invoke-Check([string]$Run, [string]$Name, [string]$Case, [int]$Attempt, [int]$Expected) {
    $exe = "$Run/$Name.exe"
    $stem = if ($Case) { "$Run/$Case-$Attempt" } else { "$Run/$Name" }
    $params = @{FilePath = $exe; WorkingDirectory = $Run; PassThru = $true; WindowStyle = 'Hidden';
        RedirectStandardOutput = "$stem.log"; RedirectStandardError = "$stem.stderr.log" }
    if ($Case) { $params.ArgumentList = $Case }
    $process = Start-Process @params
    if (-not $process.WaitForExit(120000)) {
        Stop-Process -Id $process.Id -ErrorAction SilentlyContinue
        throw "Timed out: $stem"
    }
    $phase = Split-Path -Leaf $Run
    Write-Host "[$phase/$(Split-Path -Leaf $stem)] exit=$($process.ExitCode) expected=$Expected"
    if ($Name -eq $probe) {
        $lines = @(Get-Content -LiteralPath "$stem.log")
        $lines | Select-Object -Last 1 | Out-Host
        if ($lines -notcontains "Loaded DLL: $([IO.Path]::GetFullPath("$Run/xge.dll"))") {
            throw "Probe did not identify the expected DLL: $stem"
        }
        if ($Expected -eq 1 -and $lines -notcontains '  after held Escape: replacement_open=0 replacement_closes=1') {
            throw "The baseline did not reproduce the early dismissal: $stem"
        }
    }
    $hash = (Get-FileHash -LiteralPath $exe).Hash
    if ($hash -ne (Get-FileHash -LiteralPath "$base/$Name.exe").Hash) { throw "Different executable: $exe" }
    [pscustomobject]@{Phase = $phase; Test = $Name; Case = $Case; Attempt = $Attempt;
        Exit = $process.ExitCode; Expected = $Expected; ExeSHA256 = $hash;
        DllSHA256 = (Get-FileHash -LiteralPath "$Run/xge.dll").Hash}
}

New-Item -ItemType Directory -Path "$base/build", $pristine, "$out/tmp" | Out-Null
$allInputs | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $base
if ((Get-FileHash -LiteralPath "$base/xge.dll").Hash -ne $dllHash) { throw 'Baseline DLL copy differs' }

$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
Push-Location $pristine
try {
    & git -C $repo archive --format=tar "--output=$out/tmp/pristine.tar" $revision -- include src/xui config extlibs/xrt modules/xlayout
    if ($LASTEXITCODE -ne 0) { throw 'Could not archive pinned build inputs' }
    & tar -xf "$out/tmp/pristine.tar"
    if ($LASTEXITCODE -ne 0) { throw 'Could not extract pinned build inputs' }
    & gcc @flags "$repo/tests/xui/$probe.c" "$sdk/xge.lib" -o "$base/$probe.exe" '-Wl,--no-insert-timestamp' -luser32
    if ($LASTEXITCODE -ne 0) { throw 'Popup native probe failed to compile' }
    foreach ($input in $regressionInputs) { Copy-Item -LiteralPath $input.Path -Destination $base }

    $runs = @($base)
    if (-not $BaselineOnly) {
        New-Item -ItemType Directory -Path "$current/build" | Out-Null
        Copy-Item -LiteralPath "$repo/$source" -Destination "$pristine/$source"
        & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c $source -o "$current/$object"
        if ($LASTEXITCODE -ne 0) { throw 'Current Popup object failed to compile' }
        $replace = @{
            $oldObject[0] = "$current/$object"
            "$sdk/xge.dll" = "$current/xge.dll"
            "-Wl,--out-implib,$sdk/xge.lib" = "-Wl,--out-implib,$current/xge.lib"
        }
        $seen = @{}
        $response = foreach ($line in $link) {
            $arg = $line.Trim('"') -replace '\\+', '/'
            if ($replace.ContainsKey($arg)) { $seen[$arg]++; '"{0}"' -f $replace[$arg] } else { $line }
        }
        foreach ($arg in $replace.Keys) {
            if ($seen[$arg] -ne 1) { throw "Expected one link entry for $arg" }
        }
        Set-Content -LiteralPath "$current/link.rsp" -Value $response -Encoding ascii
        & gcc "@$current/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Current Popup DLL failed to link' }
        Get-FileHash -LiteralPath "$pristine/$source", "$current/$object", "$current/xge.dll", "$current/xge.lib" |
            Export-Csv -NoTypeInformation -LiteralPath "$out/current-sha256.csv"
        foreach ($name in (@($probe) + $regressions)) { Copy-Item -LiteralPath "$base/$name.exe" -Destination $current }
        $runs += $current
    }

    $cases = @('escape_replacement', 'escape_held_replacement', 'owner_rebind_first_key')
    $results = @(foreach ($run in $runs) {
        foreach ($case in $cases) {
            # The pinned original dismisses the callback's replacement on the repeat down.
            $expected = if ($run -eq $base -and $case -eq 'escape_held_replacement') { 1 } else { 0 }
            for ($attempt = 1; $attempt -le $Repeats; ++$attempt) {
                Invoke-Check $run $probe $case $attempt $expected
            }
        }
        foreach ($name in $regressions) { Invoke-Check $run $name '' 1 0 }
    })
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($input in $allInputs) {
        if ($input.Hash -ne (Get-FileHash -LiteralPath $input.Path).Hash) { throw "Baseline input changed: $($input.Path)" }
    }
    if ($results | Where-Object { $_.Exit -ne $_.Expected }) { throw "Verification failed: $out/results.csv" }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
