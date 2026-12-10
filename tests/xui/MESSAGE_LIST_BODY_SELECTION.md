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
selected. The action is dispatched in the server because no UIA TextPattern
provider exists yet.

## Native provider gap

The same process-out client queries both `IsTextPatternAvailable` and
`GetCurrentPattern` on the plain row and on the rich row's virtual Document
child. Both currently report false availability and a null provider. The
probe logs these results rather than making absence a requirement. Existing
`--row-events` checks that a changed body range invalidates the list once,
without publishing another row-selection event. This is not a body
`TextSelectionChanged` event.

The native bridge already probes `CreateTextRange(widget, nodeId, DOCUMENT)`
to decide TextPattern availability. MessageList registers node metadata and
actions, but no `createTextRange` adapter. Its byte offsets and selection
action do not implement the retained range contract. A complete provider would
need:

- A stable body ID and range owner. A rich body has a virtual Document node;
  plain text is exposed through its row today. Define lifetime and staleness
  after text edits, document replacement, collapse, removal, and destruction.
- Body-scoped document, selection, point, visible and relevant child ranges,
  with real text, movement, comparison, selection and scrolling operations.
  Project cross-message selection into the owning body, preserve UTF-8
  boundaries, and use painted, viewport-clipped geometry for native rectangles.
- Child-targeted text-selection notification when its projected range changes,
  including old bodies whose range was cleared. Keep list/row Selection and
  SelectionItem independent. Use a process-out client to verify pattern calls,
  sender identity, idempotent notifications and stale ranges after mutation.

The capture fix does not add an event-only notification or partially
advertise TextPattern. It does not change the shared native bridge or text
layout.
