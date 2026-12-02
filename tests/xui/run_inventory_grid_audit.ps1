param(
    [Parameter(Mandatory = $true)][string]$BaselineDllDir,
    [Parameter(Mandatory = $true)][string]$FixedDllDir,
    [ValidateSet('original', 'round19', 'round67')][string]$Profile = 'original',
    [string]$OutputRoot = [System.IO.Path]::GetTempPath()
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$baseline = (Resolve-Path -LiteralPath $BaselineDllDir).Path
$fixed = (Resolve-Path -LiteralPath $FixedDllDir).Path
$originalRegressions = [ordered]@{
    drop = 'drop uses release position and rejects outside, gap, disabled and source slots'
    keyboard = 'page down reaches the last enabled slot'
    clip = 'partial slots use and restore the content clip at each DPI'
    range = 'trailing row has no slot in the visible column'
    a11y = 'focusing the current slot brings it back onscreen'
    ancestor = 'accessible bounds honor ancestor clipping'
    split = "split rejects recursive commit and keeps the callback's replacement"
}
$regressions = $originalRegressions
$cases = @('existing') + @($originalRegressions.Keys)
if ($Profile -in 'round19', 'round67') {
    $regressions = [ordered]@{
        'fractional-hit' = 'fractional hit uses the half-open slot rectangle on both axes'
        'queued-capture' = 'a queued release cannot commit after capture transfers'
        'select-capture' = 'capture transfer in a callback clears the gesture without undoing selection'
        'drag-capture' = 'capture transfer in a callback clears the gesture without undoing selection'
        'unfocusable-metadata' = 'non-focusable inventory exposes selection but not focus'
        'unfocusable-selection' = 'accessible selection reveals the slot without forcing keyboard focus'
    }
    $cases += @($regressions.Keys) + @('native-pixels')
}
if ($Profile -eq 'round67') { $regressions = [ordered]@{} }

$outputParent = (Resolve-Path -LiteralPath $OutputRoot).Path
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $out = (New-Item -ItemType Directory -Path (Join-Path $outputParent ('inventory-grid-run-' + [guid]::NewGuid().ToString('N')))).FullName
    $exeName = 'xui_inventory_grid_test.exe'
    $exe = Join-Path $out $exeName
    Write-Host "InventoryGrid audit logs: $out"
    $flags = @('-O2', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-unused-function',
        '-Wno-cast-function-type', '-DXGE_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $libs = @((Join-Path $baseline 'xge.lib'), '-lm', '-lws2_32', '-liphlpapi', '-lgdi32',
        '-luser32', '-lshell32', '-lopengl32', '-lole32', '-loleaut32', '-lwinmm', '-lavrt')
    & gcc @flags -o $exe tests/xui/xui_inventory_grid_test.c tests/xui/xui_test_proxy.c @libs
    if ($LASTEXITCODE -ne 0) { throw "InventoryGrid test compile failed ($LASTEXITCODE)" }
    Write-Host "Test EXE SHA256: $((Get-FileHash -LiteralPath $exe).Hash)"
    $focusExe = $null
    if ($Profile -eq 'round67') {
        $focusExe = Join-Path $out 'xui_inventory_grid_round67_slot_focus_test.exe'
        & gcc @flags -Werror -o $focusExe tests/xui/xui_inventory_grid_round67_slot_focus_test.c tests/xui/xui_test_proxy.c @libs
        if ($LASTEXITCODE -ne 0) { throw "InventoryGrid slot-focus compile failed ($LASTEXITCODE)" }
        Write-Host "Slot-focus EXE SHA256: $((Get-FileHash -LiteralPath $focusExe).Hash)"
    }

    $failures = @()
    foreach ($variant in @('baseline', 'fixed')) {
        $runDir = Join-Path $out $variant
        New-Item -ItemType Directory -Path (Join-Path $runDir 'build') | Out-Null
        $dll = Join-Path $(if ($variant -eq 'baseline') { $baseline } else { $fixed }) 'xge.dll'
        Copy-Item -LiteralPath $exe, $dll -Destination $runDir
        if ($focusExe) { Copy-Item -LiteralPath $focusExe -Destination $runDir }
        Write-Host "[$variant] DLL SHA256: $((Get-FileHash -LiteralPath $dll).Hash)"
        Push-Location $runDir
        try {
            foreach ($case in $cases) {
                $log = Join-Path $runDir "$case.log"
                & (Join-Path $runDir $exeName) $case 2>&1 | Tee-Object -FilePath $log
                $status = $LASTEXITCODE
                $expected = $variant -eq 'baseline' -and $regressions.Contains($case)
                $matched = $status -eq 1 -and $expected -and
                    (Get-Content -LiteralPath $log | Select-Object -Last 1) -eq "xui_inventory_grid_test failed: $($regressions[$case])"
                Write-Host "[$variant] $case exit=$status"
                if (($expected -and !$matched) -or (!$expected -and $status -ne 0)) {
                    $failures += "$variant $case ($status)"
                }
            }
            if ($focusExe) {
                & (Join-Path $runDir (Split-Path -Leaf $focusExe)) 2>&1 | Tee-Object -FilePath 'slot-focus.log'
                $status = $LASTEXITCODE
                $expected = if ($variant -eq 'baseline') { 1 } else { 0 }
                if ($status -ne $expected) { $failures += "$variant slot focus ($status)" }
            }
        } finally { Pop-Location }
    }
    if ($failures.Count -ne 0) { throw ($failures -join '; ') }
} finally { Pop-Location }
