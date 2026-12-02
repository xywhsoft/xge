param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$VerifiedDir,
    [Parameter(Mandatory)][string]$OutDir
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$verified = (Resolve-Path -LiteralPath $VerifiedDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if ($out -notmatch '^E:/codex-build/xge-ui-audit-round78/[^/]+(?:/.*)?$') { throw 'Use the round 78 E: output tree' }
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$probe = 'xui_file_dialog_win32_save_target_test'
$object = 'src_xui_controls_xui_file_dialog.c.o'
$regressions = @('xui_file_dialog_address_tab_test', 'xui_file_dialog_default_font_test',
    'xui_file_dialog_session_test', 'xui_file_dialog_win32_name_test', 'xui_file_dialog_win32_stale_click_test')

# FileDialog enumerates the host's usual roots even though the probe only opens its own fixture.
$keys = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders',
    'HKLM:\Software\Microsoft\Windows NT\CurrentVersion\ProfileList'
$folderValues = foreach ($key in $keys) {
    (Get-ItemProperty -LiteralPath $key).PSObject.Properties |
        Where-Object { $_.Name -notlike 'PS*' -and $_.Value -is [string] }
}
if ([IO.DriveInfo]::new('E:').DriveType -ne 'Fixed' -or
    ([IO.DriveInfo]::GetDrives() | Where-Object DriveType -eq Network) -or
    ($folderValues | Where-Object { [Environment]::ExpandEnvironmentVariables($_.Value) -match '^(\\\\|//)' })) {
    throw 'Use a fixed E: drive and a Windows test account without network drives or UNC folder redirections'
}

$inputs = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp"
New-Item -ItemType Directory -Path $baseline, $candidate, "$out/tmp" | Out-Null
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
if ((Get-FileHash -LiteralPath "$baseline/xge.dll").Hash -ne $inputs[0].Hash) { throw 'Baseline DLL copy differs' }

$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$env:TMP = $env:TEMP = "$out/tmp"
$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
        -c src/xui/controls/xui_file_dialog.c -o "$candidate/$object"
    if ($LASTEXITCODE) { throw 'FileDialog object build failed' }
    $seen = @{}
    $rsp = foreach ($line in Get-Content -LiteralPath "$sdk/link.rsp") {
        $arg = $line.Trim('"')
        if ([IO.Path]::GetFileName($arg) -eq $object) {
            $seen['object']++
            $inputs += Get-FileHash -LiteralPath $arg
            '"{0}/{1}"' -f $candidate, $object
        } elseif ($arg -eq "$sdk/xge.dll") {
            $seen['dll']++
            '"{0}/xge.dll"' -f $candidate
        } elseif ($arg -eq "-Wl,--out-implib,$sdk/xge.lib") {
            $seen['lib']++
            '"-Wl,--out-implib,{0}/xge.lib"' -f $candidate
        } else { $line }
    }
    foreach ($key in 'object', 'dll', 'lib') {
        if ($seen[$key] -ne 1) { throw "Expected one link entry for $key" }
    }
    Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
    & gcc "@$candidate/link.rsp"
    if ($LASTEXITCODE) { throw 'Candidate link failed' }
    & gcc @flags "tests/xui/$probe.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" `
        -o "$baseline/$probe.exe" '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 `
        -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
    if ($LASTEXITCODE) { throw 'Probe build failed' }

    $inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-inputs.csv"
    Get-FileHash -LiteralPath "$baseline/xge.dll", "$candidate/xge.dll", "$baseline/$probe.exe" |
        Export-Csv -NoTypeInformation -LiteralPath "$out/artifacts.csv"
    $failed = $false
    $results = foreach ($test in (@($probe) + $regressions)) {
        $source = if ($test -eq $probe) { "$baseline/$test.exe" } else { "$verified/$test.exe" }
        $hash = (Get-FileHash -LiteralPath $source).Hash
        foreach ($run in $baseline, $candidate) {
            $exe = "$run/$test.exe"
            if ($source -ne $exe) { Copy-Item -LiteralPath $source -Destination $exe }
            if ((Get-FileHash -LiteralPath $exe).Hash -ne $hash) { throw "Executable copy differs: $test" }
            Push-Location -LiteralPath $run
            try {
                & $exe 2>&1 | Tee-Object -FilePath "$run/$test.log" | Out-Host
                $code = $LASTEXITCODE
            } finally { Pop-Location }
            $expected = if ($run -eq $baseline -and $test -eq $probe) { 2 } else { 0 }
            if ($code -ne $expected) { $failed = $true }
            [pscustomobject]@{ Test = $test; Run = Split-Path -Leaf $run; SHA256 = $hash; Exit = $code; Expected = $expected }
        }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($inputFile in $inputs) {
        if ($inputFile.Hash -ne (Get-FileHash -LiteralPath $inputFile.Path).Hash) { throw "Baseline changed: $($inputFile.Path)" }
    }
    if ($failed) { exit 1 }
} finally {
    Pop-Location
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
}
