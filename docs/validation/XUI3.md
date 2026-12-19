# XUI 3 直连 XGE 验证记录

本次以 Windows x64 为验证平台。生产渲染代码对应 `d53e53a8`，使用 XGE 的 2D 和文字模块。公开头、源码和生成模板均已去掉旧渲染表。升级涉及结构布局和符号变化，应用需要重新编译。接口示例和迁移步骤见 [XUI 3 迁移说明](../guide/XUI3_MIGRATION.md)。

## 构建与依赖

| 构建 | 文件 | 字节 | 验证结果 |
| --- | --- | ---: | --- |
| GCC 默认 | xge.dll | 10,851,653 | 公开接口、离屏像素、资源、缩放、UIDesign |
| GCC 默认控件，关闭 ShapeEx、SVG、Emoji | xge.dll | 8,941,859 | 相同控件测试与千控件对照 |
| GCC ui-min 加五个控件 | xge.dll | 3,652,415 | 精简配置离屏测试 |
| xlang 宿主 XRT | xge3_host.dll | 10,208,534 | 正常宿主与独立测试宿主 |
| GCC 静态 | libxge3_static.a | 21,666,480 | 归档构建及符号检查 |
| Clang win_x64 静态 | libxge3_static.a | 16,849,752 | xlang 静态程序编译、链接和运行 |

这是本机产物的文件大小。第二行同时裁掉三个模块，不能将全部差额归给 ShapeEx。ui-min 同时减少了控件集合和其他模块。静态归档的大小不代表应用链接后增加的字节数。

从 XGE 根目录复现前三组。运行脚本需要 GCC、Python 和 PowerShell。

~~~powershell
python tools/build/build.py default
python tools/build/build.py default build/xui-lite --define XGE_ENABLE_SHAPE_EX=0 --define XGE_ENABLE_SVG=0 --define XGE_ENABLE_EMOJI=0
python tools/build/build.py ui-min build/xui-tiny --define XUI_ENABLE_TOGGLE=1 --define XUI_ENABLE_CHECKBOX=1 --define XUI_ENABLE_SLIDER=1 --define XUI_ENABLE_PROGRESS=1 --define XUI_ENABLE_RANGE_SLIDER=1
./tests/xui/build_radius_test.bat build
./tests/xui/build_radius_test.bat build/xui-lite
./tests/xui/build_radius_test.bat build/xui-tiny
~~~

用 objdump 核对了四个正常 DLL 的导出。均有 `xuiCreate`，均无旧后端入口和测试录制钩子。两种精简配置均无 `xgeShapeExCreate`。默认及语言宿主完整构建保留矢量扩展。两种静态归档均通过构建器校验，另用 nm 核对了直连接口和已删除的符号。

## 像素、资源与帧成本

* `xui_radius_test` 覆盖默认轮廓、非法半径、样式覆盖与恢复、矩形命中、缓存命中、透明描边、内置图标、外部脏区重叠以及按配置启用的其他控件。表格和属性表的单元格保持原有矩形。
* 每种配置执行 24 组实际设备像素对照。将 100%、125%、150%、200% 分别与透明、浅色、深色背景及直角、圆角按钮组合。对同一场景执行一次全量合成与四次分块合成。逐行比较 RGBA，并检查局部绘制不会写到区域外。125% 下分块穿过 RangeSlider 时，局部起点与屏幕起点的独立取整曾导致偏移。现保留完整缓存的采样位置，用设备像素裁剪写入范围。
* `xui_xge_handles_test` 和 `xui_render_scale_test` 验证资源组隔离、共享、绘制生命周期、嵌套与宿主状态恢复、缩放、上传与读回。文字和编辑器另测了范围绘制、双向文本、光标、选区和输入法。
* [整帧对照](XUI_FRAME_BENCH.md) 记录基线、首帧、缓存命中、输入、表格、工作流、绘制调用、Pass 和分配。最后的分数缩放修复后重跑了默认与精简两种配置的计数测试，各自直角和圆角的摘要及计数均与修复前对应结果一致。时间表使用未插入计数器的独立运行。

用 `tests/xui/run_radius_gallery.ps1` 可导出实际控件对照图。关闭矢量扩展时，四档 DPI 各生成浅色和深色两张。125% 下默认构建与精简构建导出的浅色、深色 PNG 分别逐字节相同。图中配色和文字由样例指定，三列分别设置直角、6 像素圆角和胶囊形。

## 下游验证

* `apps/UIDesign/test.bat` 通过。覆盖窗体读写、生成代码编译、编辑操作、预览、撤销、工作台和 SDK 配套校验。
* xlang 绑定使用直接声明和原生资源组。复核 158 项函数契约和 2 项固定输出，严格回放通过。Document 与 Document UI 的声明及记录重新生成后一致。xlang 仓库内的 `test/interop/xui3/README.md` 给出了隔离录制测试入口，包含 WebView 的 82 项通过。录制钩子只能存在于测试包中。
* 在正常 xlang 宿主 JIT 和 Clang 静态程序中运行 `foreign_xui_context_retirement`、`xui_draw_surface_diagnostics`、`foreign_xui_native_rendering`。三项均通过。IDE 使用配套 SDK 在四档 DPI 下分别运行，编辑、窗体生成和长帮助文档另有交互检查。

## 验证边界

本次没有替换用户的 xlang 发布运行目录。IDE 候选和语言测试程序在隔离目录运行。较早的自定义渲染后端用例只适用于对应历史 ABI。依赖历史编译器证据包的专用所有权审计，本次验证其原生夹具编译，未复跑完整的旧编译器流水线。

本机 w64devkit 15.2.0 的 GCC 归档包含 BigObj 和线程运行时依赖，TCC 静态链接链路未通过。已验证的 xlang 静态路径使用 Clang。没有运行 Linux、Android 或低配设备上的性能测试。Windows 帧时间只覆盖离屏 CPU 提交，不能用来推算呈现延迟。
