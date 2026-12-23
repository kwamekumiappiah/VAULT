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
    --text-on-accent: #FFFFFF;   /* M17: text and icons on a blue or red fill, in both themes */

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

## Light theme (M17)
Settings → Appearance → Theme: Dark (the set above, VAULT's own look), Light, or Follow Windows.
The same names, with these values in the light theme (`src/ui/palette.cpp` holds both sets).
Blue stays the same; the status colours are darker so they read on white. Names that share a
colour in the dark set (primary and glow-blue, sky and info, cyan and glow-cyan) share it here too.

| Name | Light | Name | Light |
|---|---|---|---|
| color-primary | #0865F5 | text-primary | #0B1728 |
| color-blue | #2563EB | text-secondary | #334155 |
| color-cyan | #0891B2 | text-muted | #64748B |
| color-sky | #0284C7 | text-disabled | #A0AEC0 |
| color-deep-blue | #DBEAFE | text-on-accent | #FFFFFF |
| bg-main | #F3F6FB | success | #16A34A |
| bg-deep | #E9EFF7 | warning | #D97706 |
| bg-secondary | #FFFFFF | danger | #DC2626 |
| bg-panel | #FFFFFF | info | #0284C7 |
| bg-elevated | #EEF3FA | favorite | #EAB308 |
| bg-card | #E4ECF6 | border-default | #CBD5E1 |
| glow-blue | #0865F5 | border-subtle | #E2E8F0 |
| glow-cyan | #0891B2 | | |

- **Light is white light in both themes:** the glass's sheen and the banners' streaks use
  `text-on-accent` (white), never `text-primary`, which is near-black in the light theme.
- **Text on blue or red** (primary and danger buttons, the chosen page, badges) uses
  `text-on-accent`, so it stays white in both themes.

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

## Glass (L2)
VAULT's panels are see-through glass over a lit background, as in the reference.
- **Transparency is allowed, but only on palette colours.** The named glass fills live in
  `src/ui/glass.h` (each one a palette colour plus an opacity) and are used by name: in the
  stylesheet as `@glass-panel`, `@glass-inner`, `@glass-raised`, `@glass-hover`, `@glass-line`,
  `@glass-rim`, `@glass-sheen`, `@glass-accent-top`, `@glass-accent-bottom`, `@glass-accent-line`; in code with `glass::swatch("glass-…")` or `glass::tint(colour, opacity)`.
- **The background** (`widgets/ambient_background.*`): `bg-deep` fading to `bg-main`, with soft pools
  of `glow-blue`, `glow-cyan` and `color-deep-blue` light, the banner behind the "My Vault" strip
  (its edges fade into the window) and a faint `glow-blue` glow around the main panels.
- **Main panels** (sidebar, list, detail, dashboard, unlock card) are liquid glass (`paintGlassPanel()`
  in `glass.cpp`):
  - the background behind the panel, **frosted** (blurred, lifted with `glass-scatter`), tinted with
    `glass-frost`
  - a sheen inside the top and `glass-shade` inside the bottom, so the panel looks curved
  - a **neon-blue edge**: `glass-specular` (`glow-cyan`) at the top-left, fading through `glass-rim` and
    `glass-line` to a `glass-bounce` at the bottom-right, plus a bright `glow-cyan` arc on the top-left
    corner
  - a thin inner edge, `glass-thickness`, so the glass looks thick.
- **Inside a panel**: rows, field cards and the header use `glass-inner`; search boxes (the top one, over the banner, is
  the more solid `glass-solid`), the list's sort and filter buttons and the action bar `glass-raised` with a `glass-line` outline; hover `glass-hover`.
- **Chosen pill** (the list's All Credentials / Favorites / Recent tab): blue-tinted glass,
  `glass-accent-top` to `glass-accent-bottom`, with a `glass-accent-line` outline and a soft blue halo.
- **Pictures of see-through things** (drag ghosts, sliding rows, cross-fades) need a solid backing or
  an on-screen snapshot, never `grab()`'s default light background.

## Open questions (to settle with the reference UI image)
- `--favorite` exists, but Favorites were removed from the roadmap. Keep it unused, or bring
  Favorites back?
- Which accent is the main one for buttons and selection: `color-primary` (#0865F5) or `color-blue`
  (#2563EB)? And where do `cyan` and `sky` appear?
- Which background goes where (window, sidebar, list, detail, cards, inputs)? To be mapped from the
  reference image.
