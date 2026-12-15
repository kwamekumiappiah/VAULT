# VAULT colour palette

The single source of truth for VAULT's colours. Every UI/UX change uses these colours only.
Defined by the project owner (2026-12-15). Change colours here first, then in code.

```css
:root {
    /* Primary accents */
    --color-primary: #0865F5;
    --color-blue: #2563EB;
    --color-cyan: #16C8FF;
    --color-sky: #38BDF8;
    --color-deep-blue: #123D8C;

    /* Backgrounds */
    --bg-main: #050B14;
    --bg-deep: #07111F;
    --bg-secondary: #0B1728;
    --bg-panel: #101F35;
    --bg-elevated: #162A45;
    --bg-card: #1B304B;

    /* Typography */
    --text-primary: #F4F7FB;
    --text-secondary: #B8C7DA;
    --text-muted: #7E91AA;
    --text-disabled: #52647A;

    /* Status */
    --success: #22C55E;
    --warning: #FBBF24;
    --danger: #EF4444;
    --info: #38BDF8;
    --favorite: #FACC15;

    /* Borders */
    --border-default: #1C3557;
    --border-subtle: #142840;

    /* Effects */
    --glow-blue: #0865F5;
    --glow-cyan: #16C8FF;
}
```

## Rules for using it
- **No other colours.** No hex values outside this list in `src/ui/`.
- **One place in code.** When the UI adopts this palette, the colours are defined once, as named
  constants matching the names above (e.g. `bg-main`), and the stylesheet and custom-painted widgets
  (such as `CountdownBar`) use those names. Changing a colour means editing one line.
- **Status colours carry meaning.**
  - `danger` is for destructive actions (Delete) and errors.
  - `warning` is for cautions.
  - `success` is for confirmations and strong passwords.
  - Don't use them for decoration.
- **Text contrast.**
  - Use `text-primary` or `text-secondary` on the backgrounds.
  - Use `text-muted` only for hints and labels.
  - Use `text-disabled` only for disabled controls.
- **Glow effects.** Qt stylesheets can't draw CSS-style glows. Approximate them with Qt's drop-shadow
  effect (`QGraphicsDropShadowEffect`, which is part of Qt) using `glow-blue` or `glow-cyan`. Use it
  sparingly, for focus and primary actions.

## Open questions (to settle with the reference UI image)
- `--favorite` exists, but Favorites were removed from the roadmap. Keep it unused, or bring
  Favorites back?
- Which accent is the main one for buttons and selection: `color-primary` (#0865F5) or `color-blue`
  (#2563EB)? And where do `cyan` and `sky` appear?
- Which background goes where (window, sidebar, list, detail, cards, inputs)? To be mapped from the
  reference image.
