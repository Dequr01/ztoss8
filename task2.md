TASK: Component map and design inventory for ztmetro-src/. READ-ONLY for code.
Do NOT edit any .c or .h file. Do NOT change the Makefile.
You may create only: docs/COMPONENTS.md, docs/gallery/*.png, docs/SPLIT-PLAN-2.md
Never load whole files. Use MAP.md, AGENTS.md, grep -n, and line ranges.
Branch: stay on cleanup/ztmetro-split. Commit docs only.

PHASE A: UI COMPONENT TREE (React Native style)
1. For every screen/surface (Start, App List, Lockscreen, Action Center,
   Switcher, OSK, Passcode, Toast, Splash, Volume HUD, Nav bar, Status bar,
   landscape variants), write a tree like:
   <Screen name>  (file:function, lines)
     <Component> props-like inputs (what data it takes)
       <Child> ...
2. Mark which pieces come from core/zrnmetrocore (shared design system) and
   which are hand-drawn inside ztmetro modules.
3. List repeated UI patterns that are copy-pasted instead of shared
   (tile, row, divider, flyout, header, icon button, etc.) with file:line.
   Say which ones should become shared components in zrnmetrocore.
4. List all design tokens in use (type sizes, spacing, durations, easing).
   Flag hardcoded values that bypass tokens (file:line, value).

PHASE B: STATE AND DATA FLOW
- For each screen: what state it reads (globals, config, sysfs, pipes),
  what events it handles (touch, keys, signals), what it redraws.
- Table: screen | state read | events | redraw trigger.

PHASE C: GALLERY
- Use the existing headless --render mode.
- Render every screen and variant to docs/gallery/<name>.png.
- Also make docs/gallery/INDEX.md: table of name | file | what it shows.
- Make one contact sheet docs/gallery/contact-sheet.png with ImageMagick
  (montage), labeled. If montage is missing, skip and say so.

PHASE D: SECOND-PASS SPLIT PLAN
- For zt_status.c, zt_input.c, zt_turn.c and ztmetro_internal.h:
  - Show internal sections with line ranges.
  - Propose new modules (name, lines, responsibility), split by UI
    component or concern.
  - For internal.h: which declarations are used by only one module and
    can move to that module's header. Count them. 
  - Order: easiest first. Risk: low/med/high. Why.
- Save to docs/SPLIT-PLAN-2.md. Do not execute it.

OUTPUT
- Print a summary: component counts, duplicated patterns found,
  hardcoded token bypasses (count), gallery file list, split plan table.
- Short sentences. Tables and bullets. Say "unknown" instead of guessing.
- If a step fails, note it and continue.