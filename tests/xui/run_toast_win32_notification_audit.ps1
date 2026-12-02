param(
    [Parameter(Mandatory)][string]$LibraryDir,
    [Parameter(Mandatory)][string]$OutputDir,
    [string]$ReferenceDir,
    [switch]$RequireAnnouncements,
    [switch]$RequireActions,
    [switch]$RequireInputInvoked,
    [switch]$RequireMsgTip
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDir)
if (Test-Path -LiteralPath $out) { throw "Use a new output directory: $out" }
$variants = [ordered]@{}
if ($ReferenceDir) { $variants['baseline'] = (Resolve-Path -LiteralPath $ReferenceDir).Path }
$variants['current'] = (Resolve-Path -LiteralPath $LibraryDir).Path
$compiled = Join-Path $out 'compiled'
New-Item -ItemType Directory -Path $compiled | Out-Null

$exe = 'xui_toast_win32_notification_test.exe'
$inputs = foreach ($name in $variants.Keys) {
    foreach ($file in 'xge.dll', 'xge.lib', 'link.rsp') {
        $path = Join-Path $variants[$name] $file
        if ($file -eq 'link.rsp' -and !(Test-Path -LiteralPath $path)) { continue }
        Get-FileHash -LiteralPath $path
    }
}
$inputs | ForEach-Object { "$($_.Hash)  $($_.Path)" } |
    Set-Content -Encoding ascii -LiteralPath (Join-Path $out 'input-sha256.txt')

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $flags = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-Wno-unused-function', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $lib = Join-Path $variants['current'] 'xge.lib'
    & gcc @flags tests/xui/xui_toast_win32_notification_test.c tests/xui/xui_test_proxy.c $lib `
        -luser32 -lole32 -loleaut32 -luuid -lm '-Wl,--no-insert-timestamp' -o (Join-Path $compiled $exe)
    if ($LASTEXITCODE -ne 0) { throw 'Toast Win32 notification probe compile failed' }
} finally {
    Pop-Location
}

$exeHash = (Get-FileHash -LiteralPath (Join-Path $compiled $exe)).Hash
$result = foreach ($name in $variants.Keys) {
    $dir = Join-Path $out $name
    New-Item -ItemType Directory -Path $dir | Out-Null
    Copy-Item -LiteralPath @((Join-Path $variants[$name] 'xge.dll'), (Join-Path $compiled $exe)) -Destination $dir
    if ((Get-FileHash -LiteralPath (Join-Path $dir $exe)).Hash -ne $exeHash) { throw "Probe copy mismatch: $name" }
    $dllHash = (Get-FileHash -LiteralPath (Join-Path $dir 'xge.dll')).Hash
    $sourceHash = (Get-FileHash -LiteralPath (Join-Path $variants[$name] 'xge.dll')).Hash
    if ($dllHash -ne $sourceHash) { throw "SDK copy mismatch: $name" }
    $mode = @(
        if ($RequireAnnouncements) { '--require-announcements' }
        if ($RequireActions) { '--require-actions' }
        if ($RequireInputInvoked) { '--require-input-invoked' }
        if ($RequireMsgTip) { '--require-msgtip' }
    )
    Push-Location $dir
    try {
        & ".\$exe" @mode 2>&1 | Tee-Object -FilePath 'notification.log' | Out-Host
        [pscustomobject]@{ Variant = $name; ExitCode = $LASTEXITCODE; ProbeSHA256 = $exeHash; DllSHA256 = $dllHash }
    } finally {
        Pop-Location
    }
}
$result | Format-List | Out-String | Tee-Object -FilePath (Join-Path $out 'results.txt')
foreach ($file in $inputs) {
    if ((Get-FileHash -LiteralPath $file.Path).Hash -ne $file.Hash) { throw "SDK input changed during execution: $($file.Path)" }
}
if ($result | Where-Object { $_.ExitCode -notin 0, 1 }) { throw 'Toast Win32 probe failed to complete; see notification.log' }
if ($result | Where-Object { $_.Variant -eq 'current' -and $_.ExitCode -ne 0 }) {
    throw 'Current DLL failed the requested Toast contract; see notification.log'
}
