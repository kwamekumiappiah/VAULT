# VAULT typography and component style

Source of truth for fonts, text sizes and component styling, alongside `palette.md` (colours).
In code, every value here is defined once in `src/ui/typography.h` and used by name in the
stylesheet (`font-size: @size-caption; font-weight: @weight-caption`). No font sizes are
written directly in `src/ui/`.

## Fonts
| Font | Role | Bundled files |
|---|---|---|
| **Inter** 4.1 | Primary font, used throughout the app | `resources/fonts/inter/` Regular, Medium, SemiBold, Bold |
| **JetBrains Mono** 2.304 | Generated and revealed passwords, technical identifiers, code-like text | `resources/fonts/jetbrains-mono/` Regular, Medium |

Both are under the SIL Open Font License 1.1 (the `OFL.txt` next to each font). They're packed
into `vault.exe` and loaded at startup, so nothing is installed on Windows.

## Type scale
Measured from `reference/vault-main.png`: each text's ink width, height and stroke density was
matched against Inter at every size and weight. Where the image and the first suggested scale
disagreed (card titles, body weight, badges), the image wins. Sizes are px; Qt scales them with
the Windows display setting. Text is drawn unhinted (smooth, like the design).

| Level | Size | Weight | Used for |
|---|---|---|---|
| `title` | 32 px | Semibold 600 | Main page title ("My Vault") |
| `section` | 24 px | Semibold 600 | Entry title in the detail panel |
| `card` | 18 px | Semibold 600 | Card titles ("Vault Health"), dialog titles |
| `lead` | 17 px | Regular 400 | Page subtitle ("Welcome back.") |
| `subsection` | 16 px | Medium 500 | Subsections (unlock card heading) |
| `subtitle` | 15 px | Regular 400 | "Password Manager" under the wordmark, the top search |
| `nav` | 15 px | Medium 500 | Sidebar rows, tabs (white, not grey) |
| `item` | 15 px | Semibold 600 | List row titles ("Netflix") |
| `body` | 14 px | Medium 500 | Body text and field values: the app default |
| `secondary` | 13 px | Regular 400 | Field labels, domains, footers (light grey `text-secondary`) |
| `label` | 13 px | Semibold 600 | Buttons, count badges, chips |
| `caption` | 12 px | Medium 500 | Hints, tooltips, "Unlocked at", shortcut hints |

Typed text in input fields is Regular 400. The "VAULT" wordmark is Inter Bold with letter
spacing 0.47 × its size (26 px in the sidebar, 32 px on the unlock screen).

## Components
| Component | Styling |
|---|---|
| Primary buttons | Electric blue (`color-primary`), 9 px corners |
| Secondary buttons | Navy surface (`bg-elevated`), subtle border |
| Input fields | Dark navy (`bg-secondary`), subtle border (`border-default`) |
| Focused inputs | Cyan border (`color-cyan`) on a slightly lifted surface; a soft glow comes with R4 |
| Cards | Layered navy surfaces (`bg-panel` on `bg-main`), thin border |
| Selected navigation | Blue background (`color-deep-blue`) |
| Category tags | Blue-tinted pills (R3) |
| Success / error | Green (`success`) / red (`danger`) |

## Design rules
- **Corner radius:** 8–12 px for controls, 12–16 px for cards.
- **Spacing:** an 8 px base; paddings and gaps are multiples of 4, preferably 8.
- **Borders:** thin, subtle blue-grey (`border-default`, `border-subtle`).
- **Shadows:** soft and restrained (R4).
- **Animations:** short, about 150–200 ms (M17).
- **Icons:** Lucide outline icons, consistent stroke weight.
- **Text:** avoid excessive bold and unnecessary uppercase.
