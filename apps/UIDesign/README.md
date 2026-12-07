# XUI UI Design

The new **embeddable form designer 0.1** is available as an independent C library
and reference host. See [component/README.md](component/README.md) for its API,
scope and real design → compiled event-handler test chain. Build it with
`./apps/UIDesign/build_component.ps1 -Test`. The standalone editor below remains
available; the new component does not silently convert its document format.

XUI UI Design is the visual editor for XUI documents. Its design surface uses
a fixed 900 x 600 coordinate system, while the editor view can zoom and pan
without changing saved widget geometry.

## Build and run

From the repository root:

```bat
apps\UIDesign\build.bat
apps\UIDesign\release\xui_uidesign.exe
```

Useful headless and smoke-test modes:

```bat
apps\UIDesign\release\xui_uidesign.exe --frames 2
apps\UIDesign\release\xui_uidesign.exe --preview design.json --frames 2
apps\UIDesign\release\xui_uidesign.exe --generate design.json generated_view.c
```

Run the full UIDesign test gate with:

```bat
apps\UIDesign\test.bat
```

The gate verifies document round trips, size limits, and malformed-input
rejection; compiles and instantiates the generated C view; runs CLI generation;
and exercises both editor and preview paths. It also checks per-document undo,
history byte budgets, native input ordering and text-editor shortcut ownership,
cancelled close/exit, external file conflicts, layout recovery, and SDK hashes.

## Readability and input

Complex properties show collection summaries such as `3 fields` or `8 items`.
Their edit action opens a movable, resizable XUI window with a live preview.

- **TableGrid** opens directly from a double-click on a canvas column header.
  Set the column title, type, width and alignment, then open Advanced for
  optional settings. Use Sample data to edit typed cells and Merged cells
  to drag a rectangle across the preview.
- **DockPanel** opens from a double-click on a docked tab or caption. The
  window library also lists floating, hidden and auto-hidden windows. When
  removing a window with child controls, choose another window to receive them.
- **ListView** opens on the double-clicked canvas item. Edit multiline text,
  toggle enabled and initial selection, and use the arrows to reorder items.

The three editors open from the property inspector as well. Older documents
load with their existing settings, and edited text can contain vertical bars
and line breaks.

Member edits, additions, deletions and reordering update the design surface
immediately after the property is committed. OK records the entire dialog as
one undo operation; Cancel, Escape or the close button restores the original
document. Confirming without changes adds no undo entry. Explicitly empty
collections stay empty instead of being repopulated with sample items.
The dialog validates values and the document property size limit before
writing, and its working buffers are allocated only when first opened.

Open the field-editor sample with `release/xui_uidesign.exe --collection-demo`.
Run `release/xui_uidesign.exe --collection-exercise --frames 3` for member edit,
preview, cancellation, undo and registered-editor regression checks.
Use `--member-editor-exercise --frames 3` to exercise the three dedicated editors.

The default font is Microsoft YaHei at **18 px**, with taller menus, toolbox
items, tree rows and property rows. Font lookup uses the executable directory
and the Windows directory, not the shell's current working directory:

1. An explicit `--font FILE`.
2. `font/UIDesign.ttf` next to the executable, if supplied by the user.
3. Windows `Fonts/msyh.ttc`, falling back to `Fonts/simhei.ttf`.

`--font-size 14..24` overrides the size. No proprietary font file from the IDE
is redistributed. Property help is always available at the bottom of the
inspector, and uses the registry's descriptions and default values. Identity
also shows whether the selected control type supports C export.

Input is delivered through `xuiProxyXgePumpInput`, including native text/IME
events. The focused input control gets the first chance to handle shortcuts;
design undo/copy/delete operate only when the design canvas is focused.
Esc cancels the current canvas operation; **Ctrl+W** closes a document and
**Ctrl+Q** exits. The OS window close button uses the same unsaved-changes guard.

## Workbench and sessions

New/Open create tabs (up to 16). Opening a path already in the workbench focuses
its tab. Each session owns its model, dirty baseline, undo/redo, zoom, pan,
grid and snap settings. Inactive sessions have no live widget resources.
Only the active document is materialized in the designer.

Undo has both a 64-entry limit and a **64 MiB per-document** byte budget; all
sessions together are capped at **128 MiB** of retained undo/redo snapshots.
Old inactive history is discarded first under the aggregate budget. Working
models, clean baselines and temporary snapshots are separate allocations.

Dock layouts are debounced and written atomically to
`%LOCALAPPDATA%/XUI/UIDesign/workspace.xson`. Persisted panel references use stable
names, not runtime integer IDs. **View > Reset Layout** restores the default.
Invalid/unknown-version layouts are not overwritten automatically. A failed
layout save reports an error and retries, without affecting design documents.
`--workspace FILE` supplies an isolated layout path. Bounded smoke runs do not
use the user's normal layout file unless explicitly requested.

The editor renders on demand, with scheduled checks for disk changes and layout
saves; `--frames` and preview runs remain continuous for deterministic testing.
Sessions are currently in-memory only: restarting restores the dock layout,
not unsaved documents or the list of open tabs.

The `ui_design_session` module is independent of the workbench. Session IDs and
monotonic content revisions provide a result-validation boundary for future
background jobs. Export remains synchronous in this milestone; no worker
threads or IDE integration have been added.

## Canvas navigation

- Use **View > Zoom In**, **Zoom Out**, **Zoom Fit**, or **100%** for precise
  zoom commands.
- Hold **Ctrl** and use the mouse wheel to zoom around the pointer.
- Drag with the middle mouse button to pan. A plain mouse wheel also pans.
- Grid and snapping remain expressed in design-space units, so saved rectangles
  do not change when the viewport changes.

## SplitLayout

- Select a pane in the hierarchy or click its label on the canvas to edit its
  title, sizing mode, weight, fixed size and size limits in the inspector.
- Drop a toolbox control into a pane, or drag a control already in a split to
  another pane. The destination pane is highlighted during the drag.
- Select a split or a pane and drag its divider. The guide respects the layout's
  size limits. Releasing the divider or moving a control creates one undo step.
- Edit the Panes collection to add or reorder panes. Controls follow their pane
  when it is reordered. Move a pane's controls before deleting it.

## Editing layout and list controls on the canvas

Select the control before editing its internal layout.

- **DockPanel** supports switching tabs, dragging tabs to dock them and dragging
  splitters. Place controls in the visible window client to bind them to that
  window. Select a tab in the canvas or hierarchy to edit its title. Renaming a
  tab and adjusting region sizes preserve the edited docking layout. Changes
  to window placement in the Windows collection rebuild from those definitions.
- **TableView and TableGrid** support dragging resizable column boundaries in
  the header. The guide follows the column's minimum and maximum widths.
- **ListView and TreeView** show an insertion line when dragging rows. TreeView
  reorders siblings and keeps each moved node's descendants attached.
- **Tabs and Accordion** support clicking headers to change the visible content.
  Hover over a header while dragging to open its drop area.
  Tabs, Accordion and Carousel accept drops in their visible content areas.
- **Row, Column and Grid** containers support reordering by dragging their
  children. **Table** containers support moving children to another cell and
  changing their span with the lower-right selection handle.
- Hold **Alt** and drag a content edge or the gap between the first two items
  in a selected Row or Column container to change padding or spacing.

Each completed gesture creates one undo step. Press **Esc** to cancel a drag.
The **View** menu offers preview windows at 480 × 600, 1280 × 720 and a custom
size. Top-level controls with Fill sizing follow the preview viewport.

## Code and document controls

In the Editors toolbox, CodeEdit exposes line-number sizing, padding and
alignment. Follow Margins keeps the widths of custom margin rows and uses
automatic line-number width with the default margins. The default Change
Margin displays edited lines during the runtime preview.

DocumentView and DocumentEditor use the XUI document engine. Set the initial
Markdown, display mode and zoom in the inspector. DocumentEditor also supports
a read-only preview. During an interactive preview, edits stay in that preview
session. To save initial content in the design file, edit the Markdown property.
The property accepts up to 1,023 UTF-8 bytes. These two controls are preview-only
in the C Export column.

## C export

**File > Export** writes a `.c` file and a sibling `.h` file. The first export
milestone supports Widget, Panel, Label, Button, Input, CheckBox, Image, and
Tabs. Export fails for unsupported control types instead of silently dropping
them.

The generated header exposes:

- a view struct containing the generated widget handles;
- an `onAction` host callback used by Button `event.onClick` values;
- a `resolveSurface` host callback used by Image source paths;
- create and destroy functions with explicit ownership.

Button action values are plain application-defined names such as
`settings.apply`; generated code does not assume a command framework.

## Document safety

Close/Reload prompt when a document differs from its last saved content.
Exit checks every dirty tab; cancelling preserves all tabs, including ones
already approved for closing. Selecting controls or navigating the canvas
does not make a document dirty. Active property edits are committed and
validated before switching, saving or closing.

Document writes use atomic replacement and support UTF-8 paths. File size and
last-write stamps detect external modifications or deletion; affected tabs are
marked `[disk!]`. Saving back to a changed file is refused. Use **File > Reload
from Disk** to accept the disk version (with an unsaved-changes prompt), or
**Save As** to keep your version under a different path. This is a conflict
guard, not an operating-system file lock.

The loader caps input at 16 MiB and validates node IDs,
parent/container relationships, cycles, duplicate properties, fixed-size text
limits, and supported document version before replacing the active model.

## SDK pairing and regression artifacts

Builds check required exports and generate `release/sdk-manifest.json` containing
SHA-256 hashes of XGE/XUI/XRT headers, the import library, DLL and executable.
Do not mix DLLs or headers from the IDE's SDK with this release. To verify:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File apps/UIDesign/tools/sdk_manifest.ps1 -Verify
```

For a readable screenshot, use `--screenshot FILE.png --frames 2`.
The `--workbench-exercise --workspace FILE --frames 3` regression mode creates
two test documents beside FILE; use a new temporary directory. The normal test
gate provides and cleans its own isolated directory.
