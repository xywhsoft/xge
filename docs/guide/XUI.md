# XUI 使用指南

XUI 是 XGE 附带的保留式 UI 库。它提供 context、控件树、布局、输入事件、文本编辑、弹出层、窗口和标准控件。应用从 `xui.h` 引入 API，并先初始化 XGE。

## 工作方式

1. 以 `xgeInit` 创建窗口和图形运行时。
2. 调用 `xuiCreateXge(&ui)` 创建 XUI 上下文。需要指定系统字体策略时，先用 `xuiContextDescDefault` 初始化描述，再调用 `xuiCreateXgeEx(&desc, &ui)`。
3. 创建根控件与标准控件，按照父子关系组成控件树。
4. 每帧调用一次 `xuiPumpInput(ui)`，随后调用 `xuiUpdate` 和 `xuiRender`。只占用窗口一部分时改用 `xuiPumpInputRect(ui, rect)`。
5. 停止事件和绘制请求，释放应用持有的 Surface、上下文和字体，最后退出 XGE。具体顺序见 [Button 示例](../../examples/xui/xui_button/main.c)。

使用 `xuiContextXgeCreateSurfaceRGBA` 创建绘制目标，使用 `xuiContextXgeReadSurfaceRGBA` 回读像素。行跨度以字节为单位。应用持有的 Surface 使用 `xuiSurfaceReleaseChecked` 释放。XUI 3 已移除代理接口。旧程序须按 [迁移说明](XUI3_MIGRATION.md) 更新并重新编译。

默认字体采用按需加载的 `AUTO` 策略。自带字体的应用可设置 `desc.iSystemFontPolicy = XUI_SYSTEM_FONT_DISABLED`，详见 [系统字体与字体加载策略](FONTS.md)。

## 资源与自绘

- 用 `xuiSurfaceCreate(ui, &target, &desc)` 创建纹理或绘制目标。`xuiSurfaceGetDesc`、`xuiSurfaceReadRGBA`、`xuiSurfaceUpdateRGBA` 和采样器接口直接接受图像句柄。`xuiContextXgeDrawSurface` 将结果贴到当前 XGE Pass。
- 每个新上下文有自己的资源组。需要为同一组字体、纹理建立独立控件树时，使用 `xuiCreateShared(ui, &desc, &second)`。销毁第一个上下文后，另一个上下文和应用持有的资源仍可继续使用。独立资源组之间不能交叉绘制。
- 控件回调借用 `xui_draw_context`，可以调用 `xuiDrawBox`、`xuiDrawSurface` 和 `xuiDrawText`。用 `xuiDrawVisitXge(draw, onDraw, user)` 在回调内直接使用 XGE 像素图元。回调返回时恢复相机、视口与裁剪，即使返回错误也会标记目标可能被写入。回调应在返回前结束自己开启的所有嵌套 Pass，并保持借用的 Pass 有效。
- 手动绘制需在没有活动 Pass 时调用 `xuiDrawBegin(target, &draw)`，完成后用 `xuiDrawReleaseChecked(draw)` 归还自己的引用。控件回调收到的 Draw 由框架释放。
- 创建图像、字体和绘制操作应使用创建线程。窗口关闭时先停止新绘制，再释放所持资源。可参考 `tests/xui/xui_xge_handles_test.c` 中的共享、跨组拒绝和回调重入测试。

## 控件外形与精简构建

默认皮肤使用基础 shape 和像素图元。常规底板和轨道默认直角，Toggle 默认胶囊轨道和圆形滑块。自定义九宫格和指示器贴图保留原有外观。表格、属性表等单元格保持直角。

```c
xuiButtonSetRadius(save, 6.0f);
xuiButtonSetRadius(filter, XUI_RADIUS_CAPSULE);
xuiButtonSetRadius(reset, 0.0f);
xuiToggleSetTrackRadius(compactSwitch, 0.0f);
```

半径以控件像素为单位。传入 `0` 使用整数像素矩形，正半径在绘制时限制到短边的一半。`XUI_RADIUS_CAPSULE` 取短边的一半，可用于奇数尺寸。其他负数、NaN 和无穷值无效。

| 控件 | 设置接口 | 非继承的 Float 样式属性 |
| --- | --- | --- |
| Button | `xuiButtonSetRadius` | `button.radius` |
| CheckBox | `xuiCheckBoxSetRadius` | `checkbox.radius` |
| Input | `xuiInputSetRadius` | `input.radius` |
| NumericInput | `xuiNumericInputSetRadius` | `numeric_input.radius` |
| ComboBox | `xuiComboBoxSetRadius` | `combobox.radius` |
| Toggle | `xuiToggleSetTrackRadius` | `toggle.track.radius` |
| Progress | `xuiProgressSetTrackRadius` | `progress.track.radius` |
| Slider | `xuiSliderSetMetrics` 的最后一个参数 | `slider.track.radius` |
| RangeSlider | `xuiRangeSliderSetTrackRadius` | `rangeslider.track.radius` |
| Panel | `xuiPanelSetRadius` | `panel.radius` |
| Popup | `xuiPopupSetRadius` | `popup.radius` |
| Menu 面板和菜单项 | `xuiMenuSetRadius`、`xuiMenuSetItemRadius` | `menu.radius`、`menu.item.radius` |
| Toast 通知 | `xuiToastSetRadius` | `toast.radius` |
| MsgBox 窗口 | `xuiMsgBoxSetRadius` | `window.radius` |
| MsgTip 提示 | `xuiMsgTipSetRadius` | `msgtip.radius` |
| Tabs 页签 | `xuiTabsSetTabRadius` | `tabs.tab.radius` |
| ScrollBar 轨道、滑块和两端按钮 | `xuiScrollBarSetTrackRadius`、`xuiScrollBarSetThumbRadius`、`xuiScrollBarSetButtonRadius` | `scrollbar.track.radius`、`scrollbar.thumb.radius`、`scrollbar.button.radius` |
| CheckCard | `xuiCheckCardSetRadius` | `checkcard.radius` |
| TagInput 外框和标签 | `xuiTagInputSetRadius`、`xuiTagInputSetTagRadius` | `taginput.radius`、`taginput.tag.radius` |
| Toolbar 按钮 | `xuiToolbarSetItemRadius` | `toolbar.item.radius` |
| StatusBar 可点击项 | `xuiStatusBarSetItemRadius` | `statusbar.item.radius` |
| DatePicker | `xuiDatePickerSetRadius`、`xuiDatePickerSetPopupRadius` | `datepicker.radius`、`datepicker.popup.radius` |
| Cascader | `xuiCascaderSetRadius`、`xuiCascaderSetPopupRadius` | `cascader.radius`、`cascader.popup.radius` |
| ColorPicker | `xuiColorPickerSetRadius`、`xuiColorPickerSetPopupRadius` | `colorpicker.radius`、`colorpicker.popup.radius` |
| Accordion 容器和标题栏 | `xuiAccordionSetRadius`、`xuiAccordionSetHeaderRadius` | `accordion.radius`、`accordion.header.radius` |
| Carousel | `xuiCarouselSetRadius` | `carousel.radius` |
| Window | `xuiWindowSetRadius` | `window.radius` |
| DockPanel | `xuiDockPanelSetRadius` | `dockpanel.radius` |
| FlowGraph 节点 | `xuiFlowGraphWidgetSetNodeRadius` | `flowgraph.node.radius` |

Getter 返回实例设置的半径。样式覆盖绘制值，移除样式后恢复实例值。只改半径会刷新绘制缓存，布局、矩形命中区和子控件裁剪保持不变。重复设置同一值会直接返回。进度和滑轨填充沿外轮廓裁切，内部进度端保持平直。托管自绘回调可以使用 `xuiDrawBox(draw, rect, radius, fill, borderWidth, borderColor)`。

`ui-min` 默认关闭 ShapeEx、SVG 和 Emoji。默认完整构建仍保留这些模块。基础控件及七个内置矢量图标在两种配置下共用同一实现。关闭 ShapeEx 时，通用路径绘制和 SVG 路径绘制返回 `XUI_ERROR_UNSUPPORTED`。内置图表的面积填充、曲线和虚线以及工作流连线使用基础绘制。

在 Windows 下可从仓库根目录构建带 Toggle 的精简版并运行离屏回归。运行 `tests\xui\build_radius_test.bat` 不带参数时会构建并测试默认版。

```bat
python tools\build\build.py ui-min build\ui-shapes --define XUI_ENABLE_TOGGLE=1
tests\xui\build_radius_test.bat build\ui-shapes
```

### 复合控件的圆角

同一控件的多个部位可以单独配置。选择器的输入框和弹层各有自己的半径。修改弹层半径后，已展开的面板也会在下一帧更新。

```c
xuiDatePickerSetRadius(date, 6);
xuiDatePickerSetPopupRadius(date, 12);
xuiTagInputSetRadius(tags, 6);
xuiTagInputSetTagRadius(tags, XUI_RADIUS_CAPSULE);
xuiScrollBarSetThumbRadius(scroll, XUI_RADIUS_CAPSULE);
```

- `Tabs` 只在远离内容区的两个角应用半径。选中页签与内容区连通，其余页签共用内容区的边框。改变半径不影响页签的位置和命中范围。
- `MsgBox` 使用自身窗口的 `window.radius`。设置 `Toast` 的半径会更新同一管理器当前显示的通知和后续通知。
- `CheckCard` 在圆角模式下用圆形勾选标记，直角模式保留三角角标。`Carousel` 的指示器底色跟随容器半径。
- 圆角作用于内置绘制。自定义页面、贴图或子控件铺满容器时仍有矩形裁剪区。需要保留背景弧线时，为内容留出内边距。日期格、表格和属性表单元格不参与圆角绘制。

### ScrollBar 完整模式

完整模式的两端按钮共用一个半径和一种箭头。默认保留直角和实心三角形。可以单独切换按钮、滑块和轨道的外观，按钮的矩形命中区和长按重复行为保持不变。

```c
xuiScrollBarSetMode(scroll, XUI_SCROLLBAR_MODE_FULL);
xuiScrollBarSetButtonMode(scroll, XUI_SCROLLBAR_BUTTONS_ON);
xuiScrollBarSetButtonRadius(scroll, XUI_RADIUS_CAPSULE);
xuiScrollBarSetArrowStyle(scroll, XUI_SCROLLBAR_ARROW_CHEVRON);
xuiScrollBarSetTrackRadius(scroll, XUI_RADIUS_CAPSULE);
xuiScrollBarSetThumbRadius(scroll, XUI_RADIUS_CAPSULE);
```

- `xuiScrollBarSetButtonRadius(scroll, 4)` 使用小圆角。将按钮底色设为透明，例如 `xuiScrollBarSetButtonColors(scroll, 0, 0x587291ff)`，常态只显示箭头，悬停和按下时显示底色。
- 非继承的 Int 样式 `scrollbar.arrow.style` 接受 `XUI_SCROLLBAR_ARROW_TRIANGLE` 或 `XUI_SCROLLBAR_ARROW_CHEVRON`。可见按钮边长小于 12 个逻辑像素时，折线箭头暂时按三角形绘制。`xuiScrollBarGetArrowStyle` 仍返回实例设置。
- 悬停和按下的配色复用 `xuiScrollBarSetColors` 的悬停色和按下色。按下时根据底色亮度选择黑色或白色箭头。Compact 模式和关闭按钮时不绘制两端按钮。

### 外观回归

在 Windows PowerShell 中运行以下命令可生成 4 张直角与圆角对照图、四向页签预览图和滚动条预览图。默认使用微软雅黑。参数 `-Dpi` 支持 100、125、150、200。测试逐项检查 20 种控件的 28 个半径设置，比较缓存重绘、样式覆盖与移除、恢复直角后的像素。输出位于所选 SDK 目录下的 `xui-extended-<缩放百分比>-<序号>.png`。滚动条预览图以 `-scrollbar.png` 结尾，展示横向、纵向和不同按钮状态。四向预览图以 `-tabs.png` 结尾，测试会轮换选中页签并比对圆角和直角下的接缝像素。

```powershell
python tools/build/build.py default build/xui-lite --define XGE_ENABLE_SHAPE_EX=0 --define XGE_ENABLE_SVG=0 --define XGE_ENABLE_EMOJI=0
./tests/xui/run_extended_radius.ps1 -Sdk build/xui-lite -Dpi 100
```

## 控件选择

| 类别 | 代表控件 |
| --- | --- |
| 基础内容 | Label、Button、Image、Hyperlink、Separator、Progress。 |
| 输入和编辑 | Input、NumericInput、TextEdit、CodeEdit、TagInput、ColorPicker、DatePicker。 |
| 容器和布局 | Panel、Page、Canvas、ScrollView、SplitLayout、Tabs、Accordion、Window、DockPanel。 |
| 数据展示 | ListView、TreeView、TableView、TableGrid、PropertyGrid、Chart、TimelineView。 |
| 弹出与反馈 | Popup、Menu、MenuBar、ComboBox、Cascader、MsgBox、MsgTip、Toast、FileDialog。 |
| 专用控件 | FlowGraph、Workflow、Terminal、QRCode、VirtualJoystick、InventoryGrid。 |

每种控件都有同名的 `examples/xui/xui_*` 可运行范例。范例比开发期设计文档更适合作为组合控件、样式和事件处理的参考。

Terminal 的缓冲区、VT/TUI 输入、ConPTY、查找和性能约定见 [XUI Terminal 使用指南](TERMINAL.md)。

## 布局、事件与绘制

- 使用公开 layout、style 和 widget API 描述控件尺寸、间距、对齐和可见性；不要直接写入私有控件数据。
- `ROW`/`COLUMN` 使用刚性 Stack 模型：固定和内容尺寸不因父空间不足而压缩，`FILL` 只分配正的剩余空间，空间为负时该 Fill 项在本次布局中折叠。基础容器默认裁剪溢出内容。
- `FLOW` 是内容排版模型，负责换行，并仅按显式 `grow`/`shrink` 权重进行行内伸缩；需要弹性变形时应使用 Flow，而不是依赖 Row/Column 改写控件申请尺寸。
- 滚动控件的外部期望尺寸由 viewport 决定，滚动内容范围只参与内部滚动模型和滚动条计算。`ScrollFrame`、`ScrollView` 与 `Canvas` 可通过 `SetViewportHint` 设置内容尺寸未被父布局约束时的默认视口；自定义复合控件可用 `xuiWidgetSetMeasureContainment` 按轴阻止内部子树尺寸向父布局传播。
- `MessageList` 的消息总高度属于内部虚拟内容范围，不参与父布局测量；追加、折叠或清空消息不会改变 MessageList 的外部申请尺寸。
- 事件通过 context 分发，并遵守焦点、捕获、弹出层与模态层的规则。输入控件需使用 XUI 的文本、剪贴板和 IME 入口，而非绕过控件状态直接修改内部文本。
- Window、Popup、Menu、Toast 等需要浮层语义的组件应通过其专用创建 API 使用，而不是作为普通 child 模拟。
- 接入现有图形资源前请核对 [资源组与句柄生命周期](../xui-resource-ownership.md)。

### 测量缓存与交互失效

Label 在控件内保留最近四组约束的尺寸结果，避免父布局和实际排版宽度交替时重复整形。缓存只保存尺寸，不持有额外的文本布局或绘制表面；文本、字体、换行、行段间距、DPI 或显式测量失效都会重新测量，失败结果不会进入缓存。颜色变化只需要重绘。

CodeEdit 的光标和选择更新刷新绘制及 IME 锚点；文本编辑和实际几何变化仍通过原有路径触发布局。拥有布局回调的容器平移等尺寸子控件时，不把排版位置重新当作测量输入，滚动仍更新世界坐标、命中测试和损伤区域。

`tests/xui/build_help_interaction_test.bat` 验证多约束缓存、字体与 DPI 失效、失败重试、回调重入、滚动、光标、IME 和宽度重排；应与 Label、CodeEdit、ScrollView 及布局测试一并运行。

## 建议的入门顺序

1. `examples/xui/xui_button` 演示上下文、字体、绘制目标和按钮。
2. `examples/xui/xui_toggle` 和 `examples/xui/xui_layout` 演示开关和布局。
3. `examples/xui/xui_label`、`examples/xui/xui_input`：系统字体 `AUTO` 与应用字体 `DISABLED` 两种初始化方式。
4. `examples/xui/xui_textedit`：输入、剪贴板和 IME。
5. `examples/xui/xui_window`、`examples/xui/xui_dockpanel`：浮层和桌面式布局。
6. 选择业务控件范例并结合 `tests/xui/` 的相应回归测试验证集成。
