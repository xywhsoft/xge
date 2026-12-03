param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$R114Dir = 'E:/codex-build/xge-ui-audit-round114-confirmed'
)

$ErrorActionPreference = 'Stop'
$sdk = (Resolve-Path -LiteralPath (Join-Path $R114Dir 'merged')).Path.Replace('\', '/')
$verified = Join-Path (Resolve-Path -LiteralPath $R114Dir).Path 'verified'
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
$scratch = (Join-Path $env:LOCALAPPDATA 'Temp').Replace('\', '/')
if ($out -notmatch ('^' + [regex]::Escape($scratch) + '/codex-r115-filedialog(?:[-\w]+)?$')) {
    throw 'Use a fresh codex-r115-filedialog directory under LOCALAPPDATA/Temp'
}
$pin = '7BEC2056349A205922C00ACD9143D491B4EE920A2CDF62E09055F93CCEABD437'
$inputs = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp", "$sdk/source/include/xui.h"
if ($inputs[0].Hash -ne $pin) { throw 'R114 DLL hash mismatch' }

# FileDialog enumerates the host Places tree during setup.
$keys = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders',
    'HKLM:\Software\Microsoft\Windows NT\CurrentVersion\ProfileList'
$folderValues = foreach ($key in $keys) {
    (Get-ItemProperty -LiteralPath $key).PSObject.Properties |
        Where-Object { $_.Name -notlike 'PS*' -and $_.Value -is [string] }
}
if (([IO.DriveInfo]::GetDrives() | Where-Object DriveType -eq Network) -or
    ($folderValues | Where-Object { [Environment]::ExpandEnvironmentVariables($_.Value) -match '^(\\\\|//)' })) {
    throw 'Use a Windows audit account without network drives or UNC folder redirections'
}

$probe = 'xui_file_dialog_win32_navigation_enter_test'
$regressions = @('xui_file_dialog_win32_address_shortcut_test', 'xui_file_dialog_address_tab_test',
    'xui_file_dialog_win32_name_test', 'xui_file_dialog_win32_folder_target_test', 'xui_file_dialog_win32_stale_click_test',
    'xui_file_dialog_win32_save_target_test', 'xui_file_dialog_session_test', 'xui_file_dialog_win32_accessibility_test',
    'xui_file_dialog_default_font_test', 'xui_file_dialog_directory_work_test')
$object = 'src_xui_controls_xui_file_dialog.c.o'
$control = 'src/xui/controls/xui_file_dialog.c'
$baseline = "$out/baseline"
$candidate = "$out/candidate"
New-Item -ItemType Directory -Path $out | Out-Null
New-Item -ItemType Directory -Path $baseline, $candidate, "$out/tmp" | Out-Null
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
if ((Get-FileHash -LiteralPath "$baseline/xge.dll").Hash -ne $pin) { throw 'Baseline DLL copy differs' }

$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$env:TEMP = $env:TMP = "$out/tmp"
$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', "-I$sdk/source/include", '@config/includes.rsp')
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $sources = Get-FileHash -LiteralPath $control, "tests/xui/$probe.c", 'tests/xui/xui_test_proxy.c'
    & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
        -c $control -o "$candidate/$object"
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
        if ($seen[$key] -ne 1) { throw "Expected exactly one link entry for $key" }
    }
    Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
    & gcc "@$candidate/link.rsp"
    if ($LASTEXITCODE) { throw 'Candidate link failed' }

    & gcc -std=c11 @flags "tests/xui/$probe.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" `
        -o "$baseline/$probe.exe" '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 `
        -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
    if ($LASTEXITCODE) { throw 'Probe build failed' }

    $inputs | Export-Csv -NoTypeInformation -LiteralPath "$out/baseline-inputs.csv"
    Get-FileHash -LiteralPath "$baseline/xge.dll", "$candidate/xge.dll", "$candidate/xge.lib",
        "$candidate/$object", "$baseline/$probe.exe" | Export-Csv -NoTypeInformation -LiteralPath "$out/artifacts.csv"
    $sources | Export-Csv -NoTypeInformation -LiteralPath "$out/source-hashes.csv"
    $results = foreach ($test in (@($probe) + $regressions)) {
        $source = if ($test -eq $probe) { "$baseline/$test.exe" } else { Join-Path $verified "$test.exe" }
        $hash = (Get-FileHash -LiteralPath $source).Hash
        foreach ($run in $baseline, $candidate) {
            $exe = "$run/$test.exe"
            if ($source -ne $exe) { Copy-Item -LiteralPath $source -Destination $exe }
            if ((Get-FileHash -LiteralPath $exe).Hash -ne $hash) { throw "Executable copy differs: $test" }
            $process = Start-Process -FilePath $exe -WorkingDirectory $run -PassThru -WindowStyle Hidden `
                -RedirectStandardOutput "$run/$test.log" -RedirectStandardError "$run/$test.stderr.log"
            if ($process.WaitForExit(120000)) {
                $code = $process.ExitCode
            } else {
                $process.Kill()
                $process.WaitForExit()
                $code = 'timeout'
            }
            $expected = if ($run -eq $baseline -and $test -eq $probe) { 2 } else { 0 }
            $side = Split-Path -Leaf $run
            Write-Host "${test} ${side}: exit $code (expected $expected)"
            [pscustomobject]@{ Test = $test; Run = $side; SHA256 = $hash; Exit = $code; Expected = $expected }
        }
    }
    $results | Export-Csv -NoTypeInformation -LiteralPath "$out/results.csv"
    foreach ($inputFile in ($inputs + $sources)) {
        if ($inputFile.Hash -ne (Get-FileHash -LiteralPath $inputFile.Path).Hash) { throw "Input changed: $($inputFile.Path)" }
    }
    if ($results | Where-Object { $_.Exit -ne $_.Expected }) { exit 1 }
} finally {
    Pop-Location
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
}
