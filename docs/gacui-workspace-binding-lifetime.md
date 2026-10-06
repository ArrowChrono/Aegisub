# Workspace generated-binding teardown

The movable video pane belongs to the main XML layout but can be parented to a
secondary native window. The main layout's generated visibility subscriptions
still borrow controls in that pane. Destroying the secondary host before
finalizing the main layout leaves those subscription targets dangling.

The failure was introduced by b33181baf7f7148d0b5be901ea8e1d665e7c1a0d,
which moved the XML-owned video content between hosts and added videoTracks
visibility bindings. The earlier detached-host implementation did not have
this cross-root generated subscription. The existing playback scene exposed
an access violation when a still-detached workspace was destroyed and the
outer window was reset for the following scene.

A matching image, private PDB and WER dump identify WorkspaceLayout's c82
subscription Close detaching videoTracks.VisibleChanged from the already
retired control, through the main window's finalization. Controllers only
remove their own handlers; the secondary window owns and deletes the moved
visual subtree. This is not a Resample call or a subtitle-time calculation.

Workspace teardown now returns any remaining secondary-owned video pane to
its original main-layout mount after the audio/video controllers have shut down,
but before the secondary host is destroyed. This is only the existing visual
ownership transfer: it does not invoke normal docking, playback, rebind, focus,
size or option-persistence behavior. The owning layout and borrowed targets
then survive together until the outer window's ordinary recursive finalization.

The SDK recursive protocol is left intact. Finalizing only the parent root in
advance would mark it complete and cause later traversal to skip its children;
it is not equivalent to retiring the whole control tree. No invalid-pointer
guard, fixture teardown reordering or global event-system change is used.

Runtime acceptance is tracked separately from the matching crash evidence;
minidump heap omission means allocation/free history is not independently
observed. The production ownership chain, generated callback, actual exception
stack and introducing commit establish the repair boundary.

## Accepted repair checks

Normal RelWithDebInfo App and affected native targets built. The registered
Playback, Workspace and Script Properties suites passed with normal process
exit, including destruction of a still-detached pane followed by host reset.
A rebuilt complete gtest-run and fresh finite 180-second inactive-desktop gate
reported 2825 cases, 2789 passes, 36 existing skips and no failures/errors.
Workspace CPP also completed separate-database clang-tidy. The matching original
AV and the rejected single-root-finalization candidate are retained as verified
compressed evidence in the build directory; their failures remain failures.
