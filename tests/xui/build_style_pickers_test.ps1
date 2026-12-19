param(
    [ValidateSet('combobox', 'cascader', 'color_picker', 'date_picker', 'icon_picker')]
    [string[]]$Family = @('combobox', 'cascader', 'color_picker', 'date_picker', 'icon_picker'),
    [switch]$Legacy,
    [string]$OverlayRef
)
$ErrorActionPreference = 'Stop'
Push-Location (Join-Path $PSScriptRoot '..\..')
try {
    $out = 'build/style_pickers'
    $objectDir = Join-Path $out 'objects'
    New-Item -ItemType Directory -Force $objectDir | Out-Null
    # The tests include private controls and may build an overlaid Popup or Menu.
    $disabled = @('XUI_ENABLE_DOCUMENT', 'XUI_ENABLE_DOCUMENT_VIEW', 'XUI_ENABLE_DOCUMENT_EDITOR',
        'XUI_ENABLE_MESSAGE_LIST', 'XUI_ENABLE_WEBVIEW')
    $manifestFlags = @(foreach ($name in $disabled) { '--define'; "$name=0" })
    $sourceOutput = & python tools/build/build.py --sources-only @manifestFlags
    if ($LASTEXITCODE -ne 0 -or -not $sourceOutput) { throw 'Source manifest generation failed' }
    $sources = @('single/xge.c', 'tests/xui/xui_test_recorder.c', 'tests/xui/xui_test_draw.c') +
        @(($sourceOutput -join ' ') -split '\s+' | Where-Object { $_ })
    $wrap = @(& python tests/xui/run_internal.py --wrap-flags)
    if ($LASTEXITCODE -ne 0 -or !$wrap) { throw 'Missing recorder link flags' }
    $pickerSources = @{
        combobox = 'src/xui/controls/xui_combobox.c'
        cascader = 'src/xui/controls/xui_cascader.c'
        color_picker = 'src/xui/controls/xui_color_picker.c'
        date_picker = 'src/xui/controls/xui_date_picker.c'
        icon_picker = 'src/xui/core/xui_icon_picker.c'
    }
    $flags = @('-O2', '-Wa,-mbig-obj', '-g', '-Wall', '-Wextra', '-Wno-unused-parameter',
        '-Wno-unused-function', '-Wno-cast-function-type', '-DXGE_DEBUGMODE=0',
        '-ffunction-sections', '-fdata-sections', '@config/includes.rsp')
    $flags += @($disabled | ForEach-Object { "-D$_=0" })
    $libs = @('-lm', '-lws2_32', '-liphlpapi', '-lgdi32', '-luser32', '-lshell32',
        '-lole32', '-loleaut32', '-luuid', '-limm32', '-lwinmm', '-lavrt', '-ldwrite', '-lopengl32', '-lcomctl32')
    $objects = [ordered]@{}
    $headers = Get-ChildItem -Path 'include', 'src/xui', 'extlibs/xrt', 'modules/xlayout' -Recurse -File |
        Where-Object { $_.Extension -in '.h', '.inc', '.inl' }
    $headers += Get-Item $PSCommandPath, 'config/includes.rsp', 'config/modules.json', 'tests/xui/xui_test_recorder.h'
    $latestHeader = ($headers | Measure-Object -Property LastWriteTimeUtc -Maximum).Maximum
    foreach ($source in $sources) {
        $object = Join-Path $objectDir ($source.Replace('/', '_') + '.o')
        if ($OverlayRef -and $source -in @('src/xui/controls/xui_popup.c', 'src/xui/controls/xui_menu.c')) {
            $overlaySource = & git show "${OverlayRef}:$source"
            if ($LASTEXITCODE -ne 0) { throw "Cannot read ${OverlayRef}:$source" }
            $object = Join-Path $objectDir ($source.Replace('/', '_') + '_overlay.o')
            $overlaySource | & gcc @flags -Isrc -x c -c - -o $object
            if ($LASTEXITCODE -ne 0) { throw "Overlay build failed: $source" }
            $objects[$source] = $object
            continue
        }
        if (!(Test-Path $object) -or
            (Get-Item $source).LastWriteTimeUtc -gt (Get-Item $object).LastWriteTimeUtc -or
            $latestHeader -gt (Get-Item $object).LastWriteTimeUtc) {
            & gcc @flags -c $source -o $object
            if ($LASTEXITCODE -ne 0) { throw "Core build failed: $source" }
        }
        $objects[$source] = $object
    }
    foreach ($name in $Family) {
        Write-Host "[XUI] style_pickers: $name (legacy=$Legacy, overlay=$OverlayRef)"
        $test = "tests/xui/xui_style_pickers_${name}_test.c"
        $suffix = ''
        $linkObjects = @($objects.Values)
        if ($Legacy) {
            $test = "tests/xui/xui_${name}_test.c"
            $suffix = '_legacy'
        } else {
            # The white-box test includes this control to exercise private paint state.
            $included = $pickerSources[$name]
            $linkObjects = @($objects.Keys | Where-Object { $_ -ne $included } |
                ForEach-Object { $objects[$_] })
        }
        $exe = "$out/${name}${suffix}.exe"
        & gcc @flags '-Wl,--gc-sections' -o $exe $test @linkObjects @wrap @libs
        if ($LASTEXITCODE -ne 0) { throw "Build failed: $name" }
        & ".\$exe"
        if ($LASTEXITCODE -ne 0) { throw "Tests failed: $name" }
    }
} finally {
    Pop-Location
}
