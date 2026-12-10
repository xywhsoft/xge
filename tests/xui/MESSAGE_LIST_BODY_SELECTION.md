# MessageList body selection

## Retained geometry regression

Run `build_message_list_win32_selection_test.bat`, or pass `--body-geometry`
to the resulting EXE. The server dispatches XUI pointer input on a private
Win32 desktop and reports retained offsets and selected text to an independent
UIA client process. The fixture uses a deterministic font proxy and a
three-line plain message. It checks both directions, inside and outside the
horizontal body edges, with a move or only a release. It also checks that the
native row SelectionItem is selected after the drag.

Before the fix, four of eight gestures fail: past the horizontal edges, the
middle-line range jumps from `6..11` to `6..19` or from `11..6` to `11..0`.
After the fix all eight select only `bravo`. The change is local to the
captured endpoint in the anchor's plain body: initial hits still require the
body. Vertical fallback, selecting a whole other message from its blank
space, and embedded-document hit testing are unchanged.

The same mode also exercises a standard XUI accessibility selection action
during an active plain-body drag. An invalid UTF-8 endpoint must leave the
gesture captured. A valid reversed range must release capture, and subsequent
move and release events from the old gesture must not change that range.
The process-out client also checks that the native row SelectionItem remains
selected. This mode dispatches the XUI selection action in the server;
`--body-text` separately exercises the real native provider.

## Win32 TextPattern

Run `build_message_list_win32_selection_test.bat`, or pass `--body-text` to
the resulting EXE. The Win32 client runs in a separate process on the
fixture's private desktop. On the exact original `8c1bfbcf` DLL it exits
with a failure because both body providers are absent; on the candidate
it requires both. The list and the rich outer row remain non-text owners.

- The plain row keeps its existing runtime ID. Its range covers only the
  body, not the sender, time or title. The rich row's virtual Document
  owns the semantic text projection, with paragraph breaks and table
  separators, not the row or Markdown source. Text-bearing rich descendants
  in that Document can be resolved through `RangeFromChild`.
- Ranges compare and move only within the same body revision. Text changes,
  a new document binding, collapse, row removal and destruction revoke held
  ranges; scrolling and reflow do not. Reopening a collapsed body does not
  revive its old ranges. Plain fallback text edits under a rich binding do
  not change the rich scope.
- Point, visible and rectangle queries use retained plain carets or rich
  renderer geometry. The list, viewport and clipping ancestors constrain
  visible results. No visible text returns an empty range array.
- A cross-row selection projects independently into every body it covers.
  Native `TextSelectionChanged` is addressed to each changed body, including
  a body whose projection was cleared. Repeated selection and a coalesced
  round trip do not send another text event. Native `TextRange.Select` does
  not select the row; `--row-events` separately verifies the existing list
  and row selection behavior.

The fixture checks text and UTF-16 limits, endpoint movement, foreign-range
and foreign-child rejection, point-to-line expansion, child and enclosing
identity, viewport visibility, range scrolling, exact cross-body endpoints,
and event sender runtime IDs. It also checks stale plain and rich ranges
after edit, fold/unfold, document replacement, row removal, and destruction
while a range is live.
