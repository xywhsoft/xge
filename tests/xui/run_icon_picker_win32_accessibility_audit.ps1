param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
foreach ($name in 'xge.dll', 'xge.lib', 'link.rsp') {
    if (-not (Test-Path -LiteralPath "$sdk/$name" -PathType Leaf)) { throw "Missing $sdk/$name" }
}
$baseline = "$out/baseline"
$candidate = "$out/candidate"
New-Item -ItemType Directory -Path $baseline, $candidate | Out-Null
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
           '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
$object = 'src_xui_core_xui_icon_picker.c.o'
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
        -c src/xui/core/xui_icon_picker.c -o "$candidate/$object"
    if ($LASTEXITCODE -ne 0) { throw 'IconPicker object build failed' }

    $rsp = Get-Content -LiteralPath "$sdk/link.rsp"
    $replaced = 0
    $rsp = foreach ($line in $rsp) {
        if ($line -match ('[/\\]' + [regex]::Escape($object) + '"$')) {
            '"{0}/{1}"' -f $candidate, $object
            ++$replaced
        } elseif ($line -eq ('"{0}/xge.dll"' -f $sdk)) {
            '"{0}/xge.dll"' -f $candidate
            ++$replaced
        } elseif ($line -eq ('"-Wl,--out-implib,{0}/xge.lib"' -f $sdk)) {
            '"-Wl,--out-implib,{0}/xge.lib"' -f $candidate
            ++$replaced
        } else { $line }
    }
    if ($replaced -ne 3) { throw "Unexpected baseline response file layout; matched $replaced of 3 expected lines" }
    Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
    & gcc "@$candidate/link.rsp"
    if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }

    $native = 'xui_icon_picker_win32_accessibility_test'
    $names = @($native, 'xui_icon_picker_audit_test', 'xui_icon_picker_test',
        'xui_icon_picker_format_lifetime_test', 'xui_icon_picker_owned_formatter_test',
        'xui_picker_grid_default_font_test')
    $failed = $false
    foreach ($name in $names) {
        & gcc @flags -DXRT_EXCLUDE_MEMORY_DEBUG "tests/xui/$name.c" tests/xui/xui_test_proxy.c `
            "$sdk/xge.lib" -o "$baseline/$name.exe" -lm -luser32 -lole32 -loleaut32
        if ($LASTEXITCODE -ne 0) { throw "Test build failed: $name" }
        Copy-Item -LiteralPath "$baseline/$name.exe" -Destination $candidate
        foreach ($run in $baseline, $candidate) {
            & "$run/$name.exe" 2>&1 | Tee-Object -FilePath "$run/$name.log"
            $code = $LASTEXITCODE
            Write-Host "$run/$name exit=$code"
            if ($run -eq $baseline -and $name -eq $native) {
                if ($code -ne 1 -or -not (Select-String -LiteralPath "$run/$name.log" -Quiet -Pattern ': grid != NULL$')) {
                    $failed = $true
                }
            } elseif ($code -ne 0) { $failed = $true }
        }
    }
    if ($failed) { exit 1 }
} finally {
    Pop-Location
}
