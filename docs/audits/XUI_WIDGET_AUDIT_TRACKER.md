# XUI 逐控件审计清单

以 [`include/xui_config.h`](../../include/xui_config.h) 的组件开关为清单，并纳入基础 `Widget`。`DOCUMENT` 和 `FIND` 是共享模块，分别连同实际 UI 消费者核查；WindowFrame 等内部部件归到对应公开控件。`INCREMENTAL_VERIFY` 是诊断开关，不是控件。

- **待查**：尚未为本轮目标建立足够证据，不表示旧审计没有覆盖。
- **专项**：有可复查的专项结果，尚不能结案。测试入口只是开始核查的地方，不代表已通过。
- **验收**：需要记录已检查的交互、几何与状态、生命周期、可访问性、性能与重复代码，以及不适用项的理由；附提交、复现或针对性测试结果。没有缺陷也须说明证据。性能修复优先用稳定的操作量或分配量作门槛。
- 功能增强只接受 Win32 SDK 控件或主流 DirectUI 框架普遍具备的能力。既有专用控件仍要审计正确性和效率。

测试列为 `tests/xui/build_<名称>_test.bat` 的 `<名称>`。每个 `XUI_ENABLE_` 宏的后缀对应一行，基础控件单列为 `WIDGET`。

| 组件 | 状态 | 测试入口 |
| --- | --- | --- |
| `WIDGET` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十二批布局中的指针事件和过期交互目标) | `widget`, `input --layout-pointer` (命中测试中的布局与嵌套取消), `state_event`, `callback_lifetime`, `drag_drop`, `cache_transition`, `render_schedule`, `run_control_pointer_chord_test.ps1 -Win32`, `xui_inventory_grid_win32_context_test` (共享菜单键优先级、重复和回调换焦) |
| `BUTTON` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第二十五批基础按钮链接与选择控件) | `run_button_hyperlink_audit.ps1 -NativeSmoke`, `native_accessibility`, `run_control_pointer_chord_test.ps1 -Win32`, `default_font_controls` |
| `CHECKBOX` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第二十五批基础按钮链接与选择控件) | `run_choice_controls_audit.ps1`, `run_control_pointer_chord_test.ps1 -Win32`, `default_font_controls` |
| `CHECK_CARD` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第五十六批切换通知滚轮与键盘交互) | `check_card`, `check_card_focus` (离屏像素), `run_choice_controls_audit.ps1`, `native_accessibility --check-card-events` (属性通知、禁用、显隐、旧按压和旧句柄), `run_control_pointer_chord_test.ps1 -Win32` |
| `RADIO` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第五十九批单选焦点输入法与原生菜单动作) | `run_choice_controls_audit.ps1` (聚焦资格、构造分配、缓存及混合组), `native_accessibility`, `run_control_pointer_chord_test.ps1 -Win32` |
| `RADIO_GROUP` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第五十九批单选焦点输入法与原生菜单动作) | `run_choice_controls_audit.ps1` (正反向 Tab、512 项暖态开销、构造故障), `native_accessibility`, `run_control_boundary_audit.ps1 -Test radio_group_attach_failure` |
| `TOGGLE` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第二十五批基础按钮链接与选择控件) | `run_choice_controls_audit.ps1`, `run_control_pointer_chord_test.ps1 -Win32`, `default_font_controls` |
| `LABEL` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第二十一批共享内边距与绘制缓存) | `label`, `text_consumer_display`, `text_dpi`, `accessibility`, `default_font_controls` |
| `HYPERLINK` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第二十五批基础按钮链接与选择控件) | `run_button_hyperlink_audit.ps1 -NativeSmoke`, `text_consumer_display`, `run_control_pointer_chord_test.ps1 -Win32`, `default_font_controls` |
| `IMAGE` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第二十一批共享内边距与绘制缓存) | `image`, `image_icon_pixel`, `run_image_qrcode_audit.ps1` |
| `QRCODE` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第二十一批共享内边距与绘制缓存) | `qrcode`, `run_image_qrcode_audit.ps1` |
| `SEPARATOR` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第二十一批共享内边距与绘制缓存) | `separator` (含 `--native`), `widget`, `callback_lifetime` |
| `PROGRESS` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第四十批原生按键来源与控件补验) | `progress` (含无裁剪文字、回调重入、同像素及祖先缓存), `indicator_pixel`, `native_accessibility` (含 `--progress`), `default_font_controls`, 托管 `xui_owned_surfaces_test` |
| `STEP_BAR` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第二十一批共享内边距与绘制缓存) | `step_bar`, `accessibility`, `default_font_controls` |
| `SLIDER` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第三十七批滑块无障碍容器缓存与键盘复合控件) | `slider`, `slider_pixel`, `slider_capture_boundary`, `slider_accessibility`, `native_accessibility` (含 `--sliders`) |
| `RANGE_SLIDER` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第三十八批虚拟条目通知与捕获边界) | `range_slider`, `slider_pixel`, `slider_capture_boundary`, `slider_accessibility`, `native_accessibility` (含 `--sliders`、`--range-values`) |
| `INPUT` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第六十批输入法交接隐藏列标题捕获与提示计时) | `input_widget`, `input_widget_lifetime`, `edit_contract` (失焦先结束组合再提交), `ime_focus_handoff` (已排队预编辑、重入、队列分配失败), `text_input_large_perf`, `default_font_controls` |
| `NUMERIC_INPUT` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第五十批弹层原生对象生命周期与数值通知) | `numeric_input`, `numeric_input_font_geometry`, `numeric_input_resources` (构造、格式化、编辑、重绘与捕获回滚), `numeric_input_win32_accessibility` (数值、文本、范围、步长、只读和重入), `style_basic_input`, `edit_contract`, `default_font_controls`, `run_control_boundary_audit.ps1 -Test numeric_input_repeat_stop` |
| `TAG_INPUT` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第五十二批原生选择通知与编辑状态回滚) | `tag_input` (含捕获、重入销毁、模拟 IME、重绘故障和虚拟 DPI), `tag_input_win32_accessibility`, `edit_contract`, `tag_step_default_font`, `composite_controls_audit` |
| `TEXT_EDIT` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十一批键盘菜单停靠点击与只读编辑) | `text_edit` (纵向滑块捕获与布局), `run_text_edit_round71_audit.ps1` (选区实际命中、通知、只读 IME), `text_edit_display`, `text_edit_lifetime` (恢复静态构建), `text_input_large_perf`, `default_font_controls`, `native_editor_font` |
| `CODE_EDIT` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十一批键盘菜单停靠点击与只读编辑) | `code_edit` (带内边距的双轴滑块、空白边栏和折叠命中、只读 IME), `code_edit_padding` (正文、边栏、诊断和 minimap), `code_edit_long_line`, `code_edit_large_perf`, `style_code_edit`, `default_font_controls`, `native_editor_font` |
| `TERMINAL` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十批终端重排保存文件与集合选区) | `terminal`, `terminal_history_memory`, `terminal_interaction_audit`, `run_terminal_viewport_hit_audit.ps1` (非整行滚动、网格空白和捕获；`-ResizeSelection` 核查重排、复制及释放), `terminal_large_perf`, `default_font_controls`, `native_editor_font` |
| `FIND` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第三十三批文档查找表格编辑与标签) | `find`, `code_find_session`, `build_document_demo_find_test.py`, `default_font_controls` |
| `DOCUMENT` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七批通知查找文档与虚拟控件) | `document`, `document_audit`, `document_context`, `document_scale` |
| `DOCUMENT_VIEW` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第十二批集合裁剪与编辑文件对话框专项) | `document_audit`, `document_view_portability`, `document_renderer`, `document_accessible_text` |
| `DOCUMENT_EDITOR` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第三十三批文档查找表格编辑与标签) | `document_audit`, `document_editor`, `build_document_editor_suite.py`, `build_document_demo_find_test.py`, `document_native_clipboard`, `native_accessibility_xge` |
| `BREADCRUMB` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第二十八批组合控件默认字体) | `breadcrumb`, `chart_breadcrumb_keyboard`, `default_font_controls`, `native_accessibility` |
| `PANEL` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第四十五批滚动命中原生边界与对话控件) | `panel`, `panel_round42` (含折叠时的原生 UIA、命中、捕获及测量), `panel_font_failure`, `panel_font_pixel`, `run_panel_font_fault_audit.ps1 -InjectAllocationFailure`, `style_containers`, `callback_lifetime`, `default_font_controls` |
| `CANVAS` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第六十九批编辑器空白边栏列表菜单摇杆中心与画布) | `canvas`, `canvas_win32` (滚轮、捕获、实测像素与缩放裁剪、双轴无障碍动作), `native_accessibility --scroll-frame`, `scroll_pixel`, `state_event`, 托管 `xui_owned_canvas_test` |
| `PAGE` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第三十九批分页极值弹层按键与滚动捕获) | `page` (含 `INT_MAX` 和固定条目容量), `page_carousel_win32`, `focus_visibility`, `native_accessibility` |
| `CAROUSEL` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第四十三批活动页无障碍与字体故障恢复) | `carousel`, `page_carousel_win32` (含内边距命中、子项与捕获), `carousel_win32_accessibility` (含原生活动页遍历、保留句柄及命中), `native_accessibility`, 托管部件与字体测试 |
| `ACCORDION` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第四十五批滚动命中原生边界与对话控件) | `accordion` (含热测量和分配回滚), `accordion_win32_accessibility` (含跨进程展开通知、节点身份和真实子控件裁剪), `native_accessibility`, `composite_controls_audit` |
| `SPLIT_LAYOUT` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md) | `split_layout`, `split_layout_pixel` |
| `TABS` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第四十三批活动页无障碍与字体故障恢复) | `tabs`, `run_tabs_win32_audit.ps1` (含滚轮路由与丢失抬起), `tabs_win32_accessibility` (含结构重入、滚入和内容遍历), `tabs_default_font`, 托管部件与字体测试 |
| `WINDOW` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第六十七批toast-可见上限窗口按钮消息提示与物品格焦点) | `window` (旧失捕、构造配额、Chrome 暖态与标题栏显隐的分配失败), `run_window_caption_visibility_audit.ps1` (按压、显隐分配故障和重开), `window_win32`, `window_pixel`, `native_accessibility`, `default_font_controls` |
| `DOCK_PANEL` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十二批布局中的指针事件和过期交互目标) | `dock_panel`, `dock_panel_autohide_interaction` (收起、换窗格和重开时的捕获), `run_dock_panel_round71_audit.ps1` (底层首次按下、无布局帧时的首次移动), `dock_panel_pixel`, `default_font_controls` |
| `SCROLLBAR` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第四十批原生按键来源与控件补验) | `scrollbar`, `scrollbar_win32` (含捕获映射和两轴键盘), `scroll_frame`, `scroll_pixel`, `native_accessibility` (含 `--scrollbar-drag`) |
| `SCROLL_FRAME` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第五十八批独立滚动容器列表与消息框) | `scroll_frame`, `scroll_frame_win32` (双轴、Shift+滚轮、坐标、键盘和捕获), `scroll_frame_resources` (构造、双轴分配与 10,000 子控件暖态预算), `native_accessibility --scroll-frame`, `scroll_pixel`, `run_control_boundary_audit.ps1 -Test scroll_nested_thumb_drag` |
| `SCROLL_VIEW` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第四十六批滚动平移与输入资源边界) | `scroll_view`, `scroll_view_win32` (含焦点后待布局、滚轮、嵌套捕获和部分可见滑块), `scroll_view_resources` (构造回滚和大内容平移), `scroll_view_translation` (裁剪、像素、通知和重入), `scroll_pixel`, `focus_visibility`, `native_accessibility`, `run_control_boundary_audit.ps1 -Test scroll_nested_thumb_drag` |
| `LIST_VIEW` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十二批布局中的指针事件和过期交互目标) | `list_view` (含 `--keyboard-audit`、行启用状态变更时的焦点和范围选区), `list_virtual`, `list_virtual_owned`, `native_accessibility` (含 `--list-focus`), `run_list_view_audit.ps1 -NativeSmoke` (键盘菜单焦点、滚入和捕获回调换源、UIA SetFocus) |
| `TREE_VIEW` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十一批键盘菜单停靠点击与只读编辑) | `tree_view` (含展开定位、装饰区命中和拖拽回调重入), `run_tree_view_round68_audit.ps1` (刷新后独立焦点和失效回退), `run_tree_view_round71_audit.ps1` (原生菜单键、焦点滚入及保留选区), `tree_view_scale`, `tree_adapter_lifetime`, `native_accessibility` |
| `TABLE_VIEW` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十一批键盘菜单停靠点击与只读编辑) | `table_view` (含分数行高滚入回归), `table_view_win32` (双轴导航、表头裁剪及分数偏移), `run_table_view_round71_audit.ps1` (键盘菜单锚点、合并单元格和提供者重入), `table_view_column_visibility` (选区、提供者重入、草稿), `table_view_win32_accessibility` (隐藏列、禁用及可见虚拟单元格), `table_view_index`, `table_view_pixel`, `table_provider_lifetime`, `default_font_controls` |
| `TABLE_GRID` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第六十五批菜单栏焦点表格编辑目标图表捕获与通知诊断) | `table_grid`, `run_table_grid_target_audit.ps1` (隐藏列、编辑草稿、提交后重新检查目标), `grid_focus`, `default_font_controls` |
| `PROPERTY_GRID` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十批终端重排保存文件与集合选区) | `property_grid`, `property_grid_editor_transition` (投影切换、无效草稿、改选与提交回调销毁), `grid_focus`, `default_font_controls` |
| `MESSAGE_LIST` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第三十六批列表焦点与装饰区命中) | `message_list` (含辅助标题鼠标回归), `message_list_audit`, `message_list_interaction`, `message_document`, `default_font_controls` |
| `TIMELINE_VIEW` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第六十六批通知事件交付时间轴拖动流程图回调与工具栏台架) | `timeline_view` (含 `--audit`), `run_timeline_playhead_grab_audit.ps1` (边缘抓取、无跳帧、滚动后释放), `timeline_values`, `default_font_controls`, `selection_navigation` |
| `MENU` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十二批布局中的指针事件和过期交互目标) | `menu`, `run_menu_win32_accessibility_audit.ps1` (连接失败边界、Invoke／Toggle、子菜单、禁用及条目重建后的旧句柄), `run_menu_interaction_audit.ps1`, `default_font_controls` |
| `MENUBAR` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第六十五批菜单栏焦点表格编辑目标图表捕获与通知诊断) | `menubar`, `menubar_pixel`, `menubar_win32_navigation` (禁用标题与空白处、对角线保护、原生键盘路由和运行时修改标题后回焦), `run_menu_interaction_audit.ps1`, `default_font_controls` |
| `POPUP` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第五十四批弹层结构通知工具栏重排与图表命中) | `popup` (支持 `--benchmark`), `popup_focus`, `native_popup_matrix`, `run_cascader_win32_events_audit.ps1` (HWND 层的弹层加入、脱离和隐藏), `default_font_controls` |
| `TOOLBAR` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第六十六批通知事件交付时间轴拖动流程图回调与工具栏台架) | `toolbar`, `toolbar_pixel`, `toolbar_win32_audit` (菜单路由、溢出、重排和重入), `run_toolbar_win32_accessibility_audit.ps1` (命令身份、Focus／Invoke／Toggle、More 和回焦), `run_toolbar_win32_startup_audit.ps1` (原生连接故障注入), `default_font_controls` |
| `STATUSBAR` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第四十一批状态测量分区焦点与提示视口) | `statusbar` (含 32 项测量预算与代理重入), `statusbar_win32_accessibility`, `default_font_controls` |
| `COMBOBOX` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第五十九批单选焦点输入法与原生菜单动作) | `combobox` (弹层回焦、选区与超长选项拒绝), `run_combobox_late_failure_test.ps1` (编辑、模式、菜单和受保护旧值), `combobox_win32_activation` (交错按键和回焦连发), `combobox_win32_ime` (排队预编辑、F4、快速切换和回调销毁), `color_picker_win32_accessibility --owner-values`, `popup_focus`, `style_pickers` |
| `CASCADER` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第五十五批原生单选与桌面交互) | `cascader`, `cascader_interaction`, `cascader_win32_activation` (跨焦点按键重复), `cascader_win32_accessibility` (各列、裁剪、滚入和退役), `run_cascader_win32_events_audit.ps1` (跨进程结构、单选操作、批次去重、DPI 和 `-SelectionCost`), `run_cascader_round51_audit.ps1` (构造、替换和资源故障), `style_pickers`, `selection_navigation` |
| `COLOR_PICKER` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第五十一批选择器失败回滚与树节点提交) | `color_picker` (捕获重入、丢失释放、键盘目标), `color_picker_win32_accessibility` (跨进程主控件及字段通知、失效身份、布局计数), `run_color_picker_mutation_fault_audit.ps1` (重绘申请失败及重试), `constructor_retirement`, `style_pickers`, `default_font_controls` |
| `DATE_PICKER` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第四十八批独立值通知选择器故障与图标访问) | `date_picker` (含限值、精度、年月焦点、回调重入和热遍历), `date_picker_resources` (构造、草稿、模式、可空和外观回滚), `date_picker_pixel`, `date_picker_win32_accessibility` (弹层命令、时间字段和跨进程通知), `style_pickers`, `default_font_controls` |
| `ICON_PICKER` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第五十三批原生单选操作与捕获回滚) | `icon_picker`, `icon_picker_audit` (裁剪虚拟绘制、重排与捕获), `icon_picker_resources` (构造、分类替换和回调重入), `run_icon_picker_win32_accessibility_audit.ps1` (原生客户端 `--large` 验证 1,024 项), `run_icon_picker_native_cache_audit.ps1` (缓存、焦点计数及 `-SelectionCost`), `run_icon_picker_win32_events_audit.ps1` (跨进程单选动作与事件), `native_virtual_walk`, `build_icon_picker_formatter_test.ps1`, `style_pickers`, `selection_navigation` |
| `FILE_DIALOG` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十二批布局中的指针事件和过期交互目标) | `file_dialog`, `run_file_dialog_session_test.ps1` (键鼠激活、覆盖确认及按键重复), `run_file_dialog_address_tab_audit.ps1` (正反向 Tab 与非法地址), `run_file_dialog_round70_audit.ps1` (保存文件名、覆盖确认以及打开陈旧条目时的反馈), `default_font_controls` |
| `MSGBOX` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第六十八批被动提示焦点消息框正文与树刷新) | `msgbox`, `msgbox_win32_keyboard` (含原生 UIA 正文和模态动作、默认或取消按钮、按键重复与回焦), `dialog_large_tree_perf`, `default_font_controls` |
| `MSGTIP` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第六十八批被动提示焦点消息框正文与树刷新) | `msgtip` (空视口、多个触点、重开、生命周期与暖态开销), `text_consumer_display`, `run_notification_audit.ps1 -Win32` (具名文本及编辑焦点), `run_toast_win32_notification_audit.ps1 -RequireMsgTip` (进程外播报), Hosted `check_xui_owned_managers.py` |
| `TOAST` | [验收](XUI_WIDGET_AUDIT_2026-11-30.md#第六十七批toast-可见上限窗口按钮消息提示与物品格焦点) | `toast`, `toast_bounds` (可见上限、极小视口、多指针、倒计时和节点枚举预算), `toast_keyboard` (宿主显式聚焦), `text_consumer_display`, `default_font_controls`, `run_toast_win32_notification_audit.ps1 -RequireAnnouncements -RequireInputInvoked` (进程外播报、原生动作、键鼠同帧关闭、缩限及节点退役；`-RequireMsgTip` 补测点击保焦), Hosted `check_xui_owned_managers.py` |
| `CHART` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第六十五批菜单栏焦点表格编辑目标图表捕获与通知诊断) | `chart`, `chart_audit --perf` (绘图区命中、右键、缩放、平移／框选捕获及预热范围查询), `chart_breadcrumb_keyboard` |
| `FLOW_GRAPH` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第八批图表图编辑虚拟输入与原生承载) | `flow_graph_widget`, `flow_graph_scale` |
| `WORKFLOW` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第六十六批通知事件交付时间轴拖动流程图回调与工具栏台架) | `workflow_widget`, `workflow_interaction` (含托管菜单回调替换及重载模型), `workflow_schema`, `workflow_xson` |
| `INVENTORY_GRID` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第七十批终端重排保存文件与集合选区) | `inventory_grid` (含 `win32_context` 菜单锚点), `native_accessibility --inventory-selection` (单选、多选、加入和移出), `run_inventory_grid_audit.ps1 -Profile round67` (槽位可用性、焦点及原有命中/像素), `selection_navigation` |
| `VIRTUAL_JOYSTICK` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第六十九批编辑器空白边栏列表菜单摇杆中心与画布) | `virtual_joystick` (含 `--probe-pixel-neutral`、`--probe-batched-cancel` 与 `--bench`), `drag_drop` |
| `WEBVIEW` | [专项](XUI_WIDGET_AUDIT_2026-11-30.md#第八批图表图编辑虚拟输入与原生承载) | `webview_widget`, `webview_capture`, `webview_disabled` |
