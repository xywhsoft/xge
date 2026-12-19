# 从 XUI 2 迁移到 XUI 3

XUI 3 只使用 XGE。`XUI_VERSION_MAJOR` 为 3，公开的代理表、注册入口、能力表和自定义渲染提供者已经移除。升级需要同步更新头文件、导入库或静态库、运行库、生成代码和语言绑定，并重新编译应用、插件及自绘模块。只替换 DLL 会留下旧符号和不兼容的结构布局。

## 先改初始化和资源创建

| 原来的用途 | XUI 3 的接口 |
| --- | --- |
| 创建上下文、设置或注册渲染代理 | `xuiCreate(&ui)` 或 `xuiCreateEx(&desc, &ui)`。`xuiCreateXge` 系列也可用 |
| 让多个界面使用同一组原生资源 | `xuiCreateShared(ui, &desc, &peer)` |
| 代理加载字体、测量和整形 | `xuiContextXgeLoadFont`、`xuiFontLoadSystem`、`xuiFontLoadMemory`、`xuiTextMeasure`、`xuiContextTextShapeCreateOwned` |
| 创建、上传和读取纹理 | `xuiSurfaceCreate`、`xuiContextXgeCreateSurfaceRGBA`、`xuiSurfaceUpdateRGBA`、`xuiSurfaceReadRGBA` |
| 在目标上手动绘制 | `xuiDrawBegin`、`xuiDraw*`、`xuiDrawReleaseChecked` |
| 向当前宿主 Pass 绘制 | `xuiContextXgeDrawSurface` 或 `xuiContextXgeDrawSurfaceQuad` |
| 每帧输入和系统服务 | `xuiPumpInput` 或 `xuiPumpInputRect`，剪贴板和输入法按上下文处理 |
| 自绘、文档对象、编辑器命令 | 使用回调提供的 Draw 或 Context。文档绘制回调去掉代理参数，命令环境传 `pContext` |

新建上下文默认延迟加载系统字体。先用 `xuiContextDescDefault` 初始化描述，再按需修改字体策略。两个独立创建的上下文不能直接交换字体、纹理或绘制目标，即使它们在同一窗口中。需要复用时从同一个上下文创建共享组成员。关闭原上下文后，独立持有的资源仍可使用。详见 [资源所有权](../xui-resource-ownership.md)。

## 改写绘制

下例需要调用者持有同组的绘制目标。手动绘制前应结束已有的 XGE Pass。发生错误时仍需归还 Draw。

```c
int draw_badge(xui_surface target, xui_rect_t bounds)
{
    xui_draw_context draw = NULL;
    int status = xuiDrawBegin(target, &draw);
    if (status != XUI_OK) return status;
    status = xuiDrawBox(draw, bounds, 6.0f, 0x305C98FFu, 1.0f, 0x213854FFu);
    int end = xuiDrawReleaseChecked(draw);
    return status == XUI_OK ? end : status;
}
```

控件自绘回调已经有借用的 Draw，直接调用 `xuiDrawBox` 等函数。需要原生像素命令时用 `xuiDrawVisitXge`，在返回前结束自己开启的嵌套 Pass。不要关闭宿主 Pass 或释放借来的 Draw。更新目标、采样或读回前应先结束写入。

使用 `xuiRender` 时，框架会管理控件缓存的嵌套绘制。最终合成在第一个有效片段出现时打开目标 Pass，后续片段复用，结束时恢复宿主状态。没有有效片段时跳过该 Pass。缓存重建和特效临时目标另计。外部脏区可以重叠，重叠像素只合成一次。

## 控件和体积

默认皮肤使用基础 shape、像素矩形和文字纹理。直角使用整数矩形路径，不创建圆角图像或额外的逐控件缓存。`xuiButtonSetRadius(button, 6.0f)` 开启圆角，传 `0` 恢复直角。Toggle 默认胶囊，`xuiToggleSetTrackRadius(toggle, 0.0f)` 可改成直角。圆角只改变内置外观。布局、命中、子控件裁剪以及表格和属性表的单元格保持矩形。参见 [完整控件与样式表](XUI.md#控件外形与精简构建)。

`ui-min` 适合只选择少数控件的应用。要保留默认的控件集合并去掉矢量扩展，可在 XGE 根目录执行以下命令。

```powershell
python tools/build/build.py default build/xui-lite --define XGE_ENABLE_SHAPE_EX=0 --define XGE_ENABLE_SVG=0 --define XGE_ENABLE_EMOJI=0
./tests/xui/build_radius_test.bat build/xui-lite
```

普通皮肤、内置图标、图表、工作流和文字排版可以在这套配置下工作。使用任意矢量路径的自绘、SVG 资源和内置 Emoji 时，按需开启对应模块。被裁掉的扩展调用可能返回 `XUI_ERROR_UNSUPPORTED`。文字整形使用独立的字体能力。默认完整构建仍包含 ShapeEx。

## DPI 与读回

在帧间、输入 DPI 更新前调用 `xuiSetRenderScale(ui, scale)`。有效范围为 0.5 到 8，默认为 1。缩放在资源组内共享，改变时使相关缓存失效。绘制目标下一次写入时适配设备像素，普通源纹理保持原尺寸。传给 XUI 的布局、指针和源区域保持逻辑坐标，向宿主 Pass 贴图的目标区域按实际像素提供。避免再次缩放位置和统一追加半像素偏移。

`xuiSurfaceGetDesc`、`xuiSurfaceUpdateRGBA` 和 `xuiSurfaceReadRGBA` 继续使用逻辑尺寸。需要检查实际设备像素时，先用 `xuiSurfaceReadPixels(surface, NULL, 0, &extent)` 查询尺寸，再按设备尺寸和字节跨度分配缓冲区并读回。字体对应接口为 `xuiFontGetMetrics` 和 `xuiFontGetPixelMetrics`。

## xlang 和 UIDesign

xlang 的 `xui.create()` 返回上下文。需要共享时用 `xui.createShared(ui)`。字体与图像由上下文创建，绘制函数直接接收目标或 Draw。

```text
auto ui = xui.create()
auto button = ui.buttonNative()
button.setRadius(c_float(6))
auto target = ui.createSurfaceRGBA(160, 40, flags=c_uint(xui.XUI_SURFACE_USAGE_TARGET))
try
    auto root = ui.widget()
    assert ui.setRootWidget(root)==0
    ui.setViewportSize(160, 40)
    auto bounds = xui.Rect()
    bounds.fW = 160
    bounds.fH = 40
    assert root.setRect(bounds)==0
    assert root.addChild(button)==0
    assert button.setRect(bounds)==0
    assert ui.layout()==0
    ui.render(target)
finally
    target.close()
    ui.close()
end
```

上面的片段在已初始化的 XGE 绘制线程运行。可运行的完整例子见 xlang 仓库 `test/cases/foreign_xui_native_rendering.xl`。手动绘制用 `xui.beginDraw(target)` 并在 finally 中关闭 Draw。自绘回调直接调用 `xui.fillRect(draw, rect, color)` 等函数。

UIDesign 和 xlang IDE 的窗体生成器均改用新接口。保留窗体源文件，用新版工具重新生成代码并重编译。使用 xlang 时需要与编译器 XRT 头文件一致的 XGE host 包。测试录制包仅用于白盒验证。

## 验证入口

[Windows x64 验证记录](../validation/XUI3.md) 汇总了构建体积、设备像素比较、下游程序及验证边界。

* `tests/xui/build_radius_test.bat build` 检查轮廓、句柄、跨组拒绝、缩放和裁剪。
* `tests/xui/run_radius_gallery.ps1 -Sdk build/xui-lite -Dpi 125` 生成两张真实控件对照图。可选 100、125、150、200。需要含有九种控件的构建，可用 `-Font` 指定中文字体。
* `tests/xui/run_frame_bench.ps1` 可切换 `-Rounded`。参见 [千控件离屏帧对照](../validation/XUI_FRAME_BENCH.md)。
* `apps/UIDesign/test.bat` 检查组件、工作台、生成代码和宿主。
* `tests/xui/run_internal.py` 用同一次构建的对象链接白盒测试，录制和故障注入钩子只存在于测试程序中。旧的基线差异审计保留原提交的 ABI，复核旧版时应在对应版本的独立工作树运行。
