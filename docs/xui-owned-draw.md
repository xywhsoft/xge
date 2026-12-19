# Owning Draw sessions

`xuiDrawBegin(target, &draw)` creates an owning session. The Draw retains
the resource group and its target. The group's session list is weak.
The ownership trace follows the actual retained references.

Start manual sessions on the creator thread with no active XGE pass.
A nested manual begin returns `XUI_ERROR_BUSY`. During `xuiRender` the
framework manages cache targets and saves the host pass. A custom widget
borrows the supplied Draw for the duration of the callback. It must never
release the caller's reference. Use `xuiDrawVisitXge` for direct pixel
commands that need the current camera, viewport and scissor restored.

`xuiDrawEndChecked` consumes semantic End at most once, even if the backend
reports failure without an allocated diagnostic. It restores the target and
then releases the Draw's owning group and Surface edges. A retained ownership-plan
snapshot may keep the terminal header alive; it does not prolong rendering
or target ownership. Repeating End performs no backend work. New AddRef and
ordinary rendering operations reject an ended or ending Draw.

An active `xuiDrawCallScopeBegin` protects the physical record. End requested
inside a call is performed by the final `xuiDrawCallScopeEnd`, even when
snapshot references still exist. Releasing the last native owning reference
also requests End. Reentrant End/close cannot free an executing finalizer:
the Native tail retains a temporary physical reference until End returns.
The release result separates owner consumption from cleanup status.

The preparation descriptor runs End outside graph Freeze, before any
dependency's semantic Finalize. Its pure Ready becomes true only after End
and edge cleanup complete. The planner refreshes the whole graph afterwards.
This avoids relying on traversal order when a Surface appears before its
Draw. The independent pure V2 DropReady permits snapshots of an open Draw
only on a suitable cleanup thread. Once End/Finish consumed all semantic
duties, a terminal header can be dropped on another thread.

The thread that created the group owns graphics cleanup. Ordinary callers
finish by calling `xuiDrawReleaseChecked` once for each owning reference.
A language runtime that needs to distinguish a failed release from a consumed
owner must use `xuiDrawReleaseOwnerChecked` and inspect the consumption flag.
See [checked lifecycle](xui-checked-lifecycle.md).
