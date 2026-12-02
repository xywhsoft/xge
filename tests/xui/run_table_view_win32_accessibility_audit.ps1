param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly,
    [ValidateSet(0, 2)][int]$ExpectedBaselineExit = 2
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$source = 'src/xui/controls/xui_table_view.c'
$object = 'src_xui_controls_xui_table_view.c.o'
$native = 'xui_table_view_win32_accessibility_test'
$names = @($native)
if (-not $BaselineOnly) {
    $names += 'xui_table_view_test', 'xui_table_view_column_visibility_test', 'xui_table_view_win32_test',
              'xui_table_provider_lifetime_test', 'xui_table_grid_test', 'xui_grid_focus_test', 'xui_table_view_pixel_test'
}
$runs = if ($BaselineOnly) { @($baseline) } else { @($baseline, $candidate) }
foreach ($run in $runs) {
    if (Test-Path -LiteralPath $run) { throw "Output already exists: $run" }
}
foreach ($name in 'xge.dll', 'xge.lib', 'link.rsp') {
    if (-not (Test-Path -LiteralPath "$sdk/$name" -PathType Leaf)) { throw "Missing $sdk/$name" }
}
New-Item -ItemType Directory -Path $runs | Out-Null
$baselineFiles = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp"
$baselineFiles | Export-Csv -NoTypeInformation -Path "$out/baseline-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
if ((Get-FileHash -LiteralPath "$baseline/xge.dll").Hash -ne $baselineFiles[0].Hash) { throw 'Baseline DLL copy differs' }

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
           '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    if (-not $BaselineOnly) {
        & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c $source -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw 'TableView object build failed' }

        $seen = @{}
        $rsp = foreach ($line in Get-Content -LiteralPath "$sdk/link.rsp") {
            $argument = $line.Trim('"')
            if ([IO.Path]::GetFileName($argument) -eq $object) {
                $seen['object']++
                '"{0}/{1}"' -f $candidate, $object
            } elseif ($argument -eq "$sdk/xge.dll") {
                $seen['dll']++
                '"{0}/xge.dll"' -f $candidate
            } elseif ($argument -eq "-Wl,--out-implib,$sdk/xge.lib") {
                $seen['lib']++
                '"-Wl,--out-implib,{0}/xge.lib"' -f $candidate
            } else { $line }
        }
        foreach ($entry in 'object', 'dll', 'lib') {
            if ($seen[$entry] -ne 1) { throw "Expected one baseline link entry for $entry" }
        }
        Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
        & gcc "@$candidate/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }
    }

    $failed = $false
    $results = foreach ($name in $names) {
        & gcc @flags "tests/xui/$name.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" `
            -o "$baseline/$name.exe" '-Wl,--no-insert-timestamp' -lm -lws2_32 -liphlpapi -lgdi32 -luser32 `
            -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
        if ($LASTEXITCODE -ne 0) { throw "Test build failed: $name" }
        $hash = (Get-FileHash -LiteralPath "$baseline/$name.exe").Hash
        if (-not $BaselineOnly) {
            Copy-Item -LiteralPath "$baseline/$name.exe" -Destination $candidate
            if ($hash -ne (Get-FileHash -LiteralPath "$candidate/$name.exe").Hash) { throw "Executable differs: $name" }
        }
        Write-Host "$name SHA256=$hash"
        $isPixel = $name -eq 'xui_table_view_pixel_test'
        foreach ($run in $runs) {
            $testArgs = @()
            if ($isPixel) {
                New-Item -ItemType Directory -Path "$run/pixels" | Out-Null
                $testArgs = @('pixels', 'strict')
            }
            Push-Location $run
            try {
                & ".\$name.exe" @testArgs 2>&1 | Tee-Object -FilePath "$run/$name.log" | Out-Host
                $code = $LASTEXITCODE
            } finally { Pop-Location }
            $expected = if ($run -eq $baseline -and $name -eq $native) { $ExpectedBaselineExit } else { 0 }
            Write-Host "$run/$name exit=$code expected=$expected"
            if ($code -ne $expected) { $failed = $true }
            [pscustomobject]@{ Test = $name; Run = Split-Path -Leaf $run; SHA256 = $hash; Exit = $code; Expected = $expected }
        }
        if (-not $BaselineOnly -and $isPixel) {
            foreach ($pixelFile in 'grid.rgba', 'pixels.json') {
                $pixelHash = (Get-FileHash -LiteralPath "$baseline/pixels/$pixelFile").Hash
                if ($pixelHash -ne (Get-FileHash -LiteralPath "$candidate/pixels/$pixelFile").Hash) {
                    throw "Pixel output differs: $pixelFile"
                }
                Write-Host "$pixelFile identical SHA256=$pixelHash"
            }
        }
    }
    $results | Export-Csv -NoTypeInformation -Path "$out/results.csv"
    foreach ($file in $baselineFiles) {
        if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "Baseline changed: $($file.Path)" }
    }
    if ($failed) { exit 1 }
} finally {
    Pop-Location
}
