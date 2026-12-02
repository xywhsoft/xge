param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [switch]$BaselineOnly,
    [switch]$DocumentDemo
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Output already exists: $out" }
if ($out.StartsWith("$sdk/", [StringComparison]::OrdinalIgnoreCase)) { throw 'Output must be outside the SDK' }
$baseline = "$out/baseline"
$candidate = "$out/candidate"
$runs = if ($BaselineOnly) { @($baseline) } else { @($baseline, $candidate) }
$source = 'src/xui/controls/xui_find.c'
$object = 'src_xui_controls_xui_find.c.o'
$tests = @(
    @{ Name = 'xui_find_anchors_test'; BaselineCanFail = $true },
    @{ Name = 'xui_find_test'; Flags = @('-DXUI_FIND_TEST_DLL') },
    @{ Name = 'xui_code_edit_win32_find_wrap_test'; Proxy = $true; BaselineCanFail = $true },
    @{ Name = 'xui_code_find_session_test'; Proxy = $true },
    @{ Name = 'xui_find_default_font_test'; Proxy = $true },
    @{ Name = 'xui_document_find_default_font_test'; Proxy = $true },
    @{ Name = 'xui_text_edit_find_layout_test'; Proxy = $true }
)
if ($DocumentDemo) { $tests += @{ Name = 'xui_document_demo_find_test'; Modes = @('rich', 'source', 'visual', 'live') } }
$files = Get-FileHash -LiteralPath "$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp"
New-Item -ItemType Directory -Path (@($runs) + "$out/tmp") | Out-Null
$files | Export-Csv -NoTypeInformation -Path "$out/sdk-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $baseline
if ((Get-FileHash -LiteralPath "$baseline/xge.dll").Hash -ne $files[0].Hash) { throw 'Baseline DLL copy differs' }

$flags = @('-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-Wno-unused-function',
    '-Wno-cast-function-type', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
$libraries = @('-lm', '-lws2_32', '-liphlpapi', '-lgdi32', '-luser32', '-lshell32', '-lopengl32',
    '-lole32', '-loleaut32', '-lwinmm', '-lavrt')
$oldTmp = $env:TMP
$oldTemp = $env:TEMP
$oldTmpDir = $env:TMPDIR
$env:TMP = $env:TEMP = $env:TMPDIR = "$out/tmp"
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    if (-not $BaselineOnly) {
        & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
            -c $source -o "$candidate/$object"
        if ($LASTEXITCODE -ne 0) { throw 'Find object build failed' }
        $seen = @{}
        $rsp = foreach ($line in Get-Content -LiteralPath "$sdk/link.rsp") {
            $argument = $line.Trim('"').Replace('\', '/')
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
            if ($seen[$entry] -ne 1) { throw "Expected one SDK link entry for $entry" }
        }
        Set-Content -LiteralPath "$candidate/link.rsp" -Value $rsp -Encoding ascii
        & gcc "@$candidate/link.rsp"
        if ($LASTEXITCODE -ne 0) { throw 'Candidate DLL link failed' }
    }

    $failed = $false
    $results = foreach ($test in $tests) {
        $name = $test.Name
        $sources = @("tests/xui/$name.c")
        if ($test.Proxy) { $sources += 'tests/xui/xui_test_proxy.c' }
        $extra = $test.Flags
        & gcc @flags @extra @sources "$sdk/xge.lib" -o "$baseline/$name.exe" '-Wl,--no-insert-timestamp' @libraries
        if ($LASTEXITCODE -ne 0) { throw "Test build failed: $name" }
        $hash = (Get-FileHash -LiteralPath "$baseline/$name.exe").Hash
        if (-not $BaselineOnly) {
            Copy-Item -LiteralPath "$baseline/$name.exe" -Destination $candidate
            if ($hash -ne (Get-FileHash -LiteralPath "$candidate/$name.exe").Hash) { throw "Executable differs: $name" }
        }
        $modes = if ($test.Modes) { $test.Modes } else { 'default' }
        foreach ($run in $runs) {
            foreach ($mode in $modes) {
                $arguments = @()
                if ($mode -ne 'default') {
                    $images = "document-$mode"
                    New-Item -ItemType Directory -Path "$run/$images" | Out-Null
                    $arguments = @($images, $mode)
                }
                $log = "$run/$name-$mode.log"
                Push-Location $run
                try {
                    & "$run/$name.exe" @arguments 2>&1 | Tee-Object -FilePath $log | Out-Host
                    $code = $LASTEXITCODE
                } finally { Pop-Location }
                if ($code -ne 0 -and -not ($run -eq $baseline -and $test.BaselineCanFail -and $code -eq 1)) {
                    $failed = $true
                }
                [pscustomobject]@{ Test = $name; Run = Split-Path -Leaf $run; Executable = "$run/$name.exe";
                    Arguments = (ConvertTo-Json -InputObject $arguments -Compress); SHA256 = $hash;
                    Exit = $code; Log = $log }
            }
        }
    }
    $results | Export-Csv -NoTypeInformation -Path "$out/results.csv"
    foreach ($file in $files) {
        if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "SDK changed: $($file.Path)" }
    }
    if ($failed) { exit 1 }
} finally {
    Pop-Location
    $env:TMP = $oldTmp
    $env:TEMP = $oldTemp
    $env:TMPDIR = $oldTmpDir
}
