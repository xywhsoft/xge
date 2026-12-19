# XGE Sokol Fork

XGE owns the vendored Sokol integration in this directory.

The Win32 message loop exposes `SOKOL_WIN32_PRETRANSLATE_MESSAGE` before
`TranslateMessage`. XGE uses this hook to let TSF consume keyboard messages
before Windows can synthesize `WM_CHAR`. Keep this hook when synchronizing
with upstream Sokol.

Android turns a requested quit into Activity shutdown after the frame.
When the last window is already gone, a 1x1 EGL pbuffer keeps the original
context current during cleanup. Static XGE applications receive Android Back
as Escape so scenes can cancel a dialog or navigate before exiting.
