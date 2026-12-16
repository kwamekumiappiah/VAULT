# VAULT motion

VAULT should feel alive, not busy. Animations explain what changed (where something went, what
opened); they never decorate or slow a task down.

## Rules
- **Short.** `motion::kFast` (150 ms) for small things such as a chevron or a hover;
  `motion::kNormal` (200 ms) for moving or resizing parts of the layout; `motion::kEmphasis`
  (280 ms) for something meant to be noticed (a dialog arriving, a shake). Nothing over 300 ms,
  except `motion::kShowpiece` (520 ms): a small transformation worth watching, such as an icon
  taking itself apart and building the next one. Use it rarely, and only where nothing waits on it.
- **Ease out** (`motion::easing()`): starts quickly, settles gently. The UI responds at once.
- **Never in the way.** Input keeps working during an animation; a new action interrupts or restarts
  it instead of waiting for it. Results (data, focus, selection) are final immediately; only the
  picture catches up.
- **Nothing flashing or looping,** nothing that moves on its own without a reason.
- **One switch.** Every animation checks `motion::enabled()`. The Reduce motion setting (M17) turns
  them all off; things then jump straight to their end state.
- **Values by name** from `src/ui/motion.h`; no durations written in widget code.
- **Security first.** Animations never delay hiding secrets: locking, hiding a revealed password and
  clearing the clipboard happen instantly, whatever is still animating.

## Animations VAULT has
| Where | What | Duration |
|---|---|---|
| Clipboard toast | Countdown bar drains smoothly, stays rounded to the end | the countdown |
| Password reveal | Bar beside Hide drains until it hides again | 30 s |
| Sidebar categories | Rows slide to their new places when a category moves; the moved one passes over the others | `kNormal` |
| Sidebar "Categories" | The section folds up / unfolds (rows slide out of view, not squashed); the chevron turns | `kNormal` |
| Every VAULT dialog | The window behind dims; the dialog fades in while rising 24 px into place. On Save, Cancel, Esc or ✕ it does the reverse: sinks 24 px while fading out, and the window brightens again (`VaultDialog`) | `kEmphasis` in, `kNormal` out |
| Category dialog: pages | The icon grid slides left/right towards the chosen group (arrows or chips) | `kNormal` |
| Category dialog: icon | The chosen icon "pops" (grows to 112%, settles back). The preview icon swells slightly, breaks into pieces that drift a little apart, then the new icon's pieces fly in in accent blue, lock together and settle to grey | `kEmphasis` / `kShowpiece` |
| Category dialog: name | A name problem fades in; Enter on a bad name shakes the field | `kFast` / `kEmphasis` |

## Ideas for later (suggest these when working on the area)
- **Toast:** slides up and fades in; fades out when done.
- **Unlock → Vault:** short fade or slide between the screens; a gentle shake on a wrong password (M16).
- **Entry list:** rows fade in when the filter or search changes; rows slide when the sort changes (R3).
- **Detail panel:** cross-fade when switching entries; tabs underline slides to the chosen tab (R3).
- **Favorites star:** a small pop when starred (R3).
- **Sidebar:** new category row fades in where it was added; a deleted one fades out and the rest close
  the gap.
- **Status card:** the slim/full switch on short windows animates its height.
- **Dashboard (R4):** Vault Health gauge fills up to its score; the column slides in when the window
  gets wide enough.
- **Generator (M11):** the new password "scrambles" into place; the strength meter fills smoothly.
