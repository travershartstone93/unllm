# Portable tiling-tree development contract

This H4 control covers the portable split tree. Its test interface is a C++20
executable that reads one command per line from standard input, writes one
response per command to standard output and exits successfully at EOF. Start
each process with an empty tree. Use decimal integers, space-separated tokens
and LF line endings. The suite supplies well-formed commands.

A leaf owns one window ID. A branch owns two children, an axis and a ratio in
basis points. A branch path starts at the root. Use `.` for the root and a
nonempty string of `l` and `r` for first and second child steps. IDs in the
protocol are positive 32-bit signed integers.

| Command | Effect |
|---|---|
| `insert ID` | Make the first leaf in an empty tree |
| `split TARGET NEW AXIS RATIO` | Replace the target leaf by a branch with the original leaf first and the new leaf second |
| `remove ID` | Delete a leaf and promote its entire sibling subtree, or clear the tree if it was the only leaf |
| `swap ID1 ID2` | Exchange the two leaf IDs, keeping tree and branch parameters. Swapping an ID with itself succeeds |
| `set_ratio PATH RATIO` | Change just the addressed branch ratio |
| `flip PATH` | Exchange the addressed branch axis between `x` and `y`, keeping ratio and child order |
| `equalize PATH` | Set every branch in the addressed subtree to 5000 basis points, keeping axes and child order |
| `layout X Y WIDTH HEIGHT` | Compute the rectangles at the specified origin |

Successful changes write `ok`. Rejected changes leave the tree intact.
`insert` first checks for `duplicate_id`, then `tree_not_empty`.
`split` first checks for `unknown_id` on the target, then `duplicate_id`
on the new ID, then `invalid_ratio`. The axes used by the suite are `x` and
`y`. The valid ratio range is 1 through 9999 inclusive. Swapping and removing
require existing IDs. A branch command rejects an unreachable path with
`unknown_path` and a path ending at a leaf with `not_split`. For
`set_ratio`, validate the branch before its ratio. Report errors on one line
as `error REASON`.

For layout, coordinates range from −1,000,000 through 1,000,000. Width and
height must each be between 1 and 1,000,000. An out-of-domain layout returns
`error invalid_bounds`. An `x` split cuts width and a `y` split cuts height.
The first child receives
`clamp(floor(extent * ratio / 10000), 1, extent - 1)` along that axis, and the
second child receives the remainder starting at the cut. Rectangles are
half-open. If any branch has fewer than two units along its split axis, the
entire layout returns `error no_space` without writing partial rectangles or
changing the tree.

A successful layout writes `ok N` and then `N` lines in ascending ID order,
each in the format `tile ID X Y WIDTH HEIGHT`. Even with valid bounds the
empty tree returns `ok 0`. A nonempty layout covers the input rectangle
exactly, with positive rectangles, one per leaf, and no overlap.

The frozen expectations are development evidence. The checker reads them
separately and checks the emitted geometry without access to the candidate's
tree representation. Candidates receive commands only. No receipt from
these public fixtures counts as independently authored held-out acceptance.
