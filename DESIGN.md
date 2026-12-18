---
name: Player landing page
description: The "Title sequence" world of Player's public landing page at 406labs.github.io/player.
colors:
  cardinal: "#dc5721"
  ink: "#161412"
  bone: "#efe6d2"
  olive: "#8a8a6a"
  midnight: "#2b495c"
  ochre: "#c98226"
  ink-dark: "#0f0e0d"
  midnight-dark: "#213a4a"
  timecode-rust: "#a83a16"
  timecode-ember: "#e2643a"
  timecode-peach: "#f0a37f"
typography:
  display:
    fontFamily: "Antonio, Arial Narrow, sans-serif"
    fontSize: "clamp(4.75rem, 10.4vw, 9.75rem)"
    fontWeight: 300
    lineHeight: 0.94
    letterSpacing: "0.01em"
  title:
    fontFamily: "Antonio, Arial Narrow, sans-serif"
    fontSize: "clamp(3rem, 7vw, 6.5rem)"
    fontWeight: 300
    lineHeight: 0.98
    letterSpacing: "0.01em"
  card-head:
    fontFamily: "Antonio, Arial Narrow, sans-serif"
    fontSize: "clamp(2.4rem, 3.6vw, 3.4rem)"
    fontWeight: 300
    lineHeight: 0.95
    letterSpacing: "0.02em"
  reel-title:
    fontFamily: "Antonio, Arial Narrow, sans-serif"
    fontSize: "clamp(1.6rem, 2.4vw, 2.35rem)"
    fontWeight: 300
    lineHeight: 1
    letterSpacing: "0.04em"
  button:
    fontFamily: "Antonio, Arial Narrow, sans-serif"
    fontSize: "1.55rem"
    fontWeight: 500
    lineHeight: 1
    letterSpacing: "0.08em"
  label:
    fontFamily: "Antonio, Arial Narrow, sans-serif"
    fontSize: "1.05rem"
    fontWeight: 500
    letterSpacing: "0.14em"
  lede:
    fontFamily: "Archivo, system-ui, sans-serif"
    fontSize: "clamp(1.0625rem, 1.3vw, 1.2rem)"
    fontWeight: 500
    lineHeight: 1.55
  body:
    fontFamily: "Archivo, system-ui, sans-serif"
    fontSize: "1.0625rem"
    fontWeight: 400
    lineHeight: 1.55
    fontFeature: "tnum"
  small:
    fontFamily: "Archivo, system-ui, sans-serif"
    fontSize: "0.98rem"
    fontWeight: 400
    lineHeight: 1.55
rounded:
  key: "3px"
  app-pill: "8px"
spacing:
  gutter: "clamp(16px, 4vw, 64px)"
  column-gap: "1.5rem"
  act-row-gap: "2.5rem"
  act-block: "clamp(4.5rem, 10vw, 8.5rem)"
  print-border: "clamp(6px, 0.7vw, 11px)"
  rule: "2px"
components:
  slab:
    backgroundColor: "{colors.ink}"
    textColor: "{colors.bone}"
    typography: "{typography.button}"
    padding: "0.7em 1.1em 0.75em"
  slab-hover:
    backgroundColor: "{colors.bone}"
    textColor: "{colors.ink}"
  slab-on-dark:
    backgroundColor: "{colors.bone}"
    textColor: "{colors.ink}"
  slab-on-dark-hover:
    backgroundColor: "{colors.cardinal}"
    textColor: "{colors.ink}"
  slab-outline:
    backgroundColor: "transparent"
    textColor: "{colors.ink}"
  print:
    backgroundColor: "{colors.bone}"
    padding: "{spacing.print-border}"
  print-on-bone:
    backgroundColor: "{colors.ink}"
    padding: "{spacing.print-border}"
  reel-cell:
    typography: "{typography.reel-title}"
    padding: "1rem clamp(1rem, 1.6vw, 1.5rem) 1.15rem"
  key:
    rounded: "{rounded.key}"
    padding: "0.05em 0.4em"
  skip-intro-pill:
    backgroundColor: "rgba(17, 17, 17, 0.9)"
    textColor: "#ffffff"
    rounded: "{rounded.app-pill}"
    padding: "0.62rem 1rem 0.62rem 0.85rem"
---

# Design System: Player landing page

**Scope.** This system governs only the public web landing page in `site/` (`index.html`, `style.css`, `platform.js`, `build.py`). It is not the design system of the Player desktop app. Do not apply any of it to the Qt Quick interface, its QML, its themes (Mono, Mineral, Graphite, Paper) or its icon; those live in `src/desktop/`. The page quotes the app in two places only, the screenshots and the Skip Intro pill, and those quotes follow the app, not this file.

## Overview

**Creative North Star: "The Title Sequence"**

The page is the opening title sequence of a film. Each section is one card, one flat silk-screened colour field with one idea set in skinny condensed caps, the way a 1950s and 60s title designer would set a credit. Black cut-paper shapes (Player's play triangle, a reaching hand, a skip glyph, a waveform, a disc) slice into the fields with torn, slightly wobbly edges. Player's own interface is the proof, pasted on as bordered prints at a small tilt. A faint grain sits over everything, so the colour reads as ink on stock rather than pixels.

The page refuses the default product landing page: no dark hero with a floating app window, no row of three feature cards, no gradients, glass, drop shadows or rounded containers. Everything is flat, cut and stamped. Movement is staccato, a few frames at a time, like paper animated on a rostrum camera; nothing glides except small hover fades.

**Key Characteristics:**
- One flat field per card; the field sets its own inks through `f-*` classes.
- Condensed light caps for display, set letter by letter slightly off the baseline.
- Black cut-paper polygons with a torn-edge filter as the only illustration.
- Screenshots as bone-bordered prints, rotated one to three degrees.
- The cut black slab as the only button shape.
- Faint grain over the whole page; no other texture or depth.

## Colors

Six flat poster inks, printed full-bleed: a hot cardinal orange, near-black ink, warm bone paper, and three muted stocks (olive, midnight blue, ochre).

### Primary
- **Cardinal** (#dc5721): The opening field (hero) and the Download card, so the call to action returns on the same colour it started on. Also the browser `theme-color`, and the slab hover on ink and midnight fields.

### Neutral
- **Ink** (#161412; #0f0e0d in dark mode): Cut-paper shapes, slab buttons, rules and running text on light fields; the End Credits field and the Skip card's field.
- **Bone** (#efe6d2): The paper field for the Resume and First Launch cards, display caps on cardinal, text on ink and midnight, and the border of every print.

### Field stocks
- **Olive** (#8a8a6a): In dark mode it replaces bone as the paper field (Resume, First launch and the reel's Resume cell). The reel's Download cell is cardinal, like the Download act it points to.
- **Midnight** (#2b495c; #213a4a in dark mode): The Sync card.
- **Ochre** (#c98226): The Listen card.

### Timecode inks
- **Rust** (#a83a16): Timecodes and step numerals on bone.
- **Ember** (#e2643a): Timecodes on ink, and the requirement labels in the End Credits.
- **Peach** (#f0a37f): Timecodes on midnight.

On cardinal, ochre and olive, timecodes and numerals use ink.

### Named Rules
**The One Field Rule.** Each card owns exactly one flat field, assigned with one `f-*` class (`f-cardinal`, `f-bone`, `f-ink`, `f-midnight`, `f-ochre`, `f-olive`). That class sets every ink inside it: `--bg`, `--fg`, `--head`, `--cut`, `--tc`, `--rule`. Components read those variables and never hard-code a colour.

**The Field Inks Rule.** Running text is ink on light fields (cardinal, bone, ochre, olive) and bone on dark fields (ink, midnight). Display caps on cardinal are bone, and only at display sizes, where bone on cardinal clears the 3:1 large-text bar.

**The No Two Darks Rule.** In dark mode, bone fields take the olive stock, so two near-black fields never touch.

## Typography

**Display Font:** Antonio (self-hosted variable woff2, 100 to 700), falling back to Arial Narrow. A tall, narrow, film-credit grotesque, used in light weight (300) for headings and medium weight (500) for labels and buttons, always uppercase.
**Body Font:** Archivo (self-hosted variable woff2, 100 to 900), falling back to system-ui. A narrow grotesk for running copy, with tabular numerals across the page.
**Code:** `ui-monospace`, SF Mono, Menlo, Consolas, at 0.88em, for commands and file names only. Keyboard keys (`kbd`) use Archivo bold instead.

### Hierarchy
- **Display** (300, clamp(4.75rem, 10.4vw, 9.75rem), line height 0.94): The hero headline only, over two or three lines.
- **Title** (300, clamp(3rem, 7vw, 6.5rem), line height 0.98): One per card, balanced. The End Credits title drops to clamp(2.6rem, 5vw, 4rem).
- **Card head** (300, clamp(2.4rem, 3.6vw, 3.4rem), line height 0.95): The system names (Mac, Windows, Linux) in the Download and First Launch grids.
- **Reel title** (300, clamp(1.6rem, 2.4vw, 2.35rem)): The act names in the index strip.
- **Button** (500, 1.55rem, tracking 0.08em): Slab labels. The hero slab grows to clamp(1.45rem, 2vw, 1.85rem); slabs in the systems grid drop to 1.3rem.
- **Label** (500, 1.05rem, tracking 0.14em): Nav links, timecodes, list terms, footer links, the "Your computer" stamp.
- **Lede** (Archivo 500, clamp(1.0625rem, 1.3vw, 1.2rem)): The one sentence under the hero headline, max 34rem.
- **Body** (Archivo 400, 1.0625rem, line height 1.55): Card copy, max 36rem to 44rem.
- **Small** (Archivo, 0.98rem): Download meta, requirement lines, fine print; 0.9rem to 0.95rem in the footer.

### Named Rules
**The Hand-Set Caps Rule.** Every `h1.display` and `h2.title` is set letter by letter at build time (`handset()` in `site/build.py`): each letter becomes a `.ch` span nudged up to 0.022em off the baseline and rotated up to 1.1 degrees, in a 5n and 7n cycle. Write headings as plain words in the template; the build adds the spans and keeps the words as the accessible name. Never set the wobble by hand, and never apply it to body text.

**The Two Faces Rule.** Antonio is for anything that reads as a credit (headings, labels, buttons, timecodes); Archivo is for anything you read as a sentence. Labels are never set in Archivo caps, and sentences are never set in Antonio.

## Layout

A 12-column grid (`repeat(12, minmax(0, 1fr))`, column gap 1.5rem) inside a fluid gutter (clamp(16px, 4vw, 64px)). Cards are full-bleed and stack one after another with no gaps; each card has generous block padding (clamp(4.5rem, 10vw, 8.5rem)) and a 2.5rem row gap.

Copy and print alternate sides from card to card: copy in 5 columns on the left with the print across columns 6 or 7 to the edge, then mirrored. Cut-paper shapes are positioned absolutely and are allowed to break the gutter and bleed off the card edge; cards clip their overflow.

The hero fills `min(100svh, 1000px)` as three rows: nav, body, and the reel, a five-cell index strip of the acts divided by 2px ink rules, each cell on its own act's field.

The Download and First Launch cards share one three-column systems grid, divided by 2px rules in the field's rule ink.

**Breakpoints:** At 960px and below, everything collapses to one column, the nav keeps two links, the reel becomes a 3 + 2 grid, and the systems grid stacks with top rules. At 560px and below, the credits roll centres.

## Elevation & Depth

Flat. There are no drop shadows anywhere; depth comes only from overlap (cut paper over field, print over cut paper) and from small rotations. The one texture is a fixed fractal-noise grain over the whole page (15% opacity, multiply; 16% overlay in dark mode).

**Shadow Vocabulary:**
- `box-shadow: inset 0 0 0 2px var(--ink)`: draws the outline of an outlined slab. A border technique, not depth.
- `box-shadow: inset 0 0 0 3px var(--ink)`: the focus ring inside a slab.

**The Paste-Up Rule.** Things sit on top of each other the way paper does on a paste-up board: overlapping and slightly turned, never floating. If an element needs to come forward, it overlaps or rotates; it never casts a shadow.

## Shapes

Edges are cut, not rounded. Cards, prints, slabs and rules are square-cornered. Slabs are clipped to a slightly skewed quadrilateral (`polygon(0 4%, 100% 0, 99.2% 100%, .6% 96%)`), so no button is a perfect rectangle.

Illustration is cut paper only: straight-cut ink polygons and a few curves (the disc), in the field's `--cut` ink, passed through the `#torn` SVG filter (fractal noise, displacement scale 2.5) for a hand-cut edge. Each card gets at most one shape, and the shape quotes Player: the play triangle with a reaching hand, a progress bar with a playhead notch, a skip glyph, a waveform, a disc.

Rounding appears only where it describes a real object: keyboard keys and inline code (3px), and the quoted Skip Intro pill (8px), which copies the app's own control.

Rules are 2px solid in the field's rule ink; dividers inside lists are 1px at 45% of it.

## Components

### Slab (button)
The cut black slab is the page's only button: a skewed black quadrilateral with bone caps, like a title card cut from black stock.
- **Shape:** Clipped to the slab polygon; no radius; label and optional file size spread apart (gap 1.25rem).
- **Colour:** Ink with bone caps on light fields; bone with ink caps on ink and midnight fields.
- **Size note:** An optional `.size` span in Archivo 600 at 0.9rem and 80% opacity, no caps.
- **Hover:** Inverts to bone with ink caps (on dark fields, to cardinal with ink caps), 0.18s.
- **Focus:** Same inversion plus a 3px inset ink ring. In the hero, a 3px bone outline offset 6px instead.
- **Outlined variant:** When the visitor's system is detected, the other systems' slabs turn transparent with a 2px inset ink outline and no clip; hover fills them ink.

### Jitter line (live marker)
A hand-drawn SVG stroke (3px ink, round caps) under the hero slab that redraws itself every few frames. It marks the one live action on the first screen. Only one element per page carries it.

### Print
A screenshot pasted on as a photo print: a bone border (clamp(6px, 0.7vw, 11px)) around the image, rotated between -3.2 and 1.6 degrees. On bone fields the border turns ink.

### Reel (act index)
A five-cell strip closing the hero: each cell is a link on its act's own field with a timecode label above a reel title. 2px ink rules separate cells; hover underlines the title.

### Systems grid
Three columns (Mac, Windows, Linux) under a 2px rule: a card head, a requirement line, slabs, and an alternative-format line. The detected system gets a rotated, outlined "Your computer" stamp beside its name. The First Launch card reuses the grid with numbered steps, numerals in Antonio at 1.6rem in the timecode ink.

### Credits list and roll
Two-column term and description lists. Terms are Antonio label caps; descriptions are Archivo body. The End Credits roll right-aligns the terms against left-aligned descriptions, centred on the ink field, and closes with "The End" in display caps rotated -1 degree.

### Skip Intro pill (app quote)
A copy of Player's own Skip Intro control at the hero's bottom right: translucent near-black (rgba(17,17,17,.9)), 1px white border at 22%, 8px radius, white Archivo 600. It jumps to the downloads. It is a quote of the app's interface and the only element allowed to look like the app; it is not a pattern for new controls.

### Nav
The Player tile wordmark (ink tile, bone play triangle) at the left, label-caps links at the right. Hover draws a 2px underline from left to right in 0.25s.

## Motion

Motion is stepped, not eased: the cut paper arrives in a few hard frames (`steps(4, jump-end)` and `steps(5, jump-end)`), like stop-motion paper. On load: the triangle cuts in (0.72s), the hand reaches (0.9s), the print pastes on (0.36s), the pill rises (0.3s). On scroll, where `animation-timeline: view()` is supported, each card's cut shape jumps in once. The jitter line loops at 0.48s per cycle. Hover transitions use 0.18s to 0.25s `cubic-bezier(.2, .8, .2, 1)`. With `prefers-reduced-motion: reduce`, none of this runs and smooth scrolling is off.

## Do's and Don'ts

### Do:
- **Do** give every new card exactly one `f-*` field class and read colours from its variables (`--bg`, `--fg`, `--head`, `--cut`, `--tc`, `--rule`).
- **Do** set headings in Antonio 300 caps and let `build.py` hand-set them; set sentences in Archivo.
- **Do** show Player's interface as a bone-bordered print, rotated no more than about 3 degrees.
- **Do** cut new illustration as ink polygons that quote something in Player, filtered through `#torn`, one per card.
- **Do** use the cut slab for every button, inverting on hover.
- **Do** animate in hard steps and only when `prefers-reduced-motion` allows it.
- **Do** keep bone-on-cardinal text at display size only.

### Don't:
- **Don't** apply this system to the desktop app's QML, themes or icon; it is the landing page's world only.
- **Don't** use gradient fills, glass or backdrop blur, or drop shadows.
- **Don't** round cards, prints, slabs or images; radius is for keyboard keys, inline code and the quoted Skip Intro pill only.
- **Don't** put a timecode or small caps label above a heading as an eyebrow. Timecodes belong to the reel's index cells and the step numerals.
- **Don't** add icon glyphs or icon fonts; illustration is cut paper and the only small icons are Player's own (wordmark tile, Skip Intro glyph).
- **Don't** put two near-black fields next to each other.
- **Don't** add testimonials, counts or reviews to fill a card.
