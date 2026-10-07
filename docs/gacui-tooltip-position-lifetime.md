# Shared tooltip positioning lifetime

A tooltip borrows both its temporary content and the origin control/native
window used for placement. Retiring the content does not by itself retire the
inherited popup positioning state. Native close is queued, so a render timer can
still try to position that popup after the origin has been destroyed.

The Style Editor native scene exposed an access violation in the shared tooltip
positioning path during an actual capture. A matching image/private PDB and
full-memory second-chance dump identified the application shared GuiTooltip:
its content was null but popupType remained 3; the control/native-window caches
were already reused/poisoned. This is not a Resample call or the detached-pane
root-finalization issue.

The old SDK pin already contained the underlying queued-close behavior. The
project mitigation in dd245b37ac retired content before closing the native
window but did not synchronously revoke the base placement borrow. The narrow
fingerprint-checked build-local adaptation now revokes popupType before content
removal whenever the content is null. It clears the two cached pointer fields
only for the active type-3 union member, avoiding writes to inactive or never
initialized variants. Later ShowPopup fully installs the new positioning state.

No vendor/gitlink/header ABI, generic popup, GetGlobalBounds pointer guard,
capture, test assertion or native close behavior is replaced. Existing
GetTooltipOwner content-null handling remains sufficient for its own getter.
The original AV, failed diagnostic attempts, successful full-memory evidence and
producer identities remain separately retained as compressed verified artifacts.

## Validation

All affected normal RelWithDebInfo producers were rebuilt. The original Style
Editor scene and all 15 registered HTTP/native SDK-port scenes pass with bounded
normal process exit. The fresh full C++ run reports 2825 cases, 2789 passes,
36 existing skips and zero failures/errors. Separate-database static analysis
found no new modernize/performance findings in the added retirement fragment;
the legacy content assignment warning is outside that fragment. These results
cover the representative scenes, not every possible queued callback interleaving.
