param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [string]$CandidateDir,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$SelectionCost
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$baseline = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$candidate = if ($CandidateDir) { (Resolve-Path -LiteralPath $CandidateDir).Path.Replace('\', '/') }
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
$images = @(@{Sdk=$baseline; Run="$out/baseline"})
if ($candidate) { $images += @{Sdk=$candidate; Run="$out/candidate"} }
$flags = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
    '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0',
    '@config/includes.rsp')
$shim = 'tests/xui/xui_native_cache_alloc_wrap.c'
$object = 'src_xui_accessibility_xui_native_accessibility.c.o'
$test = 'xui_icon_picker_win32_accessibility_test.exe'
New-Item -ItemType Directory -Path $out | Out-Null
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $shimFlags = @(if ($SelectionCost) { '-DXUI_AUDIT_SELECTION_COST' })
    & gcc @flags @shimFlags -c $shim -o "$out/cache-alloc.o"
    if ($LASTEXITCODE -ne 0) { throw 'Diagnostic shim build failed' }
    $sources = @('tests/xui/xui_icon_picker_win32_accessibility_test.c', 'tests/xui/xui_test_proxy.c')
    & gcc @flags @sources "$baseline/xge.lib" -o "$out/$test" -lm -luser32 -lole32 -loleaut32 -luuid
    if ($LASTEXITCODE -ne 0) { throw 'IconPicker test build failed' }
    foreach ($image in $images) {
        $sdk, $run = $image.Sdk, $image.Run
        New-Item -ItemType Directory -Path $run | Out-Null
        $diagnosticFlags = @('-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL', '-DXGE_BUILD_PROFILE=0',
            '-DXGE_ENABLE_HARFBUZZ=1', '-DXUI_NATIVE_CACHE_INTERCEPT', '-include', $shim)
        & gcc @flags @diagnosticFlags -c "$sdk/xui_native_accessibility.c" -o "$run/$object"
        if ($LASTEXITCODE -ne 0) { throw "Diagnostic bridge build failed: $sdk" }
        $rsp = Get-Content -LiteralPath "$sdk/link.rsp" -Raw
        $pattern = '(?m)^"[^"\r\n]*[/\\]' + [regex]::Escape($object) + '"\r?$'
        if ([regex]::Matches($rsp, $pattern).Count -ne 1 -or
            !$rsp.Contains("$sdk/xge.dll") -or !$rsp.Contains("$sdk/xge.lib")) { throw "Unexpected link file: $sdk" }
        $rsp = [regex]::Replace($rsp, $pattern, '"' + "$run/$object" + '"')
        $rsp = $rsp.Replace("$sdk/xge.dll", "$run/xge.dll").Replace("$sdk/xge.lib", "$run/xge.lib")
        $extraLink = if ($SelectionCost) { "`n`"-Wl,--wrap=xuiWidgetGetAccessibleNode`"" } else { '' }
        ($rsp.TrimEnd() + [Environment]::NewLine + '"' + "$out/cache-alloc.o" + '"' + $extraLink) |
            Set-Content -LiteralPath "$run/link.rsp" -Encoding ascii
        & gcc "@$run/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw "Diagnostic link failed: $sdk" }
        Copy-Item -LiteralPath "$out/$test" -Destination $run
        if ($SelectionCost) {
            & "$run/$test" --selection-cost 2>&1 | Tee-Object -FilePath "$run/selection-cost.log"
            $result = $LASTEXITCODE
            if ($run -eq "$out/baseline") {
                if ($result -ne 1 -or !(Select-String -LiteralPath "$run/selection-cost.log" -Quiet -Pattern 'selected_reads <= 8u')) {
                    throw 'Baseline must fail specifically at the selected-node read limit.'
                }
            } elseif ($result -ne 0) { throw "Diagnostic selection candidate failed: $result" }
            continue
        }
        & "$run/$test" --cache-lifetime 2>&1 | Tee-Object -FilePath "$run/cache.log"
        $result = $LASTEXITCODE
        if ($run -eq "$out/baseline") {
            if ($result -ne 1 -or !(Select-String -LiteralPath "$run/cache.log" -Quiet -Pattern 'warmed > 0 && last <= warmed')) {
                throw 'Baseline must fail specifically at the cache growth check.'
            }
        } elseif ($result -ne 0) { throw "Diagnostic candidate failed: $result" }
        & "$run/$test" --focus-dispatch 2>&1 | Tee-Object -FilePath "$run/focus.log"
        $result = $LASTEXITCODE
        if ($run -eq "$out/baseline") {
            if ($result -ne 1 -or !(Select-String -LiteralPath "$run/focus.log" -Quiet -Pattern 'opened == 1 && closed == 1')) {
                throw 'Baseline must fail specifically at the focus dispatch check.'
            }
        } elseif ($result -ne 0) { throw "Diagnostic focus candidate failed: $result" }
    }
} finally {
    Pop-Location
}
exit 0
