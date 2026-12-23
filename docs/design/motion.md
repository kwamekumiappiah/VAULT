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
| Entry list | The rows cross-fade when the tab, sort, filter or sidebar choice changes (not while typing a search) | `kFast` |
| Entry detail | Cross-fades from one entry to the next; the tab underline slides to the chosen tab | `kFast` / `kNormal` |
| Selection panel (X1) | The details cross-fade into the "N credentials selected" panel and back | cross-fade, `kFast` |
| Vault Health ring (R4) | The ring fills from empty to the score the first time it appears, then slides to a new score | `kShowpiece` |
| Security Center (R5) | Cross-fades in like the other pages | cross-fade, `kFast` |
| Security Center: score gauge | Fills from empty to the score when the page opens with a score, then slides to a new score (the Vault Health ring) | `kShowpiece` |
| Security Center: overview chart | The segments sweep round from the top when the chart first has data, then slide to their new sizes when the counts change | `kShowpiece` / `kNormal` |
| Security Center: checks | A check's icon and word cross-fade when its state changes (e.g. Checking… → No duplicates) | cross-fade, `kFast` |
| Security Center: recommendations | The list cross-fades when a recommendation appears or goes (not while the check is still running) | cross-fade, `kFast` |
| Entry list: rearranging | Rows slide to their new places when an item is moved (drag, Alt+↑/↓, Move up/down/to top/to bottom); the moved one passes over the others, which fade as they're covered. A cancelled drag slides back | `kNormal` |
| Entry list: tabs | The blue pill (and its glow) slides from the old tab to the chosen one | `kNormal` |
| Filter chips | When a filter is added or removed, the chips row cross-fades into its new look (a chip turning blue with its value, or back) | cross-fade, `kFast` |
| Filter dropdown | A chip's dropdown fades in and drops 8 px into place under it; closes at once | `kFast`, standard easing |
| Search options | The panel opened by the sliders button in the search box fades in and drops 12 px into place; closes at once | `kNormal`, standard easing |
| Command palette (Ctrl+K) | Fades in and drops 8 px into place under the top search box when it opens; closes at once | `kFast`, standard easing |
| Entry list: scrollbar | The floating scrollbar fades in when you point at or scroll the list, and fades out about 1.2 s after | `kFast` in, `kNormal` out |
| Delete category: countdown | Delete doesn't act at once: a red bar drains (5 s, or 10 s when the items are deleted too) while the text counts down; Cancel or Esc stops it and nothing is deleted. A wrong typed code shakes the field | Linear, 5000 / 10000 ms (a safety delay, so it stays on even with Reduce motion); shake `kEmphasis` |
| Entry editor | The details cross-fade into the editor form, and back when it closes (Save, Cancel, Esc) | `kFast` |
| Entry list: new credential | A new or duplicated row fades in with a cyan wash and glow that fade out; the rows below slide down from where they were to make room | `kShowpiece` (glow) / `kNormal` (slide) |
| Entry editor: problems | Save with a problem (no title, a non-web address, a bad tag) shows the message under the field and shakes it | `kEmphasis` |
| Entry editor: preview | The monogram and category pill cross-fade when the title's first letter or the category changes | `kFast` |
| Entry editor: password checks | Each of the four basic checks fades between ○ and ✓ as you type | `kFast` |
| Generator page: "for this credential" strip | Slides open above the cards when the full generator is opened from the editor's 🎲 (More options…), and shut on Use Password / Back | `kNormal` |
| Entry editor: website check | The hint (missing ending) fades in once typing pauses for 400 ms | `kFast` |
| Entry editor: unsaved dot | A small dot fades in beside the heading at the first change | `kFast` |
| Deleting an item | The deleted row's picture fades out where it was while the rows below slide up to close the gap; Undo brings it back with the new-row glow | `kEmphasis` (fade), `kNormal` (slide) |
| Delete countdown | Item deletion uses the same draining red bar as categories (5 s, linear, Cancel stops it); the Undo toast's bar drains over 8 s | linear |
| Favorite star | Pops (grows to 135-140%, settles back) when starred or unstarred, in the list and the detail header | `kEmphasis` |
| Generator: new password | A new password "scrambles" into place: random characters settle left to right (decoration only, never the password). Dragging the length slider or typing allowed symbols skips it | `kShowpiece` |
| Generator: strength bar | The five segments fill or empty smoothly to the new strength | `kNormal` |
| Editor: strength hint | The advice under the bar cross-fades when it changes to another sentence | `kFast` |
| Settings: sections | The chosen section's content cross-fades in | `kFast` |
| Settings: toggle switch | The knob slides across and the track blends to blue | `kFast` |
| Settings: theme tiles | Choosing another theme tile: its highlight fades in as the old one fades out (clicking the chosen tile again changes nothing) | cross-fade, `kFast` |
| Status card: auto-lock | The bar drains with the time left; amber in the warning seconds | (follows the clock) |
| Setup: requirements | Each grey circle fades into a green tick (and back) | `kFast` cross-fade |
| Setup: notes | "Matches" / "Doesn't match yet" and the strength advice fade from one sentence to the next | `kFast` cross-fade |
| Generator: preset tile | The chosen tile lights up cyan, then settles back to its cyan border | `kEmphasis` (fade out) |
| Generator: Recent Generations row | Showing or hiding a row's password grows or shrinks the row to fit the whole password | `kNormal` |
| Generator: Recent Generations time bar | Each row's thin bar drains over its 5 minutes, amber in the last minute | linear, the time left |
| Generator: saved preset | A newly saved preset fades in; a deleted one fades out before the row closes up | `kEmphasis` (in), `kNormal` (out) |
| Editor: 🎲 popover | The compact generator fades in and drops into place under (or above) the Password field; its password scrambles in like on the page | `kFast` (open), `kShowpiece` (scramble) |
| Update an existing credential | The picker opens like every dialog (dim, rise, fade); its list is the Ctrl+K palette's | dialog motion, `kFast` |
| Website icon arrives (W2) | The site's icon fades in over the letter tile, in the list, the details and the other places an item shows | `kNormal` |
| Item banner (W3) | When the logo or the site's picture arrives, the banner fades from the letter colour to it; switching items cross-fades the old banner into the new one | `kNormal` |
| Last backup (B1) | After Backup Vault, the "Last backup" line under Data & Maintenance fades to its new time and check mark | `kFast` (crossFade) |
| Restore Backup (B1) | Switching between the backup's master password and its recovery key cross-fades the dialog's boxes | `kFast` (crossFade) |
| Backups dialog (B1): Forget | the backup's row fades out, then the list gets shorter | `kFast` |
| Backups dialog (B1): Delete safety copy | the row cross-fades to "Nothing to undo" | `kFast` |
| Import preview (B2) | the first items fade in when the dialog opens, after the file was read | `kFast` |
| Imported (B2) | "Imported N items" with Undo, like a delete's Undo message | the toast's own |
| Recovery key dialog (R6) | The master-password step cross-fades into the new code (`crossFade`) | `kFast` |
| Detail: Security tab (D1) | The strength bar fills up from empty when an item is chosen | `kNormal` |
| Detail: Activity tab (D1) | The timeline fades in when an item is chosen | `kNormal` |
| Ctrl+K setting (S2) | A setting the palette went to glows blue (border and a light fill): in quickly, stays lit, then fades out | `kFast` in, `kHold` (1.5 s), `kShowpiece` out |

## Animations setting (M17)
Settings → Appearance → Animations: Follow Windows (its "Animation effects" switch, read each time), On or Off.
Every animation checks `motion::enabled()` first and, when it is off, jumps straight to its end.

## Ideas for later (suggest these when working on the area)
- **Toast:** slides up and fades in; fades out when done.
- **Unlock → Vault:** short fade or slide between the screens; a gentle shake on a wrong password (M16).
- **Entry list:** rows slide to their new places when the sort changes (instead of the cross-fade).
- **Copy buttons:** the green tick could draw itself in instead of appearing.
- **Sidebar:** new category row fades in where it was added; a deleted one fades out and the rest close
  the gap.
- **Status card:** the slim/full switch on short windows animates its height.
- **Dashboard (R4):** Vault Health gauge fills up to its score; the column slides in when the window
  gets wide enough.
