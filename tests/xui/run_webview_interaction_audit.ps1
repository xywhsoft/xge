param(
    [string]$Baseline = '056e30ba',
    [string]$Sdk = $env:WEBVIEW2_SDK_DIR,
    [switch]$RealCapture
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
Push-Location $root
$previousSdk = $env:WEBVIEW2_SDK_DIR
$previousBackend = $env:XUI_ENABLE_WEBVIEW2
$previousExports = $env:XUI_WEBVIEW_TEST_EXPORTS

function Invoke-Native([string]$File, [string[]]$Arguments) {
    & $File @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$File failed ($LASTEXITCODE)" }
}

try {
    if (!$Sdk) { $Sdk = 'artifacts/xui-webview-probe/sdk' }
    $env:WEBVIEW2_SDK_DIR = (Resolve-Path $Sdk).Path
    $env:XUI_ENABLE_WEBVIEW2 = '1'
    $env:XUI_WEBVIEW_TEST_EXPORTS = '1'
    $baselineHash = Invoke-Native git @('rev-parse', '--verify', "$Baseline^{commit}")
    $out = 'build/webview-audit-' + $baselineHash.Substring(0, 8)
    $baseSource = "$out/baseline-source"
    $new = "$out/new"
    $source = 'src/xui/document/xui_webview.c'
    $compiler = if ($env:CC) { $env:CC } else { 'gcc' }

    # Both linkage variants reuse the exact same non-WebView objects. Disabling
    # HarfBuzz keeps this run out of the builder's global build/shared cache.
    Invoke-Native python @('tools/build/build.py', 'default', $new, '--define', 'XGE_ENABLE_HARFBUZZ=0')
    $report = Get-Content "$new/build-report.json" -Raw | ConvertFrom-Json
    New-Item -Force -ItemType Directory $baseSource | Out-Null
    Invoke-Native git @('archive', '--format=tar', "--output=$out/baseline.tar", $baselineHash, $source)
    Invoke-Native tar @('-xf', "$out/baseline.tar", '-C', $baseSource)
    $link = Get-Content "$new/link.rsp"
    $nativeFlags = @($report.flags)
    $disabledFlags = @($nativeFlags | Where-Object { $_ -notin @('-DXUI_ENABLE_WEBVIEW2', '-DXUI_WEBVIEW_TEST_EXPORTS') })

    foreach ($variant in @('native-old', 'native-new', 'disabled-old', 'disabled-new', 'disabled-api')) {
        $variantPath = "$out/$variant"
        New-Item -Force -ItemType Directory $variantPath | Out-Null
        if ($variant -eq 'native-new') {
            Copy-Item "$new/xge.dll" $variantPath -Force
            continue
        }
        $backend = $variant.StartsWith('native-')
        $flags = if ($backend) { $nativeFlags } else { $disabledFlags }
        if ($variant -eq 'disabled-api') { $flags += '-DXUI_WEBVIEW_TEST_EXPORTS' }
        $input = if ($variant.EndsWith('-old')) { "$baseSource/$source" } else { $source }
        $object = "$variantPath/webview.o"
        Invoke-Native $compiler ($flags + @('-c', $input, '-o', $object))
        $relink = foreach ($line in $link) {
            if ($line -like '*src_xui_document_xui_webview.c.o"') { '"' + $object + '"' }
            elseif ($line -like '*--out-implib,*') { '"-Wl,--out-implib,' + $variantPath + '/xge.lib"' }
            elseif ($line -like '*xge.dll"') { '"' + $variantPath + '/xge.dll"' }
            elseif ($line -notlike '*WebView2Loader.dll.lib"' -or $backend) { $line }
        }
        $relink | Set-Content "$variantPath/relink.rsp" -Encoding ascii
        Invoke-Native $compiler @("@$variantPath/relink.rsp")
    }

    Invoke-Native $compiler @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-shared',
        '-isystem', "$env:WEBVIEW2_SDK_DIR/build/native/include", '-o', "$out/WebView2Loader.dll",
        'tests/xui/xui_webview_fake_loader.c', '-lole32', '-luser32')
    Invoke-Native $compiler @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DXGE_DLL', '-DXUI_DLL',
        '@config/includes.rsp', '-o', "$out/webview-audit.exe", 'tests/xui/xui_webview_interaction_audit_test.c',
        "$new/xge.lib", '-luser32')
    Write-Host "One test EXE SHA256: $((Get-FileHash "$out/webview-audit.exe").Hash)"
    foreach ($variant in @('disabled-old', 'disabled-new', 'native-old', 'native-new')) {
        $variantPath = "$out/$variant"
        Copy-Item "$out/webview-audit.exe" $variantPath -Force
        $mode = 'disabled'
        if ($variant.StartsWith('native-')) {
            Copy-Item "$out/WebView2Loader.dll" $variantPath -Force
            $mode = 'native'
        }
        Write-Host "=== $variant ==="
        & "$variantPath/webview-audit.exe" $mode
        $expected = if ($variant.EndsWith('-old')) { 1 } else { 0 }
        if ($LASTEXITCODE -ne $expected) { throw "$variant exited $LASTEXITCODE; expected $expected" }
    }
    $disabled = "$out/disabled-api"
    $test = "$disabled/xui_webview_disabled_test.exe"
    Invoke-Native $compiler @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DXGE_DLL', '-DXUI_DLL',
        '-DXUI_WEBVIEW_TEST_EXPORTS', '@config/includes.rsp', '-o', $test, 'tests/xui/xui_webview_disabled_test.c',
        "$disabled/xge.lib", '-lole32', '-luuid', '-lgdi32', '-luser32')
    Invoke-Native $test @()
    if ($RealCapture) {
        $test = "$new/xui_webview_capture_test.exe"
        Invoke-Native $compiler @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DXGE_DLL', '-DXUI_DLL',
            '-DXUI_WEBVIEW_TEST_EXPORTS', '@config/includes.rsp', '-o', $test, 'tests/xui/xui_webview_capture_test.c',
            "$new/xge.lib", '-lole32', '-luuid', '-lgdi32', '-luser32', '-lwindowscodecs')
        Invoke-Native $test @()
    }
} finally {
    $env:WEBVIEW2_SDK_DIR = $previousSdk
    $env:XUI_ENABLE_WEBVIEW2 = $previousBackend
    $env:XUI_WEBVIEW_TEST_EXPORTS = $previousExports
    Pop-Location
}
