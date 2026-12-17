# Pending Tests

This is the verification queue, not a test history. It contains only checks that still need to be run. **When a check passes, remove it from this file entirely.** Do not retain completed items as checked boxes or move them into an archive here.

A code review or commit is not a build/device test. Record failures only while they remain unresolved, with enough detail to reproduce them.

## Phase 1 — Build-system reliability

- [ ] Build and run the ARMHF target.
- [ ] Build the trimmed MuPDF configuration for AArch64 and ARMHF; verify PDFs using grayscale masks, transparency, and CMYK source content, plus EPUB/Markdown documents with embedded raster/SVG resources and CBZ/CBR pages. Confirm that print-oriented spot-colour/overprint simulation is intentionally absent.

## Phase 2 — State, persistence, and failure robustness

### Document-open and render-failure handling

- [ ] As a non-root user (or with `setpriv`), verify an unreadable PDF exits with code `3`.
- [ ] Open a password-protected PDF and verify exit code `5`.
- [ ] Use a PDF with a deliberately broken middle page: verify the placeholder appears, navigation can move past it, and reopening does not get stuck on that page.
- [ ] Test a dual-page spread containing one broken page and one valid page.
- [ ] Trigger a recoverable content/image error and verify the on-screen warning marker and corresponding log entry.
- [ ] Test an empty PDF and PDFs with malformed or non-positive page dimensions; verify safe rejection/fallback without a crash.
- [ ] If a suitable sample is available, exercise the render-failing PDF/page path and verify its stable exit/recovery behaviour.
- [ ] Recheck invalid-path diagnostics in `<datadir>/ermreader.log`, separately from invalid CLI-option diagnostics.

### Persistence

- [ ] Verify state saving after normal exit and forced termination during/after the debounce and atomic-write window.
- [ ] Verify `face_buttons_rotate` defaults to `0`, is saved as `1` after a launch with `-face-button-rotation`, and is restored on the next launch; verify `-face-button-rotation=false` overrides a saved `1`, then persists `0` on exit; verify bare `-face-button-rotation` and `-face-button-rotation=true` both enable it, while invalid boolean values are rejected. Confirm older settings files without the key retain the default `0`.
- [ ] Verify Hotkey+X toggles the cover-page offset, resets spread positioning, persists the setting across launches, and leaves normal X zoom unchanged when Hotkey is not held.

### SDL controller mappings

- [ ] Build with the target toolchain after the controller-mapping changes.
- [ ] Verify a known unmapped controller is recognised when a valid mapping is supplied through `SDL_GAMECONTROLLERCONFIG`.
- [ ] Repeat the mapping test using `SDL_GAMECONTROLLERCONFIG_FILE`.

## Phase 3 — Reading and navigation

### Controller input consistency

- [ ] Verify X/Y short-press zoom, hold-repeat timing, and release behaviour; pressing Hotkey cancels pending zoom without a delayed repeat.
- [ ] While X/Y is held, open the TOC or Help; verify pending zoom is cancelled and does not resume when the overlay closes.
- [ ] Verify L1/R1 are previous/next at 0° and 90°, next/previous at 180° and 270°, independent of face-button rotation; verify RTL reverses each mapping.

- [ ] Verify normal D-pad scrolling/navigation follows reader orientation at all four rotations with face-button rotation both disabled and enabled. Verify Hotkey+D-pad chords use the face-button rotation setting (physical directions when disabled, rotated directions when enabled) and suppress the paired button's normal action and any held-repeat.
- [ ] Verify ABXY and Hotkey+ABXY bindings stay physical with face-button rotation disabled and rotate with it enabled.

### Exit binding

- [ ] Verify standalone B exits the reader from normal reading but closes TOC and Help; A selects a TOC entry and does not dismiss Help; Hotkey+B still toggles night mode while reading; Start still opens/closes the TOC; and Guide remains an optional exit control.

### Table of contents

- [ ] With a PDF containing an outline, test D-pad selection, expand/collapse, and hold-repeat at 0°, 90°, 180°, and 270° with the default control rotation disabled; D-pad directions must still follow reader orientation.
- [ ] Repeat TOC navigation at all four rotations with `-face-button-rotation`; D-pad behaviour must be identical with the option enabled or disabled.
- [ ] Verify opening the TOC does not resolve destinations eagerly; selecting an entry resolves only that entry and jumps correctly.
- [ ] Verify Y in the TOC finds and selects the deepest section matching the current page, expands its ancestor path, and works after navigating to another page; repeat at all four rotations with face-button rotation both disabled and enabled.
- [ ] Verify repeated Y presses reuse cached destinations, including entries whose destinations cannot be resolved; changing EPUB/Markdown/TXT layout rebuilds the TOC and invalidates the old destination cache.
- [ ] Test TOC open/close, selection, expand/collapse, and other state transitions across rotations.
- [ ] Verify TOC and Help each show one controller-hint line at the bottom (including L1/R1 panel width controls), with no duplicate hints at the top; check that font size adapts smoothly to the actual hint length and available width, without clipping/overlap at minimum and maximum panel widths and all reader rotations.

## Continuous vertical scrolling and strip caching

- [ ] Build the continuous-scrolling branch natively and with the AArch64/ARMHF target toolchains.
- [ ] Verify vertical D-pad scrolling is continuous across multiple pages in single-page mode; check the first and final document boundaries and held-repeat.
- [ ] Verify the default 20% viewport scroll step feels consistent on vertical and horizontal panning; confirm held-repeat continues in smaller increments and `-step=<fraction>` overrides the default.
- [ ] Verify horizontal dual-page spreads remain side-by-side while vertical scrolling crosses consecutive spreads; check RTL visual order and both cover-offset states.
- [ ] Verify incompatible fixed-layout pairs and odd final pages remain separate virtual stops with the expected scale; verify later compatible pairs are still grouped.
- [ ] Verify single-page horizontal D-pad input pans oversized pages first, then turns to the adjacent page on an outward press within the inner half of the visible page border at the reached edge; check both directions, LTR/RTL, all reader rotations, preservation of the vertical position (clamped for shorter pages), and entry from the opposite horizontal edge. In dual-page mode, verify panning across an oversized spread and turning to the adjacent spread only on an outward press within the inner half of the visible page border at the reached edge; verify spreads that fit the viewport turn immediately, incompatible fixed-layout pairs remain separate stops, cover offset and odd final pages work, vertical position is preserved/clamped, and entry is from the opposite horizontal edge. Confirm subtle outlines track visible page boundaries on all four sides while scrolling, including partial top/bottom edges and adjacent pages; confirm L1/R1 still enter at the top.
- [ ] Verify L1/R1 navigation, TOC jumps, zoom, fit-mode changes, rotation, window resize, and reflowable font/layout changes keep the viewport anchored to a sensible page position.
- [ ] Verify L1/R1 and L2/R2 enter at the requested top corner in LTR and RTL: next page top-left in LTR / top-right in RTL; previous page top-right in LTR / top-left in RTL. Repeat at all four reader rotations to confirm rotation-aware page progression is unchanged.
- [ ] Verify EPUB/Markdown/TXT continuous scrolling after initial viewport pagination, including dual-page mode.
- [ ] Verify saved page/offset restoration after exit and relaunch in single-page and dual-page modes.
- [ ] Verify EPUB/Markdown/TXT startup performs only the actual viewport layout (no provisional A4 pagination), while `-page-count` and `-export` still explicitly paginate and report/export the requested page correctly.
- [ ] Check visual seams, page spacing, centering, clipping, page warnings, and render-error placeholders while a viewport intersects two or more pages.
- [ ] Use a document with a broken or invalid middle page; verify continuous geometry still builds, the failed page shows its placeholder, and scrolling can continue to later pages.
- [ ] Verify the strip cache reuses previously rendered rows during small forward and backward scrolls, renders only newly exposed strips, and correctly handles jumps larger than the cache window.
- [ ] Verify strip-cache invalidation after horizontal panning, zoom/fit changes, rotation, viewport resize, RTL/layout changes, cover offset, and night-mode toggles; no stale pixels may remain.
- [ ] Verify strip boundaries do not introduce seams, gaps, duplicated rows, or page-warning clipping across page and spread boundaries; repeat with incompatible pairs and a broken middle page.
- [ ] Confirm the strip cache stays within its 5 MiB cache budget on representative display sizes and falls back to uncached rendering when over budget or allocation fails.
- [ ] Test scrolling on the TrimUI Smart Pro / Brick; compare redraw stutter and memory use with the uncached renderer.

## Phase 4 — Rendering and performance

### MuPDF anti-aliasing

- [ ] On the TrimUI Smart Pro / Brick, compare text and image rendering at `-aa=0`, `-aa=4`, and `-aa=8`; confirm the setting affects both document content and UI text and that the default matches the current rendering.

### SDL renderer and VSync environment preferences

- [ ] On each target SDL2 build, launch with `SDL_RENDER_DRIVER=opengles2` and confirm startup logs show the requested hint and the actual renderer; repeat with an unavailable renderer name and confirm SDL's fallback is clearly visible in the logs; then unset `SDL_RENDER_DRIVER` and confirm SDL selects its platform default.
- [ ] Launch with `SDL_RENDER_VSYNC=1` and `SDL_RENDER_VSYNC=0`; confirm the logged preference changes and compare it with the actual `SDL_RENDERER_PRESENTVSYNC` flag. Verify unset variables retain SDL defaults.
- [ ] Confirm launcher-provided SDL hints are not overwritten by ermReader and that headless `-export` / `-page-count` modes do not initialise SDL or emit renderer diagnostics.

### Headless page export

- [ ] Build with the `-export` changes and verify `db_export_image` links against `fz_save_pixmap_as_png`.
- [ ] Export a normal PDF: page 1 by default, `-export-page=N`, and `-export-size=WxH`; verify the output is a valid PNG, preserves aspect ratio, and fits within the requested box (allowing the documented one-pixel ceil rounding).
- [ ] Run export with no display (no `DISPLAY`, no KMS access, over SSH); confirm SDL is not initialised and settings/state files are not modified.
- [ ] Verify a page beyond the end exits with code 1; missing, unreadable, and password-protected PDFs exit with codes 2/3/5; a PDF with a broken target page exits with code 9.
- [ ] Verify an unwritable or non-existent output directory exits with code 12 and leaves no `.part` file; a successful export also leaves no `.part` file.
- [ ] Verify a page with recoverable content errors still exports a partial PNG.
- [ ] Time one export on the A53 device with `-cache=8` for both a small and a large PDF.
- [ ] `-page-count` prints the page count of a normal PDF and exits 0; missing, unreadable and password PDFs exit 2/3/5 with nothing on stdout; with no display it does not initialise SDL or touch settings/state.

### Page-turn positioning and adaptive spreads

- [ ] Verify the page-turn entry rule for compatible spreads in horizontal layout, forward/backward turns, LTR/RTL, and viewport edges. Select the page with the most top-right-centred position in LTR (with the reading-side equivalent in RTL), then enter at its top reading-side corner.
- [ ] For incompatible fixed pairs, verify each page is a separate stop and uses the single-page entry path.
- [ ] Confirm the partner page remains reachable by panning when a compatible spread initially extends outside the viewport.
- [ ] In single-page RTL, verify horizontal arrival side follows the direction of the key pressed.
- [ ] Complete the dual-page zoom-anchor matrix across compatible horizontal spreads, different pan positions, and viewport edges, including differing non-stacking dimensions.
- [ ] Test an odd-page document's unpaired final page in horizontal layout, all fit modes, zoom/pan, LTR/RTL, and after page skipping.
- [ ] Verify fixed horizontal pairing slots: default 1–2, 3–4, etc.; cover-offset 2–3, 4–5, etc. Page 1 must remain a single page in cover-offset mode. Incompatible stacking-axis dimensions must split a pair without re-pairing across slots; later compatible pairs remain paired.
- [ ] Verify unpaired pages retain the normal dual-page slot scale, including fit modes, zoom anchoring, pan bounds, page indicator, and page-turn entry.
- [ ] Verify a one-page PDF in dual-page mode uses one unpaired virtual spread slot at the normal dual-page scale.
- [ ] Test paired/unpaired transitions with D-pad and shoulder controls in LTR and RTL.
- [ ] Verify the 24-rendered-pixel stacking-axis compatibility tolerance in horizontal spread and single-page modes.

### UI feedback and rotation

- [ ] Verify the page-change indicator appears after L1/R1 navigation, L2/R2 skips, and TOC selection; continuous D-pad scrolling should not trigger a page-turn indicator on every movement. Slow rendering must not consume its visible duration before presentation.
- [ ] Verify action-feedback messages are replaced correctly by rapid successive actions.
- [ ] Verify action-feedback messages expire while idle without leaving stale UI.
- [ ] Recheck page indicator, TOC, and help overlay placement/readability at all reader rotations after the current build.

### Build and performance

- [ ] Build after the Phase 4 cleanup and latest backend/overlay changes.
- [ ] Verify reader rotation 0°→180° and 90°→270° does not recreate framebuffers when logical dimensions are unchanged; verify quarter-turns recreate only when dimensions change.
- [ ] Exercise framebuffer allocation failure during reader rotation and window resize (with fault injection if available); verify the previous framebuffer remains valid and no later render/resize path dereferences null resources.
- [ ] Verify the per-page bounds cache on-device and compare spread/page-turn performance with the last known-good build.
- [ ] Alternate rendering both pages of a dual-page EPUB spread with differing page bounds; verify each render uses its own page dimensions after both cold and warm display-list cache hits, and that no `render rectangle is outside the page bounds` placeholder appears. Repeat after navigating away and back.
- [ ] Verify near-matching fixed-layout pages pair when their rendered stacked-axis dimensions differ by up to 24 pixels, while larger mismatches remain unpaired; test horizontal spreads, cover offset, and zoom changes.
- [ ] Verify Hotkey+L1 toggles between single-page and dual-page mode, resets spread offsets, updates the layout, and persists the final mode across launches.
- [ ] Verify Help selection begins scrolling when the selected row reaches approximately 75% of the viewport height at minimum, default, and maximum GUI font sizes; verify scrolling remains reversible and never clips the selected row.
- [ ] Verify Hotkey+D-pad Left rotates clockwise and Right rotates counter-clockwise at all reader rotations; while Hotkey is held, D-pad and L1/R1 inputs perform only their shortcut (no normal scrolling or page turn); normal D-pad navigation remains scrolling, and reading font family can be changed and persisted from Options for reflowable documents only.
- [ ] Profile alternating between both pages of a dual-page spread and verify the two-entry display-list LRU avoids rebuilding either page until the cache is displaced; compare page-turn latency and memory use on the Cortex-A53 device.
- [ ] Verify TOC/Help selection and hold-repeat, menu navigation, panel resizing, and page-indicator/action-message expiry update only the overlay; confirm the PDF content render count and content-texture uploads remain unchanged during overlay-only updates. Verify an empty overlay causes no overlay texture upload or composition copy.
- [ ] Verify X/Y zoom displays the current zoom percentage in the action overlay for single pages and dual-page spreads; confirm held-repeat updates the percentage, and no message is shown when zoom is clamped at either limit.
- [ ] Profile page-turn latency with different MuPDF store sizes, especially in dual-page mode.



## CBZ / comic-book archives

- [ ] Build MuPDF with the CBZ handler enabled for native, AArch64, and ARMHF; verify the application opens a valid `.cbz` archive without an additional runtime library.
- [ ] Open CBZ archives containing JPEG, PNG, and mixed image entries; verify every page renders and archive order is natural and consistent.
- [ ] Verify page count, page navigation, export, saved reading position, rotation, night mode, and single-/dual-page presentation with CBZ documents.
- [ ] Test archives with directories, non-image entries, unsupported image formats, unusual filenames, and filenames containing spaces or non-ASCII characters.
- [ ] Test empty, corrupt, truncated, and malformed CBZ archives; verify clean document-open failure without a crash.
- [ ] Test a large CBZ archive on the Cortex-A53 device; record archive size, image count, first-open latency, page-turn latency, and peak memory if measurable.

## CBR / RAR comic-book archives

- [ ] Build static libarchive, MuPDF with `archive=yes`, and ermReader for native, AArch64, and ARMHF; verify the final executable has no `libarchive.so` runtime dependency.
- [ ] Open representative RAR4 and RAR5 `.cbr` files, including stored and compressed image entries; verify all pages render and archive ordering is natural and consistent.
- [ ] Verify CBR page count, navigation, export, saved reading position, rotation, night mode, and single-/dual-page presentation.
- [ ] Test non-image entries, directories, unusual filenames, spaces, non-ASCII names, missing entries, and unsupported compression methods.
- [ ] Test empty, corrupt, truncated, malformed, encrypted, and password-protected RAR archives; verify clean failure without a crash or hang.
- [ ] Test a large CBR archive on the Cortex-A53 device; record archive size, image count, first-open latency, page-turn latency, and peak memory if measurable.

## Unicode UI text rendering (cached batch surface; pending verification)

- [ ] Build natively and for AArch64/ARMHF; confirm the MuPDF HTML handler is enabled and the cached UI text renderer links without adding SDL_ttf.
- [ ] Open a TOC with many entries; confirm the first render is acceptable and repeated frames do not trigger visible slowdowns.
- [ ] Use a document with outline titles containing accented Latin, Greek, Cyrillic, CJK, Hebrew, and Arabic text; verify glyph coverage, shaping, combining marks, and bidirectional ordering in the TOC.
- [ ] Verify help, page indicators, action messages, page warnings, and render-error messages use the selected built-in or external reading font, with MuPDF fallback for missing glyphs.
- [ ] Repeat with an external font family, a directly selected font file, and custom user CSS; verify the UI and reflowable content use consistent font selection and fallback.
- [ ] Check clipping and readability for long/mixed-script titles, narrow TOC panels, all reader rotations, and both light and night presentation; confirm text remains inside its intended UI regions.
- [ ] Measure TOC/help redraw cost on the Cortex-A53 device with a large outline; verify text is batched per surface rather than opening a separate HTML document for each label.

## EPUB / Markdown / reflowable documents

- [ ] Build natively and on the target toolchains; confirm the HTML, EPUB, Markdown, and TXT handlers and Charis SIL font are present.
- [ ] Open `.md` and `.markdown` files containing headings, emphasis, code, lists, GFM tables/task lists, links, raw HTML, and relative images; verify reflow, image loading, font controls, scrolling, page counting, and PNG export.
- [ ] On a large EPUB, save a position near the beginning, middle, and end; reopen at the same viewport and verify the restored location is accurate after the first viewport layout.
- [ ] Repeat saved-position restoration with dual-page mode enabled; verify the restored position is not displaced by the temporary A4 pagination.
- [ ] Open an EPUB with a table of contents, then rotate the reader and toggle dual-page mode; verify selecting TOC entries navigates to the current reflowed page numbers and the TOC remains open/closed as it was.
- [ ] On EPUB, Markdown, and TXT, toggle single-page / dual-page mode repeatedly while staying on the same content; verify layout changes preserve the original reading anchor without cumulative page drift, then navigate to another page and repeat to confirm the anchor updates only after user navigation.
- [ ] Verify TOC rebuilding after re-layout does not crash when the EPUB has no outline or an empty outline.
- [ ] Time initial opening/layout of a large EPUB on the Cortex-A53 device; record document size, chapter/page count if known, viewport dimensions, and elapsed time. Compare the initial A4 pagination plus viewport layout cost.
- [ ] Verify page-count reports the documented initial 595x842-point EPUB pagination count and that the in-reader count may differ with viewport size, rotation, or dual-page mode.
- [ ] Check embedded EPUB fonts and a custom user CSS @font-face font on the target device.
