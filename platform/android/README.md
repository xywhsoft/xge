# XGE Android

此目录提供 XGE 的 Android NativeActivity 接入文件。它通过 Sokol Android 入口构建 `libxge_android.so`，使用 OpenGL ES 3。

完整的发布前验证要求见根目录 [平台说明](../../docs/guide/PLATFORM.md)。

## 构建

使用 Android NDK CMake：

```sh
cmake -S platform/android -B build/android \
	-DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
	-DANDROID_ABI=arm64-v8a \
	-DANDROID_PLATFORM=android-18
cmake --build build/android
```

Windows 可运行 `platform\android\build_android_ndk.bat`。要构建调试 APK，运行 `platform\android\build_android_apk.bat`；再用 `platform\android\run_android_apk.bat` 安装并启动。需要已配置 Android NDK、SDK、Gradle 和设备或模拟器。

## 音频输出

默认配置启用 miniaudio。初始化 XGE 后在引擎线程调用 `xgeAudioInit()`，检查返回值再创建音效。Android 可用时优先使用 AAudio，随后尝试 OpenSL ES。Android 和 Linux 上没有可用输出时返回 `XGE_ERROR_AUDIO_FAILED`，不会用空设备冒充成功。需要静音运行的项目可以跳过初始化，仍可离线解码音频。

NativeActivity 的 SUSPENDED 和 RESUMED 事件分别停止、重启输出设备，保留循环位置和手动暂停状态。单独失去窗口焦点不会暂停。后台首次初始化时设备保持停止，恢复到前台后才开始渲染音频。自定义 Sokol 宿主也要转发这两个事件。关闭所有音频资源后再调用 `xgeAudioUnitChecked()`。静态宿主会在帧回调返回后以及停机时调用可选的 `xgeAndroidDrainV1`，供语言运行时在创建线程上处理延迟释放。精简构建可以显式设置 `XGE_NO_AUDIO`。

## OpenGL ES 版本

示例入口和静态库的 NativeActivity 宿主都通过 `xge_android_desc.h` 请求 OpenGL ES 3.0，与清单中的 `0x00030000` 一致。保留显式版本号。若让 Sokol 选择 Android 默认值，它会请求 3.1，在仅支持 3.0 的设备上可能在首帧前因 EGL 创建上下文失败而退出。

Android 默认使用 GLES 3.0 后端。初始化、能力查询和着色器使用同一个后端。加载时先尝试 `libGLESv3.so`，再尝试 `libGLESv2.so`，两种情况都要通过渲染函数表的完整性检查。可用 NDK 将 `tests/xge/android_graphics_backend_test.c` 与 Android 静态库链接，加入 `-Wl,--gc-sections`，在 ARM64 目标检查创建窗口前的默认后端和能力。

更改入口后，可单独编译运行 `tests/xge/android_sokol_desc_test.c`，检查版本号和其他宿主参数。设备验收还需在仅报告 ES 3.0 的 Android 环境中核对首帧、触摸和后台恢复后的画面。

## 交错绘制 XUI 与 XGE

在同一个渲染目标上，可以依次调用 XUI 的表面绘制、`xgeDrawQuad3D`、文字绘制和 `xgeShapeRectFill`。引擎按调用顺序合成这些图层。四边形、网格和基本形状直接绘制前会提交早先的精灵命令。自动合批的形状遇到中间插入的精灵时先结束上一批，再处理精灵。连续形状仍可合批。这条路径不会额外调用驱动的 `glFlush`。

在仓库根目录用 C11 编译器加 `-I.` 运行 `tests/xge/xge_draw_order_test.c`，可检查提交顺序、保留合批、失败短路和无图形上下文时的队列。Android 联调可使用 xlang 的 `tools/check_android_widgets.py` 检查合成像素、触摸和前后台恢复。应用需要链接更新后的静态库。

## 多点触摸

Android 增加或抬起一根手指时，事件仍包含其余触点。XGE 只对标有 `changed` 的触点应用本次阶段。其他手指保留上次位置和按下状态。下一个触摸事件或帧清理时会移除已结束的触点，避免同帧重复派发。需要保留快速操作的应用应逐个读取输入队列，并按触点 ID 关联事件。

在仓库根目录用 C11 编译器加 `-I.` 运行 `tests/xge/xge_touch_update_test.c`，检查多指交错、取消、零号触点、同帧复用及移动增量。

## 系统字体与中文回退

用 `xgeFontLoadSystem` 加载默认字体。中文回退字体单独传入 `sLanguage="zh-Hans"` 或 `"zh-Hant"`，再用 `xgeFontSetFallbackChecked` 接到主字体。这样纯拉丁界面无需加载整个 CJK 字库。匹配中文时使用“中”作为样本。API 29 前或系统匹配器不可用时，尝试设备自带的 Roboto、DroidSansMono、NotoSansCJK 等常见文件，字重和斜体尽量匹配。厂商可能裁掉或更换这些字体，缺少字库时应处理加载失败或随应用提供授权字体。

在仓库根目录用 C11 编译器加 `-I.` 运行 `tests/xge/xge_android_font_test.c` 可检查语言、集合索引和文件回退顺序。实际覆盖范围需在设备上用 `xgeFontGlyphGet` 检查非零字形。

## 应用入口

静态宿主在 Android 主线程的 `sokol_main` 中调用可选弱符号 `void xgeAndroidPrepareV1(ANativeActivity*)`。只在这里初始化需要主线程消息循环的系统服务，不启动渲染、不等待工作线程。已有的 `xgeAndroidStartV1`、事件和退出回调仍在渲染线程执行。

`xge_android_main.c` 提供 `sokol_main`。应用应以自身的初始化与帧回调替换或扩展该入口，并在目标设备或模拟器上完成启动、绘制和输入验证。
