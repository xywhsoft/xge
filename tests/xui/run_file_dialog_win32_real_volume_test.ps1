param(
    [Parameter(Mandatory)][string]$SdkDir,
    [ValidateSet('SmbChange', 'RemovableCycle')][string]$Mode = 'SmbChange',
    [string]$FixtureRoot,
    [switch]$IsolatedAccount,
    [switch]$BuildOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $SdkDir).Path
$dll = Join-Path $sdk 'xge.dll'
$lib = Join-Path $sdk 'xge.lib'
if (!(Test-Path -LiteralPath $dll -PathType Leaf) -or !(Test-Path -LiteralPath $lib -PathType Leaf)) {
    throw 'SdkDir must contain an already-built xge.dll and xge.lib.'
}
$temp = [IO.Path]::GetTempPath()
if ($temp -notmatch '^[A-Za-z]:\\' -or [IO.DriveInfo]::new($temp.Substring(0, 3)).DriveType -ne 'Fixed') {
    throw 'Build artifacts require a local fixed-drive TEMP directory.'
}
$out = Join-Path $temp ('xui-file-dialog-real-volume-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $out | Out-Null
Copy-Item -LiteralPath $dll -Destination $out
$probe = 'xui_file_dialog_win32_real_volume_test'
$exe = Join-Path $out "$probe.exe"
Push-Location -LiteralPath (Join-Path $PSScriptRoot '../..')
try {
    & gcc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type `
        -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 "-I$sdk/source/include" '@config/includes.rsp' `
        "tests/xui/$probe.c" tests/xui/xui_test_proxy.c $lib -o $exe '-Wl,--no-insert-timestamp' `
        -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
    if ($LASTEXITCODE) { throw 'FileDialog real-volume probe build failed.' }
} finally { Pop-Location }
Write-Host "FileDialog real-volume artifacts: $out"
Write-Host "xge.dll SHA256: $((Get-FileHash -LiteralPath (Join-Path $out 'xge.dll')).Hash)"
Write-Host "Probe SHA256: $((Get-FileHash -LiteralPath $exe).Hash)"
if ($BuildOnly) { exit 0 }

# Places can consult ambient known folders. Check configuration, not the paths it names.
if ($FixtureRoot -and $IsolatedAccount) {
    $keys = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders',
        'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\Shell Folders',
        'HKLM:\Software\Microsoft\Windows\CurrentVersion\Explorer\User Shell Folders',
        'HKLM:\Software\Microsoft\Windows\CurrentVersion\Explorer\Shell Folders',
        'HKLM:\Software\Microsoft\Windows NT\CurrentVersion\ProfileList'
    $systemPath = '^' + [regex]::Escape($env:SystemDrive + '\')
    $redirected = foreach ($key in $keys) {
        if (Test-Path -LiteralPath $key) {
            (Get-ItemProperty -LiteralPath $key).PSObject.Properties | Where-Object {
                $value = [Environment]::ExpandEnvironmentVariables([string]$_.Value)
                $_.Name -notlike 'PS*' -and $_.Value -is [string] -and
                    $value -match '^(?:[A-Za-z]:|[\\/]{2}|%)' -and $value -notmatch $systemPath
            }
        }
    }
    if ($redirected) {
        Write-Host 'SKIP: known-folder configuration is not confined to the isolated system drive.'
        exit 77
    }
}

# Inherit the console for operator checkpoints; do not convert the fixture path to shell syntax.
$start = [Diagnostics.ProcessStartInfo]::new($exe)
$start.UseShellExecute = $false
$start.WorkingDirectory = $out
$start.EnvironmentVariables['XUI_REAL_VOLUME_MODE'] = $Mode
$start.EnvironmentVariables['XUI_REAL_VOLUME_ROOT'] = [string]$FixtureRoot
$start.EnvironmentVariables['XUI_REAL_VOLUME_ISOLATED'] = [string][int][bool]$IsolatedAccount
$process = [Diagnostics.Process]::Start($start)
try {
    if (!$process.WaitForExit(180000)) {
        Write-Host 'FAIL: 180-second deadline exceeded (operator checkpoint or blocked OS I/O).'
        exit 124
    }
    exit $process.ExitCode
} finally {
    try {
        if (!$process.HasExited) {
            try { $process.Kill() } catch [InvalidOperationException] { if (!$process.HasExited) { throw } }
            if (!$process.WaitForExit(2000)) { Write-Warning 'Worker termination is pending Windows I/O cancellation.' }
        }
    } finally { $process.Dispose() }
}
