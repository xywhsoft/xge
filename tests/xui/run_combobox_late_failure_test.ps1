param(
    [Parameter(Mandatory = $true)][string]$BaselineDllDir,
    [Parameter(Mandatory = $true)][string]$OutputDir
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$baseline = (Resolve-Path -LiteralPath $BaselineDllDir).Path.Replace('\', '/')
$out = (New-Item -ItemType Directory -Force -Path $OutputDir).FullName.Replace('\', '/')
if ($out -eq $baseline) { throw 'Use separate baseline and output directories.' }

function Invoke-Gcc([string[]]$arguments) {
    & gcc @arguments
    if ($LASTEXITCODE -ne 0) { throw "gcc failed ($LASTEXITCODE)." }
}

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $flags = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL',
        '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $test = 'xui_combobox_late_failure_test'
    $source = "tests/xui/$test.c"
    $fixture = "$out/$test.exe"
    $hooks = "$out/$test.o"
    $combo = 'src_xui_controls_xui_combobox.c.o'
    $candidate = "$out/$combo"
    $rsp = Get-Content -LiteralPath "$baseline/link.rsp"
    if (@($rsp -match '/src_xui_controls_xui_combobox\.c\.o"$').Count -ne 1) {
        throw 'Expected exactly one baseline ComboBox object in link.rsp.'
    }
    Invoke-Gcc ($flags + @('-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL',
        '-c', 'src/xui/controls/xui_combobox.c', '-o', $candidate))
    Invoke-Gcc ($flags + @('-DXUI_COMBOBOX_TEST_INJECT', '-c', $source, '-o', $hooks))

    $baselineFailures = @('editor', 'editor-layout', 'selected', 'focus-enter', 'focus-leave')
    $failed = @()
    foreach ($variant in 'candidate', 'baseline-injected', 'candidate-injected') {
        $run = (New-Item -ItemType Directory -Force -Path "$out/$variant").FullName.Replace('\', '/')
        $lines = $rsp | ForEach-Object {
            if ($_ -match '/xge\.dll"$') { '"' + "$run/xge.dll" + '"' }
            elseif ($_ -match '^"-Wl,--out-implib,') { '"' + "-Wl,--out-implib,$run/xge.lib" + '"' }
            elseif ($variant -ne 'baseline-injected' -and $_ -match '/src_xui_controls_xui_combobox\.c\.o"$') {
                '"' + $candidate + '"'
            } else { $_ }
        }
        if ($variant -ne 'candidate') {
            $lines += ('"' + $hooks + '"'), '-Wl,--wrap=xuiInternalTextBufferReserve',
                '-Wl,--wrap=xuiMenuSetItems', '-Wl,--wrap=xrtStrDup', '-Wl,--wrap=xuiWidgetInvalidate',
                '-Wl,--wrap=xuiInputSetText', '-Wl,--wrap=xuiInternalNativeAccessibilityTrackDualValue'
        }
        Set-Content -LiteralPath "$run/link.rsp" -Value $lines -Encoding ascii
        Invoke-Gcc @("@$run/link.rsp")
        if ($variant -eq 'candidate') { continue }
        if ($variant -eq 'baseline-injected') {
            Invoke-Gcc ($flags + @('-o', $fixture, $source, 'tests/xui/xui_test_proxy.c', "$run/xge.lib", '-lm'))
        }
        Copy-Item -LiteralPath $fixture -Destination "$run/$test.exe" -Force
        if ((Get-FileHash -LiteralPath $fixture).Hash -ne (Get-FileHash -LiteralPath "$run/$test.exe").Hash) {
            throw "Fixture copy differs: $variant"
        }
        foreach ($case in 'editor', 'editor-layout', 'menu', 'menu-layout', 'enabled', 'selected',
            'focus-enter', 'focus-leave', 'focus-editor', 'mode-popup', 'protected') {
            & "$run/$test.exe" $case 2>&1 | Tee-Object -FilePath "$run/$case.log"
            $status = $LASTEXITCODE
            $expected = if ($variant -eq 'baseline-injected' -and $case -in $baselineFailures) { 1 } else { 0 }
            Write-Host "$variant ${case}: exit $status (expected $expected)"
            if ($status -ne $expected) { $failed += "$variant $case ($status, expected $expected)" }
        }
    }
    if ($failed.Count -ne 0) { throw ($failed -join '; ') }
} finally { Pop-Location }
