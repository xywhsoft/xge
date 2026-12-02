param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$CandidateDir,
    [switch]$BaselineHasGrid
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
$sources = @('src/xui/core/xui_icon_picker.c', 'src/xui/accessibility/xui_native_accessibility.c')
$objects = @($sources | ForEach-Object { $_.Replace('/', '_') + '.o' })
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    if ($CandidateDir) {
        $candidateSdk = (Resolve-Path -LiteralPath $CandidateDir).Path
        Copy-Item -LiteralPath (Join-Path $candidateSdk 'xge.dll') -Destination $candidate
    } else {
        for ($i = 0; $i -lt $sources.Count; $i++) {
            & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
                -c $sources[$i] -o "$candidate/$($objects[$i])"
            if ($LASTEXITCODE -ne 0) { throw "Object build failed: $($sources[$i])" }
        }
        $seen = @{}
        $rsp = foreach ($line in Get-Content -LiteralPath "$sdk/link.rsp") {
            $leaf = [IO.Path]::GetFileName($line.Trim('"'))
            if ($leaf -in $objects) {
                $seen[$leaf]++
                '"{0}/{1}"' -f $candidate, $leaf
            } elseif ($line -eq ('"{0}/xge.dll"' -f $sdk)) {
                $seen['dll']++
                '"{0}/xge.dll"' -f $candidate
            } elseif ($line -eq ('"-Wl,--out-implib,{0}/xge.lib"' -f $sdk)) {
                $seen['lib']++
                '"-Wl,--out-implib,{0}/xge.lib"' -f $candidate
            } else { $line }
        }
        foreach ($entry in ($objects + @('dll', 'lib'))) {
            if ($seen[$entry] -ne 1) { throw "Expected exactly one baseline link entry for $entry" }
        }
        Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
        & gcc "@$candidate/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }
    }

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
            if (!$BaselineHasGrid -and $run -eq $baseline -and $name -eq $native) {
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
