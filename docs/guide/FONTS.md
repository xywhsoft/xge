# 系统字体与字体加载策略

XGE 不会在 `xgeInit()` 中隐式加载字体。纯游戏、品牌应用或已经内嵌字体的程序不会因此增加系统字体内存。需要平台默认字体时，应用可以直接调用 `xgeFontLoadSystem()`；使用 XUI 时，也可以由 context 的字体策略管理这次加载。

## XGE：显式加载

```c
xge_font_t font = {0};
xge_system_font_desc_t desc = {0};

desc.iSize = sizeof(desc);
desc.iRole = XGE_SYSTEM_FONT_UI;
desc.fPixelSize = 16.0f; /* 0 使用系统配置的 UI 字号 */

if (xgeFontLoadSystem(&font, &desc) != XGE_OK) {
    /* Web 或缺少平台字体服务时，回退到应用内嵌字体。 */
}
```

`xgeFontLoadSystem()` 与 `xgeFontLoad()` 的所有权一致：成功后由调用方执行 `xgeFontFree()`。系统字体不是全局单例，也不会在引擎初始化时预加载。

可选角色：

- `XGE_SYSTEM_FONT_UI`：按钮、菜单、表单等界面文字。
- `XGE_SYSTEM_FONT_DOCUMENT`：正文内容。
- `XGE_SYSTEM_FONT_MONOSPACE`：代码和终端。

## XUI：Context 策略

旧的 `xuiCreate()` 和 `xuiCreateOwned()` 默认使用 `XUI_SYSTEM_FONT_AUTO`。新程序可用扩展构造函数明确策略：

```c
xui_context_desc_t desc;
xui_context context = NULL;

xuiContextDescDefault(&desc);
desc.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED;

if (xuiCreateEx(&desc, &context) != XUI_OK) {
    /* handle error */
}
```

| 策略 | 行为 | 适用场景 |
| --- | --- | --- |
| `XUI_SYSTEM_FONT_AUTO` | 创建上下文时不加载。首次调用 `xuiGetDefaultFont()` 或 `xuiEnsureDefaultFont()` 时加载。 | 普通桌面工具，默认推荐。 |
| `XUI_SYSTEM_FONT_DISABLED` | 永不请求系统字体；`xuiEnsureDefaultFont()` 返回 `XUI_ERROR_UNSUPPORTED`。 | 游戏、品牌字体、严格内存预算。 |
| `XUI_SYSTEM_FONT_EAGER` | 创建上下文时加载。如果加载失败，创建操作会回滚。 | 启动阶段需要尽早发现字体环境错误的应用。 |

`AUTO` 的关键内存语义是：如果应用在第一次文字使用前调用 `xuiSetDefaultFont()`，系统字体不会被加载。自动加载成功后，字体由 context 持有；应用随后替换默认字体不会造成泄漏，context 销毁时会释放自动字体。传入默认字体成功后，上下文持有一份引用。应用仍需释放自己的引用。

Label、Button、Hyperlink、Checkbox、Toggle、Panel 标题、Breadcrumb、Toolbar、StatusBar、StepBar、TagInput、DockPanel、TimelineView、Menu、MenuBar、Input、MessageList、TextEdit、CodeEdit 和 Terminal 未指定控件字体时会继承 Context。运行时通过 `xuiSetDefaultFont()` 或 `xuiSetTheme()` 更换默认字体后，这些控件会重新测量和绘制。显式的控件字体不会随 Context 变更，即使它恰好等于当前默认字体；将控件字体设为 `NULL` 可恢复继承。支持 `font.name` 的控件保留原有覆盖规则。

打开的菜单链会随新字体重新计算尺寸和锚点，无需关闭重开；显式指定字体的子菜单仍保留自己的字体。TagInput 的内置编辑器与标签共用字体覆盖规则。编辑控件的内置右键菜单会随其字体更新，CodeEdit 打开的签名提示也会重绘。DockPanel 的公开菜单仍可独立指定字体。

Window 标题、FileDialog、MsgBox 以及 ListView 和 TreeView 的行，在未显式指定字体时继承当前 Context。更换字体不改变 Window 配置的标题栏高度；`xuiWindowGetFont()` 仍返回原始覆盖值，`NULL` 表示继承。单编辑器的查找窗口沿用编辑器的显式设置或继承 Context，共享的 CodeEdit 查找窗口则独立于当前搜索目标，使用 Context 字体。

NumericInput 的编辑器和右键菜单继承当前字体，TableView 的表头和可见单元格也会更新。已显示的 Toast 在下一次 `xuiUpdate()` 时重新排版，原来的消失计时不变。TextEdit 的内置查找窗口会按新字体和当前视口排布输入框、按钮和搜索选项。

DocumentEditor 的独立查找窗口使用 Context 的界面字体，不改变文档内的文字样式。Tabs 的标签和标签列表，以及 ColorPicker、DatePicker 的表单和弹层，在未显式指定字体时使用当前 Context 字体；作为表格内编辑器时同样适用。PropertyGrid 的分类、名称、值和说明也会更新。

```c
/* AUTO，但是在任何控件读取默认字体之前设置应用字体。 */
xui_context context = NULL;
xui_font appFont = NULL;
int status = xuiCreate(&context);
if (status == XUI_OK) {
    status = xuiContextXgeLoadFont(context, &appFont, "res://fonts/ui.ttf",
                                   16.0f, XUI_FONT_FORMAT_TTF);
}
if (status == XUI_OK) {
    status = xuiSetDefaultFont(context, appFont);
    xuiFontReleaseChecked(appFont);
}
/* 使用完 context 后调用 xuiDestroyChecked(context)。 */
```

使用 `xuiFontLoadSystem` 加载指定系统字体，用 `xuiFontGetMetrics` 查询逻辑度量。按物理像素绘制时可调用 `xuiFontGetPixelMetrics`。

## 平台实现

| 平台 | 解析方式 | 说明 |
| --- | --- | --- |
| Windows | `SystemParametersInfoW` + DirectWrite | 使用系统消息字体、字号、字重和真实字体集合索引。 |
| Linux | Fontconfig（运行时加载） | 匹配 `sans-serif`/`monospace`，可使用 BCP-47 语言标签；缺少 Fontconfig 时返回 `UNSUPPORTED`。 |
| Apple | CoreText | 使用平台 UI/文档/等宽角色；字体集合通过 PostScript 名称定位正确 face。 |
| Android | NDK 系统字体匹配 API | API 29 及以上可用；较旧系统返回 `UNSUPPORTED`，应用应提供内嵌字体。 |
| Web | 不支持读取系统字体文件 | 返回 `UNSUPPORTED`；必须使用应用打包字体。 |

无论平台策略如何，应用都应准备一个内嵌字体作为 Web、精简 Linux 镜像、旧 Android 或损坏系统字体配置的回退路径。

## 范例与测试

- `examples/xge/xge_emoji`：直接调用 `xgeFontLoadSystem()`，并从系统字体创建多个字号实例。
- `examples/xui/xui_label`：使用默认 `AUTO`，首次需要文字时加载系统字体。
- `examples/xui/xui_input`：使用 `DISABLED`，只保留应用显式选择的字体。
- `tests/xge/build_system_font_test.bat`：验证平台字体能加载并返回有效度量。
- `tests/xui/build_system_font_policy_test.bat`：验证三种策略、惰性加载、失败回滚及资源释放。
- `tests/xui/build_default_font_controls_test.bat [SDK目录]`：验证基础、组合和编辑控件的运行时字体继承、显式覆盖、布局与缓存，以及字体所有权。
- `tests/xui/build_native_editor_font_test.bat [SDK目录]`：使用真实 XGE 后端，读取两档虚拟 DPI 下的离屏字形像素，验证 TextEdit、CodeEdit 和 Terminal。

这两个入口均可传入已构建的完整组件 SDK 目录。
