# Win32 IME examples

The native, composition, and full examples use the Windows input path. Build
them against the SDK under test by passing its directory to each example's
`build.bat`. The executables are placed next to that SDK's `xge.dll`.

With an installed IME active, run `xui_ime_composition.exe` and
`xui_ime_full.exe`. The native example is a useful comparison for the
system-drawn candidate window, not a substitute for the XUI-drawn modes.

1. In TextEdit, click inside `12345` on the mixed-direction line. Start a
   composition, change it with Backspace and the candidate keys, then cancel
   with Esc. The digits and other committed text must remain unchanged. Start
   a new composition and commit one candidate; Undo must remove only that
   committed insertion.
2. Repeat in CodeEdit on each side of the Tab on the mixed-direction line.
   The preview must not cover the original suffix or move the document caret
   to another line. The candidate window should stay at the visual IME
   caret. Repeat with `--wrap` and with `--wrap --long` (the long mixed line
   is the last line in CodeEdit). Include a composition long enough to cross
   a soft break.
3. In TextEdit, select across the two paragraphs using Shift with the arrow
   keys. Start and cancel a composition, then repeat and commit. Confirm the
   correct source range is replaced and that Undo restores it.

Record the Windows build, IME name, executable mode, wrap setting, and
observed result. Compiling the examples, running `--frames`, or injecting
synthetic composition events does not count as a real IME pass.
