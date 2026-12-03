param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateSet(0, 2, 8, 10, 16)][int]$ExpectedBaselineExit = 8,
    [switch]$ItemState
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if ($ItemState -and !$PSBoundParameters.ContainsKey('ExpectedBaselineExit')) { $ExpectedBaselineExit = 16 }
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if ($out.StartsWith("$sdk/", [StringComparison]::OrdinalIgnoreCase)) { throw 'Output must be outside the SDK' }
$baseline = "$out/baseline"
$candidate = "$out/candidate"
foreach ($path in $baseline, $candidate) {
    if (Test-Path -LiteralPath $path) { throw "Output already exists: $path" }
}
foreach ($name in 'xge.dll', 'xge.lib', 'link.rsp') {
    if (-not (Test-Path -LiteralPath "$sdk/$name" -PathType Leaf)) { throw "Missing $sdk/$name" }
}
New-Item -ItemType Directory -Path $baseline, $candidate, "$out/tmp" | Out-Null
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
$savedTemp = @($env:TMP, $env:TEMP, $env:TMPDIR)
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"

$flags = @('-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
           '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
$sources = @('src/xui/controls/xui_menu.c', 'src/xui/accessibility/xui_native_accessibility.c')
$native = 'xui_menu_win32_accessibility_test'
$interaction = 'xui_menu_interaction_audit_test'
$names = @($native, 'xui_menu_test', $interaction, 'xui_menu_default_font_test', 'xui_menubar_test')

Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $objects = @{}
    foreach ($source in $sources) {
        $object = $source.Replace('/', '_') + '.o'
        $objects[$object] = "$candidate/$object"
        & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c $source -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw "Object build failed: $source" }
    }

    $seen = @{}
    $rsp = foreach ($line in Get-Content -LiteralPath "$sdk/link.rsp") {
        $argument = $line.Trim('"')
        $object = [IO.Path]::GetFileName($argument)
        if ($objects.ContainsKey($object)) {
            $seen[$object]++
            '"{0}"' -f $objects[$object]
        } elseif ($argument -eq "$sdk/xge.dll") {
            $seen['dll']++
            '"{0}/xge.dll"' -f $candidate
        } elseif ($argument -eq "-Wl,--out-implib,$sdk/xge.lib") {
            $seen['lib']++
            '"-Wl,--out-implib,{0}/xge.lib"' -f $candidate
        } else { $line }
    }
    foreach ($entry in @($objects.Keys) + @('dll', 'lib')) {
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
        $modes = if ($name -eq $native -and $ItemState) { 'item-state' } elseif ($name -eq $interaction) {
            'default', 'win32'
        } else { 'default' }
        foreach ($run in $baseline, $candidate) {
            Push-Location $run
            try {
                foreach ($mode in $modes) {
                    $testArgs = @()
                    if ($mode -ne 'default') { $testArgs = @("--$mode") }
                    $log = if ($mode -ne 'default') { "$name-$mode.log" } else { "$name.log" }
                    & ".\$name.exe" @testArgs 2>&1 | Tee-Object -FilePath $log
                    $code = $LASTEXITCODE
                    $expected = if ($run -eq $baseline -and $name -eq $native) { $ExpectedBaselineExit } else { 0 }
                    Write-Host "$run/$name ($mode) exit=$code expected=$expected"
                    if ($code -ne $expected) { $failed = $true }
                }
            } finally { Pop-Location }
        }
    }
    if ($failed) { exit 1 }
} finally {
    Pop-Location
    $env:TMP, $env:TEMP, $env:TMPDIR = $savedTemp
}
