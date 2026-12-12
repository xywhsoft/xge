# Win32 DocumentEditor screen-reader acceptance: complex RTL

This is the manual follow-up to `d7eaf04c` and the
[DocumentEditor audit](../../docs/audits/XUI_WIDGET_AUDIT_2026-11-30.md#第一百六十一批正文无障碍与原生输入).
The existing Win32 UIA test checks ranges in a private desktop; it does not test
speech. Neither Narrator nor NVDA is started by the build or the example.

## Build Only

From the checkout root in `cmd.exe`, with Python, GCC and windres on PATH:

```bat
call build.bat default build\document-sr
call examples\xui\xui_document\build.bat build\document-sr
```

This places `xui_document.exe` beside the matching `xge.dll` in
`build\document-sr`. The second command can be repeated against that SDK.
Neither command runs the example. Use an SDK built from the checkout under
test, not an older DLL from PATH.

## Live Desktop Run

Only the operator runs this part, on the interactive Windows desktop. Run
separately with installed Narrator and installed NVDA, one at a time. Start
Narrator from Start (or `Win+Ctrl+Enter` if enabled), or start NVDA from Start.
Do not install readers or voices, change persistent settings, or run the app
elevated for this test. If a reader is unavailable, record `NOT RUN` for it.
With the reader already speaking normally, launch a fresh fixture:

```bat
build\document-sr\xui_document.exe --sr-rtl
```

The window title is **XUI DocumentEditor RTL acceptance**. The unsaved sample
is embedded, uses CRLF between the two rows, and ends at `SourceRow`:

```markdown
## **אב&#x5B7;ג** ID42&fjlig; דה
## SourceRow
```

In Visual the logical payload is `אבַג ID42fj דה`, then `SourceRow`. The
first run is alef, bet with patah (U+05D1 + U+05B7), gimel; the last run is
dalet, he. On screen Hebrew runs lay out right-to-left, but `42` remains in
that order. In Live, the caret's block is source while the other block is
rendered. **Live selection text is source-backed**, even for the rendered
block; it is not the same as the UIA visible ranges or the Visual text.

Use Narrator Standard layout with scan mode off in the fixture (if on,
`Narrator+Space`); for NVDA use normal direct edit keystrokes, not browse
or review navigation. If NVDA is in browse mode for the fixture, switch to
focus mode with `NVDA+Space`. These are session navigation modes, not settings
prerequisites. Wait for speech after each key, and use the explicit commands
below even if the reader automatically announces caret or selection changes.

| Command | Narrator Standard | NVDA Desktop / Laptop |
| --- | --- | --- |
| Read current line | `Narrator+I` | `NVDA+Up` / `NVDA+L` |
| Read actual selection | `Narrator+Shift+Down` | `NVDA+Shift+Up` / `NVDA+Shift+S` |
| Check focused control | Listen on Tab/activation; `Narrator+Tab` repeats the current item | `NVDA+Tab` |

See [Microsoft's Narrator commands](https://support.microsoft.com/en-us/accessibility/windows/narrator/appendix-b-narrator-keyboard-commands-and-touch-gestures),
[scan mode](https://support.microsoft.com/en-us/accessibility/windows/narrator/chapter-3-using-scan-mode)
and the [NVDA User Guide](https://api.nvaccess.org/releases/2026.1/documentation/en/userGuide.html).

## Keyboard Steps and Pass Criteria

From the editor, `Tab` 1/2/3 times reaches **Live Markdown**/**Source**/**Visual**;
press `Space` on the button to apply it and return keyboard focus to the
editor. `Shift+Tab` once from the editor reaches **Clip viewport** (or
**Restore viewport**); `Space` toggles the ancestor crop and returns focus.
Use key presses, not UIA Invoke, a mouse click, or clipboard contents as the
speech oracle. Don't reset the caret by clicking between steps.

| ID | Do | Expect |
| --- | --- | --- |
| F1 | Start in the editor. Press `Tab` five times, then `Shift+Tab`, then `Tab`. | Focus goes `Live Markdown` -> `Source` -> `Visual` -> `Clip viewport` -> `RTL Markdown editor`, then back to `Clip viewport` and to the editor. Listen for the named controls, not a particular wording for "edit" or "button". No text is inserted or selected. |
| L1 | Read current line. Press `Ctrl+Shift+End`, then Read selection. | At startup the caret is just before `SourceRow`; its line is `## SourceRow`. The first row is rendered (no heading/emphasis markers drawn, `fj` drawn). Only `SourceRow` is selected/read, not the first row or any hashes. Focus stays in the editor. |
| L2 | `Ctrl+Home`, then `Ctrl+Shift+End`. Read selection. | Moving to the top exposes the heading source. Extending to the bottom renders the heading again and activates the second source row. The selection covers both rows; speech follows logical order: first Hebrew run -> `ID42` and `fjlig` source token -> last Hebrew run -> `SourceRow`. |
| L3 | `Ctrl+End`, then `Ctrl+Shift+Home`. Read selection, then press `Ctrl+End` again. | Same logical payload and order as L2, not the reverse order. The active end is now on the first row, which becomes source; the second row becomes rendered. The final `Ctrl+End` collapses the selection and returns to the second source row without leaving the editor. |
| C1 | Repeat L2. Toggle **Clip viewport**, then Read selection. Toggle **Restore viewport**, then Read selection again without reselecting. | The cropped area shows only part of the first row and hides `SourceRow` and its highlight; no text draws outside the crop. After each toggle keyboard focus is back on `RTL Markdown editor`. The selected payload, including `SourceRow`, is still read in L2 order even while clipped. Restoring the viewport brings back both rows and the original highlight without a mode switch or edit. |
| S1 | With the L2 selection restored, activate **Source** and Read selection. Toggle the crop and restore once, checking the selection while clipped. Activate **Live Markdown** and Read selection again. | Source draws both rows literally, including heading markers, `**`, `&#x5B7;` and `&fjlig;`. Each activation returns focus to `RTL Markdown editor`; the same payload is read in L2 order, even while clipped. Back in Live the first heading is rendered again, and the second row is source. |
| V1 | Activate **Visual**. `Ctrl+Home`, then `Ctrl+Shift+End`, then Read selection. | The editor gets focus again. The selected text is the rendered payload: first Hebrew run with the combining mark -> `ID42fj` -> last Hebrew run -> `SourceRow`. No markup or literal entity names. This is the comparison for the intentionally source-backed speech in L2/S1. |

Compare content and order, not speech-engine punctuation, pauses, automatic
language switching, or whether `42` is spoken as "forty-two" or individual
digits. Use only one explicit Read selection per observation; repeated or
stale text *within that reading*, reversed runs/digits, a missing selected
row, changed endpoints after cropping, or focus landing on the wrong control
are failures. If the voice skips Hebrew, use its speech transcript to check
word order; mark a criterion inconclusive if neither channel lets you verify
it. If the crop is not visibly effective with the current font/DPI, record C1
as blocked, not passed. A reader may speak offscreen text when reading the
selection or document; that alone is not a visible-range leak. Do not use a
reader's continuous read as a test of `GetVisibleRanges`.

Use a manual transcript, an approved audio recording, or the reader's own
Speech Viewer (NVDA menu > Tools) / Speech Recap (on supported Narrator
versions; see [Microsoft](https://support.microsoft.com/en-us/accessibility/windows/narrator/complete-guide-to-narrator)).
Do not focus the transcript window during a step. Close the fixture when
done; any edits made in this opt-in window are in memory only.

## Synthetic UIA Evidence (Separate)

Run independently against the same SDK, from the repo root:

```bat
call tests\xui\build_document_editor_win32_retained_range_test.bat build\document-sr build\document-sr-uia
```

The runner compiles a different executable and runs all modes using an
out-of-process UIA client on a private Win32 desktop. `--rtl-rendered` asserts
point-to-edge direction, retained ranges, disjoint visible spans, partial
grapheme clipping, the second-glyph-only `&fjlig;` strip, and pending/published
edits. `--source-geometry`, `--live-geometry` and `--reverse-live` distinguish
source/rendered clipping and reverse transitions. Keep its stdout and exit
code as provider evidence, not as an observation of speech or focus on the
interactive desktop.

## Evidence Record

Record one live result per reader, including any skipped/blocked steps:

```text
REAL: commit/EXE hash, Windows version/build, client size/DPI, reader/version,
      layout, voice/language, punctuation level, speech evidence path
F1/L1/L2/L3/C1/S1/V1 (one row per step): PASS | FAIL | BLOCKED | NOT RUN
      keys; actual focused control; actual utterance/order; visual result
SYNTHETIC: commit/DLL hash, command, exit code, per-mode check counts, log path
```

Preparation is build-only for the live fixture. Real Narrator and NVDA
results remain `NOT RUN` until an operator records them.
