# H4 portable controller development contract

Each invocation owns a registry of positive integer window IDs and an
independent tree per positive `[desktop, display]` pair. The platform registers
a frame for each pair and reserves nonnegative margins in left, top, right,
bottom order. Layout occupies the remaining work area. Changing the frame or
margins keeps the existing tree and split settings.

Tiling starts enabled on each configured pair. The terminal-only filter
starts disabled. A window participates exactly when tiling is enabled on its
pair, it is eligible under the filter, and it is outside explicit floating
mode. Detaching a window keeps its last geometry. A policy change first
detaches windows that became ineligible, then attaches newly eligible
windows in ascending ID order. Floating windows remain in the registry.

Creation and scope moves use the active tiled window in the destination as
the split target, or the lowest tiled ID when there is no active tiled
window. The target's wider dimension selects the split axis, with ties
choosing width. The split ratio starts at 50 percent. Activation changes
focus without moving windows. Closing or moving the active window clears
its old focus. Removing a tile uses the tree's existing sibling promotion.

The adapter records placement requests in scope order, then in window ID
order. Each changed rectangle gets a monotonically increasing token.
Controller geometry feedback must echo the latest token and rectangle
exactly. An accepted echo consumes the token and produces zero placements.
A stale echo is rejected. A user geometry event keeps the requested
rectangle and floats the window, then lays out the remaining tiled windows.

Invalid areas, unknown identifiers and layouts that cannot fit are rejected
atomically. Neither registry, trees, focus, tokens nor placement output
changes on a rejected event. This development contract treats the mock
adapter as a synchronous recipient. Its behavior and traces are confined to
the portable controller and mock platform boundary.
