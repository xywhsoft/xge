param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [string]$CandidateDir,
    [ValidateRange(1, 10)][int]$Repeat = 1,
    [switch]$InputDesktop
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
$exe = 'icon-events.exe'
$fixtureArgs = @(if ($InputDesktop) { '--input-desktop' })
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    if ($CandidateDir) {
        $candidateSdk = (Resolve-Path -LiteralPath $CandidateDir).Path.Replace('\', '/')
        Copy-Item -LiteralPath "$candidateSdk/xge.dll" -Destination $candidate
        "Candidate DLL: $candidateSdk/xge.dll" | Set-Content -LiteralPath "$out/build-inputs.txt"
    } else {
        $before = Get-FileHash -LiteralPath ($sources + (Get-ChildItem src/xui/accessibility -Include '*.inl', '*.h' -File -Recurse).FullName)
        $before | Format-List | Out-File -LiteralPath "$out/build-inputs.txt"
        $objects = @($sources | ForEach-Object { $_.Replace('/', '_') + '.o' })
        for ($i = 0; $i -lt $sources.Count; $i++) {
            & gcc @flags -DXGE_BUILD_DLL -DXUI_BUILD_DLL -DBUILD_DLL -DXGE_BUILD_PROFILE=0 -DXGE_ENABLE_HARFBUZZ=1 `
                -c $sources[$i] -o "$candidate/$($objects[$i])"
            if ($LASTEXITCODE -ne 0) { throw "Object build failed: $($sources[$i])" }
        }
        $after = Get-FileHash -LiteralPath $before.Path
        if (Compare-Object $before $after -Property Path, Hash) { throw 'Production sources changed during the candidate build' }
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

    & gcc @flags -DXRT_EXCLUDE_MEMORY_DEBUG tests/xui/xui_icon_picker_win32_events_test.c tests/xui/xui_test_proxy.c `
        "$sdk/xge.lib" -o "$baseline/$exe" -lm -luser32 -lole32 -loleaut32
    if ($LASTEXITCODE -ne 0) { throw 'icon-events fixture build failed' }
    Copy-Item -LiteralPath "$baseline/$exe" -Destination $candidate
    Get-FileHash -LiteralPath "$baseline/$exe", "$candidate/$exe", "$baseline/xge.dll", "$candidate/xge.dll" |
        Format-List | Tee-Object -FilePath "$out/binaries.txt"

    $candidateFailed = $false
    $baselineAborted = $false
    for ($trial = 1; $trial -le $Repeat; $trial++) {
        foreach ($run in $baseline, $candidate) {
            & "$run/$exe" @fixtureArgs 2>&1 | Tee-Object -FilePath "$run/icon-events-$trial.log"
            $code = $LASTEXITCODE
            "$run trial=$trial exit=$code" | Tee-Object -FilePath "$out/results.txt" -Append
            if ($run -eq $candidate -and $code -ne 0) { $candidateFailed = $true }
            if ($run -eq $baseline -and $code -notin 0, 1) { $baselineAborted = $true }
        }
    }
    if ($baselineAborted -or $candidateFailed) { exit 1 }
} finally {
    Pop-Location
}
