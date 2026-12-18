---
version: 1
slug: "site-index-html"
primary_target: "site/index.html"
related_targets: []
---

# Player landing page (site/index.html)

Scope: the public landing page for Player at 406labs.github.io/player (issue #125). Mode: Persuade.
Audience: people who aren't developers, arriving to see what Player does and download it; returning users looking for a new version, the guide or release notes.
Job: understand Player in one screen, download the right package for this computer, get past the first-launch warning.
Proof: Player's own interface (screenshots in site/media; fresh 1.3 captures pending), real shortcuts and real requirements. No testimonials, counts or reviews exist; invent none.
Constraints: static HTML, downloads baked per stable release by site/build.py, main content works without JavaScript, phones, light and dark, reduced motion, WCAG AA. Lead with watching series. Mention the Beta channel. GoatCounter analytics only when configured, disclosed on the page.
Open decisions: GoatCounter site code; fresh screenshots of Player 1.3 (skip intro, subtitle sync, History, mini player).

## Direction contract

THESIS: The page is the opening title sequence of a film: flat colour fields, black cut-paper shapes and skinny caps, one idea per card, each card stamped with a timecode. Its hook is the joke the product earns: "Skip the intro." It refuses the dark hero with an app window and a row of feature cards.

OWN-WORLD: Cardinal orange, ink black, bone, olive, midnight blue and ochre as flat silk-screened fields with faint grain; every card owns one field. Shapes are straight-cut paper polygons (Player's play triangle, a reaching hand, skip and waveform slips) in ink. Display and labels in condensed caps sitting slightly off the baseline; running copy in a narrow grotesk. Screenshots are pasted on as bone-bordered prints. A jittering hand-drawn line marks the live element. Buttons are cut black slabs with bone caps. No gradients, glass, shadows or rounded cards.

STORY: The visitor reads "Skip the intro." over Player skipping one, understands it plays their own series and music, presses the download for their computer (or switches system), scrolls acts that show resume, skip, subtitle sync and music, learns how to get past the first-launch warning, checks requirements in the end credits, and finds the guide, release notes, source and issues.

FIRST VIEWPORT: Cardinal field, full width. Top: Player tile wordmark left, caps links right. Left 6 columns: "SKIP THE INTRO." in condensed caps at ~150px over two lines, one sentence of copy, the black DOWNLOAD FOR MAC slab with its jitter line, the version/requirement line and "Windows · Linux · all downloads". Right: a giant ink cut-paper play triangle slicing in from the right edge with a cut-paper hand reaching into it; the skip-intro screenshot pasted across the triangle's lower edge; Player's own "Skip Intro" pill sits at the hero's bottom right and jumps to downloads. A timecoded index strip of the acts closes the viewport bottom.

FORM: Title sequence, challenger fused from catalog world posters-covers-sleeves-saul-bass-title (verdict: competitive), chosen by the user on re-roll round 1. seed:0a1c06d620cfa8ac

FINISH: "unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance"
