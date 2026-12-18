TASK: Cleanup of ztmetro.c into modules. Run autonomously, phase by phase.
Do not ask me questions. Do not stop between phases unless a STOP rule fires.

GOAL
- Split ztmetro-src/ztmetro.c (~23,690 lines) into maintainable modules.
- Behavior must be IDENTICAL. This is a refactor, not a rewrite.
- Result: a clean base so UI work and parallel agents can edit separate files.

HARD RULES
- Do NOT change logic, layout, timings, or visuals.
- Do NOT touch core/zrnmetrocore.{h,c} except adding includes if required.
- Keep everything device-agnostic. Do not add device-specific code.
- Do NOT git push. Do NOT touch device user data, lockscreen, USB config.
- Never load the whole file. Use grep -n, ctags, and line ranges.
- Never put credentials in any file. Use existing ssh config/keys for the S8.
- Short comments only. Keep existing code style.

STATE FILE (resume support)
- Keep ztmetro-src/CLEANUP-STATE.md updated after every step.
- Contents: current phase, modules done, modules remaining, last good commit, failures.
- On start, read it. If it exists, resume from there.

PHASE 0: SAFETY
1. git checkout -b cleanup/ztmetro-split
2. Commit current uncommitted work on a separate branch first if the tree is dirty: git stash is NOT allowed. Use a "wip-before-cleanup" commit.
3. Record baseline:
   - full native build command and result
   - nm -g output of the built ztmetro binary -> baseline-symbols.txt
   - binary size, build time
   - any existing --render or headless mode that exercises ztmetro
4. If the baseline does not build, STOP and report.

PHASE 1: MAP
- Create ztmetro-src/MAP.md:
  - sections with exact line ranges (no gaps)
  - functions per section, flag any over 200 lines
  - file-scope globals/statics: who reads, who writes
  - structs/enums/typedefs and users
  - section-to-section dependency graph, mark leaf sections and cycles
  - dead code (#if 0, unused statics), duplicate blocks
  - hardcoded device-specific values
- Commit: "cleanup: add MAP.md"

PHASE 2: PLAN
- Create ztmetro-src/SPLIT-PLAN.md:
  - target modules with file names (e.g. osk.c/.h, actioncenter.c/.h, ...)
  - extraction order: leaf sections first, most coupled last
  - for each: line range, globals needed, public API, risk
- Shared state strategy:
  - Put shared types and globals in one internal header: ztmetro_internal.h
  - Globals: define once in ztmetro_state.c, declare extern in the header.
  - Prefer passing a context struct only if it is trivial. Do not redesign state.
- Commit: "cleanup: add SPLIT-PLAN.md"

PHASE 3..N: EXTRACT, ONE MODULE PER PHASE
For each module in plan order:
1. Move the code verbatim into <module>.c and write <module>.h with only what other files need.
2. static functions used elsewhere become non-static with a "zt_<module>_" prefix ONLY if a name clash is likely; otherwise keep the name.
3. Update Makefile so each .c builds to its own .o and links into the same binary. Keep the same flags and libs. Use incremental rules.
4. GATES (all must pass):
   a. Full native build succeeds with zero NEW warnings (compare to baseline with -Wall).
   b. nm -g symbol set equals baseline-symbols.txt, plus only the intended new non-static names. Report any removed symbol as a failure.
   c. Line count check: lines moved out of ztmetro.c equal lines in the new file, minus added includes/externs.
   d. Smoke test: run any existing headless/--render mode. If none exists, do a compile-only check and add the module to the HUMAN-TEST list.
5. If all gates pass: commit "cleanup: extract <module>" and update CLEANUP-STATE.md.
6. If any gate fails: try to fix ONCE. If still failing, git reset --hard to the last good commit, record the failure and reason in CLEANUP-STATE.md, then skip to the next module.
7. Never combine two modules in one commit.

PHASE N+1: DEAD CODE (after all extractions)
- Remove only code that is provably unused: unreferenced statics (compiler warns), #if 0 blocks.
- Same gates. One commit per category.
- Do NOT dedupe copy-pasted blocks. Only list them in MAP.md.

PHASE N+2: DOCS AND RULES
- Update MAP.md to the new file layout.
- Create ztmetro-src/AGENTS.md (short, under 60 lines):
  - Never load whole files. Read MAP.md first, then only needed line ranges.
  - Device-agnostic rule.
  - Design tokens live in core/zrnmetrocore.
  - One module per task. Build and render-check after each change.
  - File layout table: module -> responsibility.
- Create ztmetro-src/HUMAN-TEST.md: on-device checklist for everything that was compile-only.

STOP RULES (stop and report, do not continue)
- Baseline build fails.
- 3 modules in a row fail their gates.
- Any step would require changing behavior or logic.
- Disk full, ssh to the S8 lost for more than 3 retries.

FINAL REPORT (print in one markdown block)
- Table: module | lines | status (done / skipped / failed) | commit hash
- ztmetro.c line count before and after
- Build time before and after
- List of skipped modules and why
- Items in HUMAN-TEST.md
- Recommended next step

Rules for output: short sentences, bullets, tables. Say "unknown" instead of guessing.