# Obsidian Mono — Universal Design System (v2.3)

Strict monochrome design system (**0% color saturation** — black, white, and neutral graphite greys only) for HUDs, panels, tools, dashboards, and landing pages. Paired with Anti-Slop UI rules (**A1–A17**) so AI-built interfaces never look generic or noisy.

> **RaySeed Viewport Override (`taste.md`):** For in-game HUD overlays, **do not draw background boxes or panels behind text** — float clean monochrome typography (`JetBrains Mono`) directly over the 3D scene with a subtle soft glyph-only shadow for legibility over bright HDR skies.

## 1. Canonical Tokens
```css
:root {
  --font-sans: 'Inter', -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif;
  --font-mono: 'JetBrains Mono', ui-monospace, SFMono-Regular, Menlo, monospace;

  /* Surfaces (S = 0%) */
  --bg-canvas: #090909;
  --surface-well: #0D0D0D;
  --surface-1: #121212;
  --surface-2: #1B1B1B;
  --surface-3: #252525;
  --surface-glass: rgba(16, 16, 16, 0.84);

  /* Text */
  --text-1: #F2F2F2;
  --text-2: #A0A0A0;
  --text-3: #6B6B6B;

  /* Accents (pure inversion) */
  --accent: #F2F2F2;
  --accent-ink: #090909;
  --accent-tint: #D4D4D4;
  --accent-soft: rgba(255, 255, 255, 0.10);

  /* Depth & minimal borders */
  --edge-highlight: inset 0 1px 0 rgba(255, 255, 255, 0.06);
  --border-subtle: 1px solid rgba(255, 255, 255, 0.035);
  --shadow-card: 0 12px 32px rgba(0, 0, 0, 0.34);
  --shadow-float: 0 20px 48px rgba(0, 0, 0, 0.56);
  --blur-amount: 16px;

  /* Geometry & 4/8px spacing scale */
  --radius-xl: 20px; --radius-lg: 16px; --radius-md: 12px; --radius-sm: 8px;
  --space-1: 4px; --space-2: 8px; --space-3: 12px; --space-4: 16px;
  --space-5: 20px; --space-6: 24px; --space-8: 32px; --space-10: 40px;
  --space-12: 48px; --space-16: 64px;
  --icon-stroke: 1.8;
  --ease-out: cubic-bezier(0.22, 1, 0.36, 1);
  --dur-fast: 150ms; --dur-med: 240ms;

  /* Monochrome semantic states */
  --state-ok-fg: #F2F2F2;   --state-ok-bg: rgba(255, 255, 255, 0.14);
  --state-warn-fg: #C4C4C4; --state-warn-bg: rgba(255, 255, 255, 0.06);
  --state-warn-border: 1px dashed rgba(255, 255, 255, 0.28);
  --state-err-fg: #090909;  --state-err-bg: #FFFFFF;
}
```

## 2. Anti-Slop Rules (A1–A17)
- **A1** No uppercase eyebrow labels above headings (`SYSTEM`, `FEATURES`, `V2.4`).
- **A2** No decorative numbering (`01 //`, `02 //`) without real sequence.
- **A3** No redundant subtitles repeating the heading or boilerplate under buttons.
- **A4** No bot-splaining (`Click the button below`, `Interactive elements`).
- **A5** No leaked tech notes (`updates in real time`, `MONO / SVG`, `Powered by AI`).
- **A6** Badges & status dots only when backed by real runtime state (no fake `LIVE`/`NEW`).
- **A7** No duplicated labels across label, placeholder, and hint.
- **A8** Direct, concise copy — no slogans or cliché filler.
- **A9** Zero emojis anywhere. Custom rounded SVG icons (`24x24`, stroke `1.8`, subtle fill opacity `0.14–0.18`) only where functional.
- **A10** Buttons name the concrete action (`Reload shaders`, `Enter fullscreen`), never `Submit` or `Learn more`.
- **A11** Avoid uniform rows of 3–4 identical big-number stat cards without hierarchy.
- **A12** No thick colored accent bar on the left edge of cards — separate with surface layers.
- **A13** Clean charts: title names the metric, label series directly at line ends, faint grid (`0.06`), no legend boxes.
- **A14** Strict 4/8px spacing & radius grid; shared container alignment axes.
- **A15** Font weights limited to `400`, `500`, `600`. No `transition: all`, no `hover:scale`.
- **A16** White inversion (`#F2F2F2` / `#090909`) only on 1–2 primary text CTAs; inline icon buttons stay ghost/tonal (`32x32` visual inside `40x40` hitbox).
- **A17** Monochrome thin scrollbars (`6px`, transparent track, `#252525` thumb); zero spurious scrollbars (`min-width: 0` on flex/grid children).

## 3. Fonts in RaySeed
- `engine/assets/fonts/JetBrainsMono-Regular.ttf`
- `engine/assets/fonts/JetBrainsMono-Medium.ttf`
- `engine/assets/fonts/Inter-Variable.ttf`
