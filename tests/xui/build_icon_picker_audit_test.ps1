param([ValidatePattern('^[A-Za-z0-9][A-Za-z0-9_-]*$')][string]$OutputName = 'iconpicker-audit-repro')

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
Push-Location (Join-Path $PSScriptRoot '..\..')
try {
    $out = Join-Path $PWD "build/$OutputName"
    $source = Join-Path $out 'source'
    $engine = Join-Path $out 'engine'
    $baseline = Join-Path $out 'baseline'
    $fixed = Join-Path $out 'fixed'
    if (Test-Path $out) { throw "Output already exists: $out. Choose another -OutputName." }
    New-Item -ItemType Directory -Path $out, $source, $baseline, $fixed | Out-Null

    $archive = Join-Path $out 'baseline.tar'
    & git archive --format=tar "--output=$archive" c51ab63c config extlibs include modules platform res single src tools/build tests/xui/xui_test_proxy.c tests/xui/xui_test_proxy.h
    if ($LASTEXITCODE -ne 0) { throw 'Baseline archive failed' }
    & tar -xf $archive -C $source
    if ($LASTEXITCODE -ne 0) { throw 'Baseline extraction failed' }

    function Build-Engine($destination, $version) {
        & python "$source/tools/build/build.py" default $engine 2>&1 | Tee-Object "$out/$version-build.log"
        if ($LASTEXITCODE -ne 0) { throw "$version engine build failed" }
        Copy-Item "$engine/xge.dll", "$engine/xge.lib" $destination
    }

    Build-Engine $baseline 'baseline'
    Copy-Item 'src/xui/core/xui_icon_picker.c' "$source/src/xui/core/xui_icon_picker.c"
    Build-Engine $fixed 'fixed'

    $names = @('xui_icon_picker_audit_test', 'xui_icon_picker_test')
    foreach ($name in $names) {
        $test = "tests/xui/$name.c"
        Copy-Item $test "$source/$test"
        # Build one executable using baseline headers/proxy and run identical bytes with each DLL.
        Push-Location $source
        try {
            & gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 '@config/includes.rsp' $test tests/xui/xui_test_proxy.c "$baseline/xge.lib" -o "$baseline/$name.exe"
            if ($LASTEXITCODE -ne 0) { throw "Test build failed: $name" }
        } finally {
            Pop-Location
        }
        Copy-Item "$baseline/$name.exe" "$fixed/$name.exe"
        foreach ($dir in @($baseline, $fixed)) {
            & "$dir/$name.exe" | Tee-Object "$dir/$name.log"
            $code = $LASTEXITCODE
            Write-Host "$dir/$name exit=$code"
            if ($dir -eq $baseline -and $name -eq 'xui_icon_picker_audit_test') {
                if ($code -ne 1) { throw "Expected regression assertions on c51ab63c, got exit $code" }
            } elseif ($code -ne 0) {
                throw "Test failed: $dir/$name"
            }
        }
    }
} finally {
    Pop-Location
}
