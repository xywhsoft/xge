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
| HotKeyInput | `xuiHotKeyInputSetRadius` | `hotkey.input.radius` |
| CurveEditor | `xuiCurveEditorSetRadius` | `curve.editor.radius` |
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

## Transfer、MultiSelect、TreeSelect 与 DiffView

[构建配置示例](../../examples/xui/xui_choices_diff/main.c) 将平台、配置和模块的选择写入预览文本，底部实时对照上次构建的内容。运行 `examples\xui\xui_choices_diff\build.bat` 后打开 `build\xui_choices_diff.exe`，附加 `dark` 参数切换为深色。 按 F6 在左右对照和统一视图之间切换。

### 选择控件

Transfer 和 MultiSelect 共用 `xui_choice_item_t`。每项使用唯一的非负 ID，控件复制传入的文字，过滤和移动不改变 ID。替换整组数据时，以新数组的 `bSelected` 为准。禁用项保留传入状态，清空和批量移动都会跳过它们。

```c
xui_choice_item_t os[] = {{10,"Windows",0,1}, {20,"Linux",0,0}, {30,"macOS",0,0}};
xui_multi_select_desc_t desc = {
    .iSize = sizeof(desc), .arrItems = os, .iItemCount = 3,
    .iMaxSelected = 2, .bSearchable = XUI_ENABLE_INPUT, .sPlaceholder = "选择平台"
};
xui_widget platforms;
int rc = xuiMultiSelectCreate(ui, &platforms, &desc);
```

- **Transfer** 左边为候选项，右边为目标项。勾选仅作标记，`xuiTransferMove(w, 1, 0)` 将左侧匹配筛选条件的已勾选项移入右侧，最后一个参数为 1 时移动所有匹配项。第二个参数为 0 时反向移动。双击单项也可移动。`xuiTransferCopyTargetIds` 和 `xuiMultiSelectCopySelectedIds` 按原始顺序写入最多指定容量个 ID，返回总数。传入 `NULL, 0` 可先查询容量。
- **MultiSelect** 连续点击或用方向键配合空格勾选。可点击标签上的叉号移除，放不下的选项显示为 `+N`。`iMaxSelected` 为 0 时不限数量。关闭弹层不会撤销已确认的勾选。
- **TreeSelect** 使用 TreeView 的节点描述，根节点的 `iParent` 为 -1，父节点排在子节点前，允许选择的节点设置 `bEnabled = 1`。这是单选控件，`bLeafOnly` 限定叶节点，`bShowPath` 显示完整路径。方向键移动预选，回车确认，Esc 放弃预选。筛选保留祖先，清空筛选恢复展开状态。`SetNodes` 在相同 ID 仍可选时保留选择，`GetSelected` 无选择时返回 -1。

三个控件的 `SetFilter` 均可独立使用，按子串匹配，ASCII 字母忽略大小写。设置 `bSearchable` 需要启用 Input，可通过 `GetSearchInput` 配合 `xuiInputSetPlaceholder` 设置搜索提示。默认使用矩形，`fRadius` 或 `SetRadius` 控制外观。列表行保持矩形。内部列表、树、输入框和弹层由外层控件管理，应用通过外层接口修改数据和选择。

### DiffView 文本对照

`xuiDiffViewCreate` 复制 UTF-8 文本，`xuiDiffViewSetTexts` 整体更新左右内容。只读视图默认左右对齐，`xuiDiffViewSetMode(w, XUI_DIFF_UNIFIED)` 将修改区显示为先删除、后插入。两栏共用一份虚拟行列表。聚焦列表后用 F7 和 Shift+F7 循环定位后一处或前一处差异，左右方向键同步平移两栏，Home 恢复水平起点。

- CRLF、LF 和 CR 都表示换行，末尾换行产生末尾空行。空文本为零行。启用 `SetIgnoreWhitespace` 时比较忽略空格和制表符，显示保留原文。
- `GetRow` 和 `GetHunk` 的索引从 0 起。原文行号从 1 起，空侧为 0 和 NULL。相同行的 `iHunk` 为 -1。左右并排时，替换行去除公共前后缀，标出 UTF-8 字节区间 `[start, end)`。返回的字符串借用至下次重建或控件销毁。
- 匹配先排除相同前后缀，再用 Myers 算法。中间两侧都有内容且插入与删除合计超过 1536 行时，保留公共前后缀，中间合为一块，`xuiDiffViewIsCoarse` 返回 1。单侧纯增删无需搜索。

四个控件的 `SetOnChange` 回调仅在用户改变值或对照行选择时触发。程序主动设置不回调。支持带所有权的 `SetOnChangeOwned`。

### 构建和验证

默认配置启用这四个控件，均无需 ShapeEx。Transfer 依赖 ListView 和 Button，MultiSelect 依赖 ListView 和 Popup，TreeSelect 依赖 TreeView 和 Popup，DiffView 只依赖 ListView。以下命令在精简配置下测试四个控件，并生成明暗主题、弹层和统一视图截图。

```powershell
python tools/build/build.py ui-min build/choice-min --define XGE_ENABLE_SHAPE_EX=0 --define XGE_ENABLE_SVG=0 --define XGE_ENABLE_EMOJI=0 --define XUI_ENABLE_SCROLLBAR=1 --define XUI_ENABLE_SCROLL_FRAME=1 --define XUI_ENABLE_SCROLL_VIEW=1 --define XUI_ENABLE_POPUP=1 --define XUI_ENABLE_LIST_VIEW=1 --define XUI_ENABLE_TREE_VIEW=1 --define XUI_ENABLE_TRANSFER=1 --define XUI_ENABLE_MULTI_SELECT=1 --define XUI_ENABLE_TREE_SELECT=1 --define XUI_ENABLE_DIFF_VIEW=1
powershell -NoProfile -ExecutionPolicy Bypass -File tests/xui/run_choices_diff.ps1 -Sdk build/choice-min
```

## TreeGrid 树形表格

[场景层级示例](../../examples/xui/xui_treegrid/main.c) 用一列显示父子关系，其余列显示类型、三角面数、材质和渲染层。运行 `examples\xui\xui_treegrid\build.bat` 后打开 `build\xui_treegrid.exe`，附加 `dark` 参数可查看深色主题。

```c
const xui_table_view_column_t columns[] = {
    {.sTitle = "名称", .fWidth = 220},
    {.sTitle = "数量", .fWidth = 96, .iType = XUI_TABLE_CELL_TYPE_INT,
        .iAlign = XUI_TEXT_ALIGN_RIGHT}
};
const char* group[] = {"建筑", ""};
const char* item[] = {"灯塔", "2"};
const xui_tree_grid_node_t nodes[] = {
    {.iId = 10, .iParent = -1, .arrCells = group, .iCellCount = 2, .bExpanded = 1},
    {.iId = 11, .iParent = 10, .arrCells = item, .iCellCount = 2}
};
xui_tree_grid_desc_t desc = {
    .iSize = sizeof(desc), .arrColumns = columns, .iColumnCount = 2,
    .arrNodes = nodes, .iNodeCount = 2, .fIndent = 18
};
xui_widget grid;
int rc = xuiTreeGridCreate(ui, &grid, &desc);
if (rc == XUI_OK) {
    xuiWidgetAddChild(root, grid);
    xuiWidgetSetRect(grid, (xui_rect_t){12, 12, 320, 240});
}
```

### 节点与列

- 节点 ID 非负且唯一，根节点的父 ID 为 `-1`。导入顺序决定同级的原始顺序，允许子节点先于父节点出现。重复 ID、未知父 ID 和环会导致导入失败，原数据保留。
- 控件复制列标识、标题和 UTF-8 单元格文本。列的绘制、格式化回调及用户指针沿用 TableView 的借用规则。`GetCellText` 的返回值仅在该单元格变更或节点集合变更前有效。
- 使用 `SetNodes` 批量装载，`SetNodes(grid, NULL, 0)` 清空。`AddNode` 和 `RemoveNode` 用于单次变更，会重建数据，移除节点时同时移除其子树。频繁更新数值可用 `SetCellText`。改变列数前先清空节点。
- `iTreeColumn` 指定可见文本列，默认第一列。列索引从 0 开始。默认整行选择，`bCellSelection` 启用单元格选择。树列为每层保留缩进，列宽不足时优先保留箭头和名称。各列使用矩形网格，独立调整列宽。
- `GetVisibleCount` 统计展开后的全部行。`GetVisibleIndex` 和 `GetVisibleNode` 在节点 ID 与行号之间转换。只有视口附近的行参与绘制。`GetCellRect`、`HitTest` 使用 TreeGrid 局部坐标。

### 交互与编辑

点击箭头或双击分支名称展开和折叠。整行选择或树列聚焦时，右方向键展开分支或进入首个可选子节点，左方向键折叠或返回父节点。Enter、空格切换分支，上下方向键和翻页键沿可见行移动。`SetSelected` 和 `EnsureVisible` 会打开目标的祖先，折叠选中项所在分支时选择回到最近的可选祖先。

点击表头只在同级内排序，子树随父节点移动。数值列按数字比较，其他列按 UTF-8 字节序比较，相同值保持导入顺序。`xuiTreeGridSetSort(grid, -1, 0)` 恢复原顺序。排序和编辑通过节点 ID 保持选择。

默认只展示数据。需要编辑时启用 `XUI_ENABLE_TABLE_GRID`，创建时设置 `bEditable = 1`。默认双击普通单元格或按 F2 编辑，整行模式下 F2 编辑树列。也可用 `BeginEdit(grid, id, column)` 定位编辑器。`EndEdit(grid, 1)` 提交，`EndEdit(grid, 0)` 取消。编辑期间替换节点、排序和调整展开状态等操作会返回 `XUI_ERROR_BUSY`。修改当前排序列后在编辑器关闭后的更新阶段重新排序。

`SetOnEvent` 或 `SetOnEventOwned` 接收用户选择、展开、排序、编辑和激活事件。回调中的节点参数是稳定 ID，行选择的列号为 `-1`。程序直接设置选择和展开状态不会发送用户事件。通过 `GetTableView` 借用内部表格设置字体、颜色、滚动条、列宽和右键菜单。请保留其数据源、合并策略、列结构、选择和排序回调。可编辑模式下也可通过 `GetTableGrid` 配置编辑器，需保留数据写回及校验回调。

### 精简构建和验证

TreeGrid 只要求 TableView 及其滚动组件。下列配置可独立运行展示模式，不需要 TreeView、TableGrid、ShapeEx 或 SVG。Windows 下的测试脚本会运行原生回归，并生成明暗两套主题在四种 DPI 下的截图。

```powershell
python tools/build/build.py ui-min build/tree-min --define XUI_ENABLE_TREE_GRID=1 --define XUI_ENABLE_TABLE_VIEW=1 --define XUI_ENABLE_SCROLL_FRAME=1 --define XUI_ENABLE_SCROLLBAR=1 --define XGE_ENABLE_SHAPE_EX=0 --define XGE_ENABLE_SVG=0 --define XGE_ENABLE_EMOJI=0
powershell -NoProfile -ExecutionPolicy Bypass -File tests/xui/run_tree_grid.ps1 -Sdk build/tree-min
```

## 快捷键、曲线和进度指示器

[四控件示例](../../examples/xui/xui_editors_indicators/main.c) 可直接录入快捷键、编辑粒子透明度、切换插值。示例将同一个采样值传给三个进度控件。Windows 下运行 `examples\xui\xui_editors_indicators\build.bat`，然后打开 `build\xui_editors_indicators.exe`。传入 `dark` 可查看深色主题。

| 控件 | 构建开关 | 默认外形 |
| --- | --- | --- |
| HotKeyInput | `XUI_ENABLE_HOTKEY_INPUT` | 184 × 30，文本，直角 |
| CurveEditor | `XUI_ENABLE_CURVE_EDITOR` | 320 × 180，线性插值，直角 |
| Loading | `XUI_ENABLE_LOADING` | 24 × 24，旋转圆弧 |
| CircularProgress | `XUI_ENABLE_CIRCULAR_PROGRESS` | 64 × 64，平头环形，范围 0～100 |

四个开关在 `ui-min` 中默认关闭，可以单独开启。它们只用基础 Shape、网格和文字，不需要 ShapeEx 或 SVG。可用以下命令构建四个控件并运行原生回归和截图。

```powershell
python tools/build/build.py ui-min build/four-min --define XGE_ENABLE_SHAPE_EX=0 --define XGE_ENABLE_SVG=0 --define XUI_ENABLE_HOTKEY_INPUT=1 --define XUI_ENABLE_CURVE_EDITOR=1 --define XUI_ENABLE_LOADING=1 --define XUI_ENABLE_CIRCULAR_PROGRESS=1
powershell -NoProfile -ExecutionPolicy Bypass -File tests/xui/run_editors_indicators.ps1 -Sdk build/four-min
```

### HotKeyInput

```c
xui_widget input;
xui_hotkey_input_desc_t desc = {
    .iSize = sizeof(desc), .iDisplayMode = XUI_HOTKEY_INPUT_KEYCAPS,
    .tValue = {'P', XUI_MOD_CTRL | XUI_MOD_SHIFT}
};
xuiHotKeyInputCreate(ui, &input, &desc);
xuiHotKeyInputSetRadius(input, 6);
```

点击输入区或聚焦后按 Enter 开始录制。单按修饰键只预览，主键按下时锁定组合。Esc 取消，Backspace 或清除按钮提交空绑定，Tab 和 Shift + Tab 保留焦点导航。只读、禁用、隐藏和失焦会停止录制。逻辑键范围与 XUI 键盘事件一致，包含可打印 ASCII、导航键和 F1～F25。系统拦截且未送达应用的组合键无法录制。

`SetValidator` 可根据宿主命令作用域拒绝候选，并写入错误原因。冲突时 `GetValue` 仍返回旧值，`GetDisplayText` 显示候选，`GetError` 返回原因。通过校验且值有变化时调用 `SetOnChanged` 注册的回调。宿主按需使用 `xuiHotKeyRegisterCommand` 或 `xuiCodeCommandMapBind` 应用绑定。程序调用 `SetValue` 和 `Clear` 不触发校验和变更回调。设置页可先保留草稿。录制期间控件会消费按键，应用自己的游戏输入也应尊重 XUI 的消费结果。

### CurveEditor

```c
xui_curve_key_t keys[] = {
    {1, 0.0f, 0.0f, 0, 2}, {2, 0.4f, 1.0f, 0, 0}, {3, 1.0f, 0.0f, -2, 0}
};
xui_curve_editor_desc_t desc = {
    .iSize = sizeof(desc), .iPreset = XUI_CURVE_PRESET_PARTICLE,
    .iInterpolation = XUI_CURVE_HERMITE, .pKeys = keys, .iCount = 3
};
xui_widget editor;
xuiCurveEditorCreate(ui, &editor, &desc);
xuiCurveEditorSetSnap(editor, 0.01f, 0.05f);
xuiCurveEditorSetSelectedKey(editor, 2);
float value = xuiCurveEditorEvaluate(editor, 0.5f, 0.0f);
```

- 关键点按时间严格递增。导入会复制数组，非零 ID 必须唯一，零 ID 自动分配。用 `CopyKeys` 读取当前数组，用 ID 修改或删除。批量导入失败时原数据保持不变。
- 支持 `XUI_CURVE_STEP`、`XUI_CURVE_LINEAR` 和 `XUI_CURVE_HERMITE`。在阶梯跳变处取新值，曲线外保持端点值，空曲线返回传入的默认值。Hermite 切线是值随时间的变化率。粒子预设限制 8 点、时间 0～1，不链接粒子模块。应用导出时逐字段复制时间、值和两个斜率，编辑器 ID 不进入运行时关键点。
- 默认视口为 0～1。通用模式用 `SetLimits` 限制编辑范围，`SetView` 只变更显示区域。吸附步长设为 0 可关闭。双击空白添加点，Delete 删除，Page Up/Down 切换选中点，方向键移动，Shift 加速。拖动橙色手柄调节斜率，`SetLinkedTangents(editor, 0)` 允许两侧独立调整。
- 滚轮以指针为中心缩放，中键拖动平移，Home 适应整条曲线。外部时间轴可用 `SetCursorTime` 同步游标。时间单位由应用决定，动画帧和秒需要在应用侧换算。
- `SetOnEdit` 接收用户编辑快照。拖动发出 BEGIN、PREVIEW，最后发出 COMMIT 或 CANCEL。Esc 和捕获丢失会回滚。新增、删除和键盘微调直接发送 COMMIT，宿主可在 COMMIT 阶段记一条撤销记录。回调内要保留数据请复制快照。拖动期间修改关键点或视口会返回 `XUI_ERROR_BUSY`。

### Loading 和 CircularProgress

```c
xui_widget busy, meter;
xuiLoadingCreate(ui, &busy, NULL);
xuiLoadingSetMode(busy, XUI_LOADING_DOTS);
xuiCircularProgressCreate(ui, &meter, NULL);
xuiCircularProgressSetValue(meter, 68);
xuiCircularProgressSetTextTemplate(meter, "%.0f%%");
xuiCircularProgressSetCap(meter, XUI_CIRCULAR_PROGRESS_CAP_ROUND);
```

Loading 默认 0.95 秒一圈。圆弧按 30 Hz 推进，点阵按 8 个相位更新。暂停用 `SetRunning(busy, 0)`，停止时保留画面，隐藏时不主动请求帧。两种指示器默认不拦截指针，遮罩、任务状态和取消操作由应用管理。

CircularProgress 与 Progress 共用范围归一化、限幅和模板格式。0 弧度在十二点，正角度顺时针，`SetClockwise` 控制填充方向。设置 `XUI_CIRCULAR_PROGRESS_PIE` 可显示扇形，适合叠在技能图标上。中心文字放不下时自动隐藏，无障碍节点仍提供数值。可以用 `SetColors` 传入透明轨道。样式名为 `circular.progress.track.color`、`circular.progress.fill.color`、`loading.track.color` 和 `loading.fill.color`。点阵只使用填充色。

## 控件选择

| 类别 | 代表控件 |
| --- | --- |
| 基础内容 | Label、Button、Image、Hyperlink、Separator、Progress、CircularProgress、Loading。 |
| 输入和编辑 | Input、NumericInput、TextEdit、CodeEdit、TagInput、ColorPicker、DatePicker、HotKeyInput、CurveEditor。 |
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
