# XGE Android

此目录提供 XGE 的 Android NativeActivity 接入文件。它通过 Sokol Android 入口构建 `libxge_android.so`，使用 OpenGL ES 3；当前 Android 接入以 `XGE_NO_AUDIO` 构建。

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

## OpenGL ES 版本

示例入口和静态库的 NativeActivity 宿主都通过 `xge_android_desc.h` 请求 OpenGL ES 3.0，与清单中的 `0x00030000` 一致。保留显式版本号。若让 Sokol 选择 Android 默认值，它会请求 3.1，在仅支持 3.0 的设备上可能在首帧前因 EGL 创建上下文失败而退出。

Android 默认使用 GLES 3.0 后端。初始化、能力查询和着色器使用同一个后端。加载时先尝试 `libGLESv3.so`，再尝试 `libGLESv2.so`，两种情况都要通过渲染函数表的完整性检查。可用 NDK 将 `tests/xge/android_graphics_backend_test.c` 与 Android 静态库链接，加入 `-Wl,--gc-sections`，在 ARM64 目标检查创建窗口前的默认后端和能力。

更改入口后，可单独编译运行 `tests/xge/android_sokol_desc_test.c`，检查版本号和其他宿主参数。设备验收还需在仅报告 ES 3.0 的 Android 环境中核对首帧、触摸和后台恢复后的画面。

## 应用入口

`xge_android_main.c` 提供 `sokol_main`。应用应以自身的初始化与帧回调替换或扩展该入口，并在目标设备或模拟器上完成启动、绘制和输入验证。
