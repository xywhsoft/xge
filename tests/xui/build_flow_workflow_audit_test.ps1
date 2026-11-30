param(
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9_-]*$')][string]$OutputName = 'flow-workflow-audit-056e30ba',
    [ValidateSet('All', 'Prepare', 'BuildBaseline', 'Compare')][string]$Phase = 'All'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
Push-Location (Join-Path $PSScriptRoot '..\..')
try {
    $out = Join-Path $PWD "build/$OutputName"
    $source = Join-Path $out 'source'
    $engine = Join-Path $out 'engine'
    $baseline = Join-Path $out 'baseline'
    $fixed = Join-Path $out 'fixed'

    function Build-Engine($destination, $version) {
        $buildArgs = @('-u', ('"{0}/tools/build/build.py"' -f $source), 'default', ('"{0}"' -f $engine))
        $build = Start-Process python -ArgumentList $buildArgs -WindowStyle Hidden -Wait -PassThru `
            -RedirectStandardOutput "$out/$version-build.log" -RedirectStandardError "$out/$version-build.err.log"
        Get-Content "$out/$version-build.log" -Tail 3
        if ($build.ExitCode -ne 0) { throw "$version engine build failed: $out/$version-build.err.log" }
        Copy-Item "$engine/xge.dll", "$engine/xge.lib" $destination
    }

    if ($Phase -eq 'All' -or $Phase -eq 'Prepare') {
        if (Test-Path $out) { throw "Output already exists: $out. Choose another -OutputName." }
        New-Item -ItemType Directory -Path $out, $source, $baseline, $fixed | Out-Null
        $archive = Join-Path $out 'baseline.tar'
        & git archive --format=tar "--output=$archive" 056e30ba config extlibs include modules platform res single src tools/build tests/xui
        if ($LASTEXITCODE -ne 0) { throw 'Baseline archive failed' }
        & tar -xf $archive -C $source
        if ($LASTEXITCODE -ne 0) { throw 'Baseline extraction failed' }
    }
    if ($Phase -ne 'Compare') {
        if (Test-Path "$baseline/xge.dll") { throw "Baseline DLL already exists: $baseline/xge.dll" }
        Build-Engine $baseline 'baseline'
    }
    if ($Phase -eq 'Prepare' -or $Phase -eq 'BuildBaseline') { return }

    $regressions = @{
        xui_flow_graph_widget_test = @('release coordinate moves node', 'release coordinate extends marquee')
        xui_workflow_widget_test = @('reload then release leaves replacement history untouched',
            'reload then escape preserves replacement position', 'reload then update drops pointer capture: capture still held',
            'reload then marquee release leaves replacement selection untouched')
    }
    $names = @('xui_flow_graph_widget_test', 'xui_workflow_widget_test', 'xui_flow_graph_test',
        'xui_flow_graph_scale_test', 'xui_workflow_interaction_test', 'xui_workflow_schema_test', 'xui_workflow_xson_test')
    function Run-Test($dir, $name, $expected) {
        # Keep the XSON round-trip fixture and every other relative output isolated.
        New-Item -ItemType Directory -Path "$dir/build" -Force | Out-Null
        Push-Location $dir
        try {
            $lines = & "$dir/$name.exe" | Tee-Object "$dir/$name.log"
            $code = $LASTEXITCODE
        } finally {
            Pop-Location
        }
        $lines | Write-Host
        Write-Host "$dir/$name exit=$code"
        if ($expected) {
            if ($code -ne 1) { throw "Expected assertion failures: $dir/$name (exit $code)" }
            foreach ($message in $expected) {
                if (-not ($lines -like "*$message*")) { throw "Missing expected assertion: $message" }
            }
        } elseif ($code -ne 0) {
            throw "Test failed: $dir/$name"
        }
    }

    foreach ($name in $names) {
        $test = "tests/xui/$name.c"
        Copy-Item $test "$source/$test"
        # Build once with baseline headers and run the same executable bytes with both DLLs.
        Push-Location $source
        try {
            & gcc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -Wno-unused-function -Wno-cast-function-type -DXGE_DLL -DXUI_DLL -DXGE_DEBUGMODE=0 '@config/includes.rsp' $test tests/xui/xui_test_proxy.c "$baseline/xge.lib" -o "$baseline/$name.exe"
            if ($LASTEXITCODE -ne 0) { throw "Test build failed: $name" }
        } finally {
            Pop-Location
        }
        Run-Test $baseline $name $regressions[$name]
    }

    foreach ($file in @('xui_flow_graph.c', 'xui_flow_graph_widget.c', 'xui_flow_graph_widget_internal.h')) {
        Copy-Item "src/xui/workflow/$file" "$source/src/xui/workflow/$file"
    }
    Build-Engine $fixed 'fixed'
    foreach ($name in $names) {
        Copy-Item "$baseline/$name.exe" "$fixed/$name.exe"
        if ((Get-FileHash "$baseline/$name.exe").Hash -ne (Get-FileHash "$fixed/$name.exe").Hash) {
            throw "Test executable changed while copying: $name"
        }
        Run-Test $fixed $name $null
    }
} finally {
    Pop-Location
}
