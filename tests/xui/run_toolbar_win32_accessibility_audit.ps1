param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet(0, 2)][int]$ExpectedBaselineExit = 2
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
$baseline = "$out/baseline"
$candidate = "$out/candidate"
foreach ($path in $baseline, $candidate) {
    if (Test-Path -LiteralPath $path) { throw "Output already exists: $path" }
}
foreach ($name in 'xge.dll', 'xge.lib', 'link.rsp') {
    if (-not (Test-Path -LiteralPath "$sdk/$name" -PathType Leaf)) { throw "Missing $sdk/$name" }
}
New-Item -ItemType Directory -Path $baseline, $candidate | Out-Null
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
           '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
$source = 'src/xui/controls/xui_toolbar.c'
$object = 'src_xui_controls_xui_toolbar.c.o'
$native = 'xui_toolbar_win32_accessibility_test'
$names = @($native, 'xui_toolbar_test', 'xui_toolbar_win32_audit_test', 'xui_toolbar_pixel_test')

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
        -c $source -o "$candidate/$object"
    if ($LASTEXITCODE -ne 0) { throw 'Toolbar object build failed' }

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
        if ($seen[$entry] -ne 1) { throw "Expected exactly one baseline link entry for $entry" }
    }
    Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
    & gcc "@$candidate/link.rsp"
    if ($LASTEXITCODE -ne 0) { throw 'Candidate link failed' }

    $failed = $false
    foreach ($name in $names) {
        & gcc @flags "tests/xui/$name.c" tests/xui/xui_test_proxy.c "$sdk/xge.lib" `
            -o "$baseline/$name.exe" -lm -lws2_32 -liphlpapi -lgdi32 -luser32 -lshell32 -lopengl32 -lole32 -loleaut32 -lwinmm -lavrt
        if ($LASTEXITCODE -ne 0) { throw "Test build failed: $name" }
        Copy-Item -LiteralPath "$baseline/$name.exe" -Destination $candidate
        $hash = (Get-FileHash -LiteralPath "$baseline/$name.exe").Hash
        if ($hash -ne (Get-FileHash -LiteralPath "$candidate/$name.exe").Hash) { throw "Executable differs: $name" }
        Write-Host "$name SHA256=$hash"
        foreach ($run in $baseline, $candidate) {
            Push-Location $run
            try {
                & ".\$name.exe" 2>&1 | Tee-Object -FilePath "$run/$name.log"
                $code = $LASTEXITCODE
            } finally { Pop-Location }
            $expected = if ($run -eq $baseline -and $name -eq $native) { $ExpectedBaselineExit } else { 0 }
            Write-Host "$run/$name exit=$code expected=$expected"
            if ($code -ne $expected) { $failed = $true }
        }
    }
    if ($failed) { exit 1 }
} finally {
    Pop-Location
}
