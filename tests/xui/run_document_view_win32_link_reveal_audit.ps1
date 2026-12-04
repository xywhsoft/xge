param(
    [Parameter(Mandatory)][string]$BaselineDir,
    [Parameter(Mandatory)][string]$OutDir,
    [ValidateRange(1, 20)][int]$Rounds = 3
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path
$sdk = (Resolve-Path -LiteralPath $BaselineDir).Path.Replace('\', '/')
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir).Replace('\', '/')
if (Test-Path -LiteralPath $out) { throw "Use a new output directory: $out" }
$revision = '2528efd6712ee5da0c18874b3812794e21151b79'
$baselineSha = 'ABE6AE185DDF16191DC09CC8B46EDBF6DE3202F23D6BE14E5A3342580B0DC0E3'
$unit = 'src/xui/document/xui_document_view.c'
$object = 'src_xui_document_xui_document_view.c.o'
$keyboard = 'xui_document_view_win32_keyboard_test'
$setFocus = 'xui_document_view_win32_link_setfocus_test'
$focusEvents = 'xui_document_view_win32_link_focus_test'
$selection = 'xui_document_view_win32_selection_release_test'
$font = "$env:SystemRoot/Fonts/arial.ttf"
if (-not (Test-Path -LiteralPath $font)) { throw "Missing test font: $font" }
if ((Get-FileHash -LiteralPath "$sdk/xge.dll").Hash -ne $baselineSha) {
    throw 'Expected the published round 137 combined DLL'
}

function Invoke-Logged([string]$Program, [string[]]$Arguments, [string]$Log) {
    "${Program} $($Arguments -join ' ')" | Set-Content -LiteralPath $Log
    & $Program @Arguments 2>&1 | ForEach-Object { "$_" } | Tee-Object -FilePath $Log -Append | Out-Host
    return $LASTEXITCODE
}

function Read-Exports([string]$Dll) {
    $exports = & objdump -p $Dll | ForEach-Object {
        if ($_ -match '^\s*\[\s*\d+\]\s+\+base\[\s*(\d+)\]\s+[0-9a-f]+\s+(\S+)\s*$') {
            "$($Matches[1]) $($Matches[2])"
        }
    }
    if ($LASTEXITCODE -ne 0 -or $exports.Count -ne 6576) { throw "Unexpected export inventory: $Dll" }
    return $exports
}

$base = "$out/baseline"
$candidate = "$out/candidate"
$source = "$out/source"
New-Item -ItemType Directory -Path $base, $candidate, $source | Out-Null
$response = Get-Content -LiteralPath "$sdk/link.rsp"
$objects = $response | ForEach-Object { $_.Trim('"') } | Where-Object { $_ -match '\.o$' }
if ($objects.Count -ne 147) { throw 'Unexpected round 137 object inventory' }
$inputs = Get-FileHash -LiteralPath (@("$sdk/xge.dll", "$sdk/xge.lib", "$sdk/link.rsp") + $objects)
$inputs | Export-Csv -NoTypeInformation -Path "$out/input-sha256.csv"
Copy-Item -LiteralPath "$sdk/xge.dll" -Destination $base

Push-Location $source
try {
    $revision | Set-Content -LiteralPath "$out/source-revision.txt" -Encoding ascii
    if ((Invoke-Logged git @('-C', $repo, 'archive', '--format=tar', '-o', "$out/source.tar", $revision,
            'config', 'include', 'src', 'extlibs', 'modules', 'tests') "$out/archive.log") -ne 0 -or
        (Invoke-Logged tar @('-xf', "$out/source.tar") "$out/extract.log") -ne 0) { throw 'Pinned source extraction failed' }
    $keyboardSource = "tests/xui/$keyboard.c"
    $setFocusSource = "tests/xui/$setFocus.c"
    Copy-Item -LiteralPath (Join-Path $repo $unit) -Destination $unit
    Copy-Item -LiteralPath (Join-Path $repo $keyboardSource) -Destination $keyboardSource
    Copy-Item -LiteralPath (Join-Path $repo $setFocusSource) -Destination $setFocusSource
    Get-FileHash -LiteralPath $unit, $keyboardSource, $setFocusSource, $PSCommandPath, $font |
        Export-Csv -NoTypeInformation -Path "$out/overlay-sha256.csv"

    $common = @('-O2', '-Wall', '-Wextra', '-Werror', '-DXGE_DLL', '-DXUI_DLL', '-DXGE_DEBUGMODE=0', '@config/includes.rsp')
    $dllFlags = $common + @('-Wno-unused-parameter', '-Wno-unused-function', '-Wno-cast-function-type',
        '-DXGE_BUILD_DLL', '-DXUI_BUILD_DLL', '-DBUILD_DLL', '-DXGE_ENABLE_HARFBUZZ=1')
    $compile = $dllFlags + @('-DXGE_BUILD_PROFILE=0', '-MMD', '-MF', "$candidate/document-view.d",
        '-c', $unit, '-o', "$candidate/$object")
    if ((Invoke-Logged gcc $compile "$out/compile.log") -ne 0) { throw 'DocumentView object build failed' }
    $syntax = $dllFlags + @('-DXGE_BUILD_PROFILE=4', '-fsyntax-only', $unit)
    if ((Invoke-Logged gcc $syntax "$out/ui-min.log") -ne 0) { throw 'UI_MIN compile failed' }

    $seen = @{object = 0; dll = 0; lib = 0}
    $response = foreach ($line in $response) {
        $arg = $line.Trim('"')
        if ($arg -like "*/$object") {
            $seen.object++
            '"{0}/{1}"' -f $candidate, $object
        } elseif ($arg -eq "$sdk/xge.dll") {
            $seen.dll++
            '"{0}/xge.dll"' -f $candidate
        } elseif ($arg -eq "-Wl,--out-implib,$sdk/xge.lib") {
            $seen.lib++
            '"-Wl,--out-implib,{0}/xge.lib"' -f $candidate
        } else { $line }
    }
    foreach ($entry in 'object', 'dll', 'lib') {
        if ($seen[$entry] -ne 1) { throw "Expected one baseline link entry for $entry" }
    }
    $response | Set-Content -LiteralPath "$candidate/link.rsp" -Encoding ascii
    if ((Invoke-Logged gcc @("@$candidate/link.rsp") "$out/link.log") -ne 0) { throw 'Candidate link failed' }
    $exports = Read-Exports "$base/xge.dll"
    $candidateExports = Read-Exports "$candidate/xge.dll"
    $exports | Set-Content -LiteralPath "$base/named-exports.txt" -Encoding ascii
    $candidateExports | Set-Content -LiteralPath "$candidate/named-exports.txt" -Encoding ascii
    if (Compare-Object $exports $candidateExports) { throw 'Named exports or ordinals differ' }

    foreach ($name in $keyboard, $setFocus, $focusEvents, $selection) {
        $compile = $common + @('-std=c11', "tests/xui/$name.c")
        if ($name -in $setFocus, $focusEvents) { $compile += 'tests/xui/xui_test_proxy.c' }
        $compile += @("$sdk/xge.lib", '-o', "$base/$name.exe", '-Wl,--no-insert-timestamp',
            '-lm', '-luser32', '-lole32', '-loleaut32', '-luuid')
        if ((Invoke-Logged gcc $compile "$out/$name.build.log") -ne 0) { throw "Probe build failed: $name" }
        Copy-Item -LiteralPath "$base/$name.exe" -Destination $candidate
        if ((Get-FileHash -LiteralPath "$base/$name.exe").Hash -ne
            (Get-FileHash -LiteralPath "$candidate/$name.exe").Hash) { throw "Executables differ: $name" }
    }
} finally { Pop-Location }

# The keyboard and SetFocus probes use private desktops. The other HWNDs are off-screen.
$probes = @(
    @{Name = 'nested-link-reveal'; Exe = $keyboard; Args = @($font, '--nested-link-reveal'); Runs = $Rounds},
    @{Name = 'keyboard'; Exe = $keyboard; Args = @($font); Runs = 1},
    @{Name = 'uia-setfocus'; Exe = $setFocus; Args = @(); Runs = 1},
    @{Name = 'uia-link-focus'; Exe = $focusEvents; Args = @(); Runs = 1},
    @{Name = 'selection-release'; Exe = $selection; Args = @($font); Runs = 1}
)
$results = foreach ($probe in $probes) {
    foreach ($round in 1..$probe.Runs) {
        foreach ($run in $base, $candidate) {
            $expected = if ($run -eq $base -and $probe.Name -in 'nested-link-reveal', 'uia-setfocus') { 1 } else { 0 }
            $log = "$run/$($probe.Name)-$round.log"
            $exe = "$run/$($probe.Exe).exe"
            Push-Location $run
            try { $code = Invoke-Logged $exe $probe.Args $log }
            finally { Pop-Location }
            [pscustomobject]@{ Test = $probe.Name; Run = Split-Path -Leaf $run; Round = $round; Exit = $code;
                Expected = $expected; ExeSHA256 = (Get-FileHash -LiteralPath $exe).Hash;
                DllSHA256 = (Get-FileHash -LiteralPath "$run/xge.dll").Hash; Log = $log }
        }
    }
}
$results | Export-Csv -NoTypeInformation -Path "$out/results.csv"
foreach ($file in $inputs) {
    if ($file.Hash -ne (Get-FileHash -LiteralPath $file.Path).Hash) { throw "Baseline input changed: $($file.Path)" }
}
if ($results | Where-Object { $_.Exit -ne $_.Expected }) { exit 1 }
