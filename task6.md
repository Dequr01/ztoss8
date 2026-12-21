TASK: Research-driven base upgrade for ztOS UI and app building. Run autonomously.
Work on the S8 (build, run, test there). Never ask me questions.
Goal: UI and app building that is smooth, responsive, and free of edge cases.

HARD RULES
- Never write credentials into any file or log. Use existing ssh keys.
- Do NOT git push. Do NOT merge to main. Work on branch: feature/smooth-base
  (create or reuse). One change per commit.
- Do NOT change: USB charge-only default (10-default-charge.conf),
  lockscreen PIN, user data, partitions, bootloader, kernel.
- Do NOT disable or remove system services. Audits are read-only.
- Never load whole large files. Read docs/MAP.md, AGENTS.md, COMPONENTS.md,
  BUILD-ENV.md, PENDING-S8-VERIFY.md first. Use grep -n and line ranges.
- Keep everything device-agnostic (generic Linux UAPI only).
- Use zt_tokens.h and core/zrnmetrocore for design values. No new literals.
- No change ships without a before/after measurement.
- Visible changes go behind a config flag, default OFF, until I approve.
- State file: docs/SMOOTH-STATE.md. Update after every step. Resume from it.
- Log: docs/SMOOTH-LOG.md (what you did, numbers, decisions). Short entries.

PHASE 0: PREFLIGHT
1. Print pwd, git branch, git log -3, git status -s for every workspace copy
   (/home/defey/ztos-s8, /home/defey/work/ztos-s8). Work in the newer one.
   If they diverge, STOP and report.
2. Check S8 reachable (192.168.100.99, .182, 172.16.42.1). If none, STOP.
3. Read docs/PENDING-S8-VERIFY.md. Note which restructure branches exist
   and whether they are verified.

PHASE 1: VERIFY THE RESTRUCTURE ON THE S8
1. Native build on the S8 from the restructured branch.
2. Render all 22 screens on the S8 for the baseline (docs/gallery/baseline-s8/)
   using main, then using the restructured branch. compare -metric AE.
   Differences must be 0, or documented with a reason.
3. Run the automatable parts of HUMAN-TEST.md (ctlpipe commands, headless
   render). List what still needs human hands in docs/HUMAN-TODO.md.
4. If a regression is found: record it, do not fix it yet, continue.
Commit docs only.

PHASE 2: MEASUREMENT TOOLS (build these before changing anything)
All tools must be cheap and off by default (env var or config flag).
1. Frame-time log in the shell: per frame, record start, end, vsync target,
   and screen name. Flag frames over budget (display refresh period).
   Output: ring buffer dumped to /run/ztmetro/frames.csv on a ctl command.
2. Input-to-photon estimate: timestamp of input event, timestamp of the
   frame that first reflects it. Log per touch-down and per move.
3. Launch timer: tap time to first frame, and tap time to fully ready,
   per app. Output: /run/ztmetro/launch.csv.
4. Touch record and replay:
   - Recorder: capture raw touch events (evdev, with timestamps) to a file.
   - Replayer: inject the same trace into the compositor (uinput, or a
     test hook) with original timing, and in fast mode.
   - Works headless too. Traces stored in tests/traces/.
5. Summary script: scripts/perf-report.sh prints p50, p95, p99 frame time,
   dropped frames, input latency, launch times as a markdown table.
6. Record baseline numbers for: Start scroll, App List scroll, open Action
   Center, switch app, open 3 apps from cold, lockscreen unlock, OSK open,
   rotation. Save to docs/perf/baseline.md.

PHASE 3: RESEARCH (write in my own words, no long quotes, cite title and venue)
Use only open-access sources (USENIX, arXiv, author pages, official docs).
Save to docs/RESEARCH.md. For each paper: 3 bullets max
(finding, applies to ztOS how, effort/risk), then a final ranked list.
Papers to cover:
- Jota et al., CHI 2013: how fast is fast enough, latency in direct touch.
- Deber et al., CHI 2015: perception of latency, direct vs indirect touch.
- Ng et al., UIST 2012: designing for low-latency direct-touch input.
- Touch prediction / finger extrapolation work (ITS 2015 and follow-ups).
- Chrome "Input Framer" and scroll-jank work (Google, 2025/2026).
- FALCON (Microsoft Research): fast app launch via predictive context.
- PREPP (Microsoft Research): app prediction and prefetch.
- zTT, MobiSys 2021: learning-based DVFS with zero thermal throttling.
- Acclaim, ATC 2020: foreground-aware memory reclaim on Android.
- Marvin, ATC 2020: swapping vs killing apps.
- ASAP, ATC 2021: adaptive prepaging for app switch.
- PMR, ATC 2025: parallel memory reclaim.
- Revisiting Storage for Smartphones, FAST 2012.
- Android docs: app startup (starting window, TTID/TTFD), jank detection.
Also search for 3-5 more recent papers (2023-2026) on: mobile UI jank,
frame pacing, touch latency, app launch, mobile DVFS. Add them if solid.
Mark each idea as: ADOPT NOW / LATER / SKIP, with the reason.
Do not mention ghost touch here (separate task).

PHASE 4: BASE IMPROVEMENTS (one commit each, measure each)
Order by payoff. For every item:
 a. Write the hypothesis and metric in SMOOTH-LOG.md.
 b. Implement behind a flag (default OFF).
 c. Measure with Phase 2 tools, flag ON vs OFF, 5 runs each.
 d. Keep only if p95 improves and nothing else regresses. Else revert
    and record why.
Candidates (verify against the code and research before doing each):
1. Input pipeline: coalesce touch events per vsync, attach late input to
   the next frame (Input Framer idea).
2. Instant feedback: pressed state drawn in the first frame after touch-down,
   before any work starts.
3. Render budget guard: skip redraws when nothing changed; pause hidden
   effects (frost/blur) when not visible.
4. Never block the render thread: find disk, pactl, system(), sleep, and
   synchronous IPC on the render or input path. Move them off.
5. Instant first frame: show a cached snapshot window on app tap while the
   app starts (like Android's starting window). Extend ztos-zygote.
6. Touch prediction: at most one frame ahead, clamped, off during
   fast direction changes.
7. Gesture arbiter: one place that decides which gesture wins.
8. Foreground memory protection: cgroup memory.low / priority for the
   foreground app; check zram settings. Report only if risky.
9. Boost tuning: log outcomes next to predictions (frame time, temperature).
   Do NOT retrain the model yet; only add the logging.

PHASE 5: EDGE-CASE HARNESS
1. Build tests/edge/ with replayable traces and scripted scenarios:
   rapid taps, double tap, tap during animation, drag then second finger,
   edge swipes from all sides, palm-like large contact, touch during
   rotation, touch during sleep/resume, lockscreen unlock spam,
   app open while another is opening, back during launch,
   low-memory state, screen off during gesture.
2. Pass rule: no crash, no stuck state, UI returns to idle, no frame
   over 4x budget, no leaked fds (check /proc/<pid>/fd count before/after).
3. Run all scenarios on the S8. Log failures to docs/EDGE-CASES.md with
   trace name, expected, actual, suspected file:function.
4. Fix failures one at a time (own commit, re-run the full set after each).
   If a fix needs a visible change, put it behind a flag.

PHASE 6: APP-BUILDING BASE (so new apps are easy and consistent)
1. App template in templates/ztapp/: minimal main loop, lifecycle hooks,
   tokens, one example screen, headless --render support,
   instant-first-frame hook, frame-time logging, touch replay support.
2. Dev loop script scripts/dev.sh <app>: incremental build, push to S8,
   restart the app, take a screenshot, print frame stats. Target: under
   10 seconds for a one-file change.
3. Shared components in core/zrnmetrocore: add ONLY ones that duplicate
   today (see COMPONENTS.md, 9 duplicates). Each gets: header doc comment,
   RN-style usage note (props to C args), headless render test, replay test.
   Default look must match the current look pixel for pixel. Migrate callers
   one by one with 0-pixel-diff gates.
4. docs/APP-GUIDE.md: how to build a new app in 10 steps. Short.
5. Add to AGENTS.md: the rules for parallel agents (one module per task,
   run perf-report before and after, never skip the edge-case harness).

STOP RULES
- S8 unreachable for 3 retries.
- A change causes a crash loop or an unresponsive UI: revert it, restore
  the last good build on the S8, record it, continue with the next item.
- 3 candidates in a row fail the measurement rule.
- Anything would touch the protected items listed in HARD RULES.

FINAL REPORT (one markdown block)
- Table: item | flag name | p95 before | p95 after | kept or reverted
- Baseline vs final numbers: frame time p50/p95/p99, input latency,
  launch times (cold and warm)
- Edge-case results: scenarios passed, failed, fixed
- Research: ranked ADOPT NOW list, and what was done from it
- What needs my hands (HUMAN-TODO.md), and flags waiting for my approval
- Recommended next step
Short sentences. Tables and bullets. Say "unknown" instead of guessing.