# Resource groups and native handles in XUI 3

A new `xuiCreate` or `xuiCreateEx` context owns a private XGE resource group.
Use `xuiCreateShared(source, desc, &peer)` for an independent tree in that
group. Keep the source alive until the operation returns. Peers have their
own input, layout, default font selection and shutdown. They share the
graphics owner, rendering scale and resource identity. A matching device
or a matching texture size cannot establish that identity.

## References and callbacks

* A successful Font or Surface factory returns one owning reference.
  A setter that stores a handle keeps its own reference. Release the
  caller's reference after publishing or on failure. Use the matching
  `AddRef` before retaining a borrowed getter result beyond its scope.
* A manual Draw retains its target. Release the session before reading back
  or updating the target. A widget callback borrows its Draw, arguments
  and context only until it returns. The application owns no reference
  to the callback's Draw. See [Draw sessions](xui-owned-draw.md).
* Context destruction invalidates its views. Independently retained
  resources and peer contexts can outlive it. Finish graphics cleanup on
  the creating thread before shutting down the host device.
* `xuiTextShape` writes a caller-owned structure. Free its internals with
  `xuiTextShapeFreeChecked`. `xuiContextTextShapeCreateOwned` instead
  returns a retained record with font and paint dependencies. Release that
  record with `xuiTextShapeReleaseChecked`. Keep the record while using
  its borrowed clusters and spans.
* Each widget cache, theme, document or image registration accounts for
  the actual handles it retains. Removing a slot drops that slot's edge.
  Neither a cache key nor a borrowed pointer is an ownership reference.

## Checked shutdown and tracing

Use `xuiRequestClose` before tearing down a tree from an event handler.
Follow the [checked lifecycle](xui-checked-lifecycle.md) when a release may
reenter application code. An OwnerChecked result and its consumed flag
describe different outcomes. Do not retry a consumed reference, even if a
cleanup operation reported an error. Retry an unconsumed reference on the
creating thread after the active scope or read has finished.

Language runtimes query `xuiResourceOwnershipAdapterV1`, preparation,
completion, quiescence and busy status on actual XRT references. Trace
follows the group, target, font and paint references held at that instant.
A live Draw must end before semantic finalization. Keep ownership snapshots
until Finish and never perform graphics work in a frozen graph walk.

The internal group is opaque to applications. Its layout, the test recorder
and its cleanup hooks are private. Native plugins should exchange public
handles within a single matched XGE runtime.
