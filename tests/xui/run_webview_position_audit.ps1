param(
    [Parameter(Mandatory)] [string]$ReleaseSdk,
    [string]$Baseline = 'HEAD',
    [string]$WebView2Sdk = $env:WEBVIEW2_SDK_DIR,
    [string]$Out = (Join-Path ([IO.Path]::GetTempPath()) ('xge-webview-position-' + [guid]::NewGuid().ToString('N'))),
    [switch]$RequireRegression,
    [switch]$RequireBoundaryRegression,
    [switch]$RequireHostVisibilityRegression,
    [switch]$RequireBetweenUpdatesRegression,
    [switch]$RealCapture,
    [switch]$RequireMinimizeRestoreRegression,
    [switch]$RealAccessibility
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if ($RequireMinimizeRestoreRegression -and !$RealCapture) { throw 'Minimize/restore regression requires -RealCapture.' }
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$ReleaseSdk = (Resolve-Path -LiteralPath $ReleaseSdk).Path
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
if (Test-Path -LiteralPath $Out) { throw "Output already exists: $Out" }
if ($Out.Replace('\', '/').StartsWith($ReleaseSdk.Replace('\', '/').TrimEnd('/') + '/',
        [StringComparison]::OrdinalIgnoreCase)) { throw 'Output must be outside the release SDK' }
if (!$WebView2Sdk) { $WebView2Sdk = Join-Path $root 'artifacts/xui-webview-probe/sdk' }
$nativeSdk = (Resolve-Path -LiteralPath (Join-Path $WebView2Sdk 'build/native')).Path
$compiler = if ($env:CC) { $env:CC } else { 'gcc' }

function Invoke-Native([string]$File, [string[]]$Arguments) {
    & $File @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$File failed ($LASTEXITCODE)" }
}

function Invoke-Probe([string]$Executable, [string[]]$Arguments, [int[]]$Allowed, [string]$Log) {
    Write-Host "> $Executable $Arguments"
    Push-Location (Split-Path -Parent $Executable)
    try {
        & $Executable @Arguments 2>&1 | Tee-Object -FilePath $Log
        if ($LASTEXITCODE -notin $Allowed) { throw "$Executable failed ($LASTEXITCODE); see $Log" }
    } finally {
        Pop-Location
    }
}

$previousTemp = $env:TEMP
$previousTmp = $env:TMP
$previousTmpDir = $env:TMPDIR
$previousBrowserArgs = $env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS
$previousProfile = $env:WEBVIEW2_USER_DATA_FOLDER
Push-Location $root
try {
    $base = "$Out/baseline-source"
    New-Item -ItemType Directory -Path $Out, $base, "$Out/tmp" | Out-Null
    $env:TEMP = "$Out/tmp"
    $env:TMP = "$Out/tmp"
    $env:TMPDIR = "$Out/tmp"
    Write-Host "Release DLL SHA256: $((Get-FileHash -LiteralPath "$ReleaseSdk/xge.dll").Hash)"
    $source = 'src/xui/document/xui_webview.c'
    $revision = Invoke-Native git @('rev-parse', '--verify', "$Baseline^{commit}")
    Write-Host "Baseline source: $revision"
    Invoke-Native git @('archive', '--format=tar', "--output=$Out/baseline.tar", $revision,
        $source, 'include/xui.h', 'src/xui/core/xui_internal.h')
    Invoke-Native tar @('-xf', "$Out/baseline.tar", '-C', $base)
    $link = Get-Content -LiteralPath "$ReleaseSdk/link.rsp"
    if (@($link | Where-Object { $_ -match 'src_xui_document_xui_webview\.c\.o"$' }).Count -ne 1) {
        throw 'Release link response does not contain exactly one standalone WebView widget object.'
    }
    if ($link -like '*WebView2Loader.dll.lib"') { throw 'Expected the default non-WebView2 release SDK.' }
    $flags = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DXGE_DLL', '-DXUI_DLL',
        "-I$base/include", "-I$base/src/xui/core", '@config/includes.rsp')
    $nativeFlags = $flags + @('-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DXUI_ENABLE_WEBVIEW2',
        '-DXUI_WEBVIEW_TEST_EXPORTS', '-Wno-unused-function', '-isystem', "$nativeSdk/include")
    foreach ($variant in @('before', 'after')) {
        $dir = "$Out/$variant"
        New-Item -ItemType Directory -Path $dir | Out-Null
        $input = if ($variant -eq 'before') { "$base/$source" } else { $source }
        Invoke-Native $compiler ($nativeFlags + @('-c', $input, '-o', "$dir/webview.o"))
        $relink = foreach ($line in $link) {
            if ($line -match 'src_xui_document_xui_webview\.c\.o"$') { '"' + "$dir/webview.o" + '"' }
            elseif ($line -like '"-Wl,--out-implib,*') { '"-Wl,--out-implib,' + "$dir/xge.lib" + '"' }
            elseif ($line -like '*xge.dll"') { '"' + "$dir/xge.dll" + '"' }
            else { $line }
        }
        $relink + ('"' + "$nativeSdk/x64/WebView2Loader.dll.lib" + '"') |
            ForEach-Object { $_.Replace('\', '/') } | Set-Content -LiteralPath "$dir/link.rsp" -Encoding ascii
        Invoke-Native $compiler @("@$dir/link.rsp")
    }

    Invoke-Native $compiler @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-shared',
        '-isystem', "$nativeSdk/include", '-o', "$Out/WebView2Loader.dll",
        'tests/xui/xui_webview_fake_loader.c', '-lole32', '-luser32')
    Invoke-Native $compiler ($flags + @('-o', "$Out/webview-audit.exe", 'tests/xui/xui_webview_interaction_audit_test.c',
        "$ReleaseSdk/xge.lib", '-luser32'))
    Write-Host "Fake test EXE SHA256: $((Get-FileHash -LiteralPath "$Out/webview-audit.exe").Hash)"
    Write-Host "Fake loader SHA256: $((Get-FileHash -LiteralPath "$Out/WebView2Loader.dll").Hash)"
    foreach ($variant in @('before', 'after')) {
        $dir = "$Out/$variant"
        Copy-Item -LiteralPath "$Out/webview-audit.exe", "$Out/WebView2Loader.dll" -Destination $dir
        $allowed = if ($variant -eq 'after') { @(0) } elseif ($RequireRegression) { @(1) } else { @(0, 1) }
        Invoke-Probe "$dir/webview-audit.exe" @('position') $allowed "$dir/position.log"
        Invoke-Probe "$dir/webview-audit.exe" @('native') @(0) "$dir/native.log"
        $allowed = if ($variant -eq 'after') { @(0) } elseif ($RequireBoundaryRegression) { @(1) } else { @(0, 1) }
        Invoke-Probe "$dir/webview-audit.exe" @('boundary') $allowed "$dir/boundary.log"
        $allowed = if ($variant -eq 'after') { @(0) } elseif ($RequireHostVisibilityRegression) { @(1) } else { @(0, 1) }
        Invoke-Probe "$dir/webview-audit.exe" @('host-visibility') $allowed "$dir/host-visibility.log"
        $allowed = if ($variant -eq 'after') { @(0) } else { @(0, 1) }
        Invoke-Probe "$dir/webview-audit.exe" @('host-minimize') $allowed "$dir/host-minimize.log"
        $allowed = if ($variant -eq 'after') { @(0) } elseif ($RequireBetweenUpdatesRegression) { @(1) } else { @(0, 1) }
        Invoke-Probe "$dir/webview-audit.exe" @('host-between-updates') $allowed "$dir/host-between-updates.log"
        Invoke-Probe "$dir/webview-audit.exe" @('host-parent-destroy') @(0) "$dir/host-parent-destroy.log"
    }
    New-Item -ItemType Directory -Path "$Out/release" | Out-Null
    Copy-Item -LiteralPath "$Out/webview-audit.exe", "$ReleaseSdk/xge.dll" -Destination "$Out/release"
    Invoke-Probe "$Out/release/webview-audit.exe" @('disabled') @(0) "$Out/release/disabled.log"

    if ($RealCapture -or $RealAccessibility) {
        $env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = '--disable-background-networking --no-proxy-server --host-resolver-rules="MAP * ~NOTFOUND"'
        if ($RealCapture) {
            Invoke-Native $compiler ($flags + @('-DXUI_WEBVIEW_TEST_EXPORTS', '-o', "$Out/webview-capture.exe",
                'tests/xui/xui_webview_capture_test.c', "$Out/after/xge.lib", '-luser32'))
            Write-Host "Real capture EXE SHA256: $((Get-FileHash -LiteralPath "$Out/webview-capture.exe").Hash)"
        }
        if ($RealAccessibility) {
            Invoke-Native $compiler ($flags + @('-o', "$Out/webview-uia.exe",
                'tests/xui/xui_webview_win32_accessibility_test.c', "$ReleaseSdk/xge.lib",
                '-lole32', '-loleaut32', '-lcomctl32', '-luser32'))
            Write-Host "Real UIA EXE SHA256: $((Get-FileHash -LiteralPath "$Out/webview-uia.exe").Hash)"
        }
        foreach ($variant in @('before', 'after')) {
            $dir = "$Out/$variant-real"
            New-Item -ItemType Directory -Path $dir | Out-Null
            Copy-Item -LiteralPath "$Out/$variant/xge.dll",
                "$nativeSdk/x64/WebView2Loader.dll" -Destination $dir
            if ($RealCapture) {
                Copy-Item -LiteralPath "$Out/webview-capture.exe" -Destination $dir
                $env:WEBVIEW2_USER_DATA_FOLDER = "$dir/profile".Replace('/', '\')
                Invoke-Probe "$dir/webview-capture.exe" @() @(0) "$dir/capture.log"
                $allowed = if ($variant -eq 'after') { @(0) } elseif ($RequireBetweenUpdatesRegression) { @(1) } else { @(0, 1) }
                $env:WEBVIEW2_USER_DATA_FOLDER = "$dir/profile-between-updates".Replace('/', '\')
                Invoke-Probe "$dir/webview-capture.exe" @('--host-between-updates') $allowed "$dir/host-between-updates.log"
                $allowed = if ($variant -eq 'after') { @(0) } elseif ($RequireMinimizeRestoreRegression) { @(1) } else { @(0, 1) }
                $env:WEBVIEW2_USER_DATA_FOLDER = "$dir/profile-minimize-restore".Replace('/', '\')
                Invoke-Probe "$dir/webview-capture.exe" @('--host-minimize-restore') $allowed "$dir/host-minimize-restore.log"
            }
            if ($RealAccessibility) {
                Copy-Item -LiteralPath "$Out/webview-uia.exe" -Destination $dir
                $env:WEBVIEW2_USER_DATA_FOLDER = "$dir/profile-uia".Replace('/', '\')
                Invoke-Probe "$dir/webview-uia.exe" @() @(0) "$dir/accessibility.log"
            }
        }
    }
} finally {
    $env:TEMP = $previousTemp
    $env:TMP = $previousTmp
    $env:TMPDIR = $previousTmpDir
    $env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = $previousBrowserArgs
    $env:WEBVIEW2_USER_DATA_FOLDER = $previousProfile
    Pop-Location
}
