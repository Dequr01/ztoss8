# ztOS UI Smoothness, Latency & Launch Research (`docs/RESEARCH.md`)

Open-access literature review covering touch latency, frame pacing, app launch, memory reclaim, storage I/O, and mobile DVFS. Every entry uses three bullets (**Finding**, **Applies to ztOS**, **Effort/Risk**) and a decision (**ADOPT NOW** / **LATER** / **SKIP**).

---

## Core Literature

### 1. *How Fast Is Fast Enough? A Study of the Effects of Latency in Direct-Touch Pointing Tasks* — Jota, Ng, Dietz, Wigdor (CHI 2013)
- **Finding**: End-to-end direct-touch task efficiency degrades measurably once latency passes roughly 25–50 ms, especially on small targets and longer drags, forcing users into slow "wait-and-see" refinement.
- **Applies to ztOS**: Sets the hard target for `zt_input.c` + `output_frame()` (`< 25 ms` drag input-to-photon on the S8's 60 Hz / 16.67 ms display) and justifies measuring input-to-photon per touch-down and move.
- **Effort/Risk**: Low (metric & target only). **Decision: ADOPT NOW** — defines our Phase 2/4 latency budget.

### 2. *How Much Faster Is Fast Enough? User Perception of Latency & Latency Improvements in Direct and Indirect Touch* — Deber, Jota, Forlines, Wigdor (CHI 2015)
- **Finding**: Direct-touch dragging has a just-noticeable difference (JND) near 11 ms versus ~69 ms for discrete tapping (indirect touch: ~55 ms drag, ~96 ms tap); incremental cuts as small as ~8.3 ms remain perceptible.
- **Applies to ztOS**: Prioritize continuous drag paths (Start scroll, App List scroll, Action Center pull, Cover-Flow) over discrete taps, and value even half-frame (8 ms) reductions in `output_frame()`.
- **Effort/Risk**: Low (prioritization guidance). **Decision: ADOPT NOW** — focuses Phase 4 on continuous drags and first-frame feedback.

### 3. *Designing for Low-Latency Direct-Touch Input* — Ng, Lepinski, Wigdor, Sanders, Dietz (UIST 2012)
- **Finding**: User preference and drag accuracy keep improving well below 10 ms; when full-fidelity rendering cannot finish inside that budget, immediate low-fidelity feedback bridges the gap until the full frame arrives.
- **Applies to ztOS**: Matches rendering immediate pressed state (`instant_feedback`) on `touch_begin` before `PRESS_DELAY_MS` or layout work, and drawing a lightweight snapshot immediately on app tap.
- **Effort/Risk**: Low–medium (risk: brief press flash during scroll start; gate behind flag). **Decision: ADOPT NOW** — underpins instant feedback and instant first frame.

### 4. *Reducing Latency with a Continuous Prediction* (ITS 2015) & *Next-Point Prediction Metrics / Finite-Time Derivative Estimation* — Cattan et al. (ITS 2015); Nancel et al. (UIST 2016, UIST 2018)
- **Finding**: Short-horizon linear/derivative finger extrapolation reduces perceived drag lag, while naive prediction introduces overshoot and jitter during direction reversals unless evaluated on spatial error and carefully filtered/clamped.
- **Applies to ztOS**: Add optional 1-frame-ahead clamped extrapolation (`<= 16 ms`) in `zt_input.c` for dragging, automatically disabled on high acceleration/direction reversals.
- **Effort/Risk**: Medium (wrong clamp feels springy or jumpy; keep behind default-OFF flag). **Decision: LATER** — test in Phase 4 (`touch_predict`) only after real latency and coalescing are measured.

### 5. *Chrome "Input Framer", "Input Vizard", and Android Scroll-Jank Architecture* — Google Chromium Engineering (2025/2026)
- **Finding**: Irregular input arrival causes events arriving just after vsync to miss a frame and show stale scroll offsets; routing input directly to the compositor thread (Input Vizard), coalescing events per vsync, and briefly waiting for late input (Input Framer) sharply reduces scroll jank.
- **Applies to ztOS**: `ztmetro` already runs input and rendering in one process (like Input Vizard); adding per-vsync touch coalescing in `zt_input.c` + flushing cleanly at `output_frame()` directly removes multi-event stalls and stale drags.
- **Effort/Risk**: Low–medium (risk: slightly later frame start if waiting too long; coalesce without delaying past refresh). **Decision: ADOPT NOW** — highest-payoff compositor pipeline fix.

### 6. *FALCON: Fast App Launching for Mobile Devices Using Predictive User Context* — Yan, Chu, Ganesan, Kansal, Liu (ACM MobiSys 2012)
- **Finding**: Pre-launching and refreshing content for likely-next apps using context (time, location) hides long mobile startup latency, though blind pre-launching hurts battery and RAM.
- **Applies to ztOS**: Full context prediction is excessive on 3.5 GB RAM alongside Waydroid, but keeping `ztos-zygote` warm and pre-baking cached snapshot windows achieves instant perceived launch with negligible RAM.
- **Effort/Risk**: High for full predictor; low for zygote + snapshot. **Decision: SKIP** (context pre-launcher) / **ADOPT NOW** (zygote + starting snapshot idea only).

### 7. *Practical Prediction and Prefetch for Faster Access to Applications on Mobile Phones (APPM / PREPP)* — Parate, Böhmer, Chu, Ganesan, Marlin (ACM UbiComp 2013)
- **Finding**: Lightweight adaptive app prediction (`APPM`) needs no offline training or GPS, and triggering network/content prefetch on screen unlock hides loading latency within mobile power budgets.
- **Applies to ztOS**: Unlock-triggered prefetch of tile metadata or app lists is useful later, once launch times are logged and cold vs. warm gaps are clear.
- **Effort/Risk**: Medium (risk: background wakeups hurting idle battery). **Decision: LATER** — revisit only after baseline TTID/TTFD metrics show where startup time goes.

### 8. *zTT: Learning-based DVFS with Zero Thermal Throttling for Mobile Devices* — Kim et al. (ACM MobiSys 2021)
- **Finding**: Joint CPU+GPU deep RL frequency scaling that anticipates thermal limits prevents sudden throttling cliffs while sustaining target frame rates at lower average power (23.9% reduction reported).
- **Applies to ztOS**: `zrnperfd` + `iblog.{h,c}` already collect CPU/GPU/battery telemetry for IntelligentBoost; logging shell frame `p95` and over-budget counts next to `ib_rung` and thermal zones prepares clean offline training data without retraining yet.
- **Effort/Risk**: Low for logging; high for live RL control. **Decision: ADOPT NOW** (outcome logging only; keep retraining **LATER**).

### 9. *Acclaim: Adaptive Memory Reclaim to Improve User Experience in Android Systems* — Liang et al. (USENIX ATC 2020)
- **Finding**: Server-oriented Linux reclaim triggers page re-faults and synchronous foreground direct reclaims on mobile; reserving headroom for the foreground app (Foreground Aware Eviction) and tuning reclaim size/frequency cuts app launch latency up to 58.8%.
- **Applies to ztOS**: Maps directly to cgroup v2 `memory.low` protection for `ztmetro` and the active foreground app (while keeping Waydroid softly capped via `memory.high` in `device-scripts/ztos-memory-policy`).
- **Effort/Risk**: Low to audit, medium to enforce (risk: starving Waydroid on 3.5 GB RAM). **Decision: ADOPT NOW** (audit + conservative `memory.low` behind flag if safe).

### 10. *End the Senseless Killing: Improving Memory Management for Mobile Operating Systems (Marvin)* — Lebeck et al. (USENIX ATC 2020)
- **Finding**: Proactive ahead-of-time swapping paired with runtime-aware garbage collection and object-granularity working-set estimation keeps 2x more apps alive than aggressive killing and reclaims memory much faster than reactive file swap.
- **Applies to ztOS**: Full runtime/GC co-design does not fit heterogeneous Wayland/Qt/Android apps; keeping `zram0` (`lzo-rle`/`zstd`, `page-cluster=0`) tuned cleanly captures the practical part without modifying app runtimes.
- **Effort/Risk**: Very high (requires custom managed runtime). **Decision: SKIP** — verify `zram0` policy instead.

### 11. *ASAP: Fast Mobile Application Switch via Adaptive Prepaging* — Jeong et al. (USENIX ATC 2021)
- **Finding**: Demand-paging evicted file and anonymous pages one-by-one stalls app switches; adaptively prepaging the estimated switch working set cuts app switch latency by 22–28% on real Android hardware.
- **Applies to ztOS**: Kernel-level prepaging changes violate the no-kernel-change rule here; userspace mitigation is keeping foreground/recent `ztmetro` assets warm in RAM and avoiding redundant swap faults via `page-cluster=0` (already set in `ztos-memory-policy`).
- **Effort/Risk**: High (needs kernel patch). **Decision: SKIP** (kernel change out of scope; revisit only if kernel work opens).

### 12. *PMR: Fast Application Response via Parallel Memory Reclaim on Mobile Devices* — USENIX ATC 2025
- **Finding**: Sequential page shrinking and fragmented writebacks keep mobile reclaim below ~150 MB/s even on fast flash; decoupling shrinking from batched writeback improves app response time by up to 43.6%.
- **Applies to ztOS**: Requires kernel MM modifications (out of scope on the frozen S8 kernel); reinforces measuring whether `/var/swapfile` vs `zram0` stalls foreground frames during heavy multitasking.
- **Effort/Risk**: Very high (kernel MM patch). **Decision: SKIP** — track swap/reclaim stalls in Phase 5 low-memory edge case.

### 13. *Revisiting Storage for Smartphones* — Kim, Agrawal, Ungureanu (USENIX FAST 2012)
- **Finding**: Flash latency, random DB access, and frequent synchronous `fsync` calls can swing app speed by 100–300% (up to 2000% extreme) even over Wi-Fi, while raising CPU load and battery draw.
- **Applies to ztOS**: Directly mandates auditing and moving synchronous disk writes, `system()`, `popen()`, and blocking IPC calls (`zt_notifications.c:673`, `ztmetro.c:1009`) completely off the render and input threads.
- **Effort/Risk**: Low–medium (make background work async with safe completion). **Decision: ADOPT NOW** — clear win for eliminating tail spikes (`p99`).

### 14. *Android App Startup, SplashScreen Starting Window & Jank Detection Docs* — Google Android Developers (official docs)
- **Finding**: Distinguish cold/warm/hot launches via standardized **TTID** (first frame rendered) and **TTFD** (`reportFullyDrawn()` async ready), display an immediate theme-matched starting window to mask startup lag, and detect missed `VSYNC` deadlines using `FrameMetrics`.
- **Applies to ztOS**: Directly defines our Phase 2 `launch.csv` (`first_frame_ms` = TTID, `ready_ms` = TTFD), `frames.csv` (`dur_ms > budget_ms` = jank), and Phase 4 cached snapshot starting window (`start_snapshot`).
- **Effort/Risk**: Low. **Decision: ADOPT NOW** — backbone of Phase 2, Phase 4, and Phase 6 `templates/ztapp`.

---

## Additional Recent Literature (2024–2025)

### 15. *GPUSched: Foreground Graphics-Aware Runtime DNN Scheduling on Mobile GPUs* — ACM MobiSys 2025
- **Finding**: Concurrent background GPU compute starves real-time UI rendering; lightweight render-state detection (`GPUPing`) and frequency-aware chunking protect strict frame deadlines.
- **Applies to ztOS**: Pausing or skipping non-visible compositor GPU passes (hidden frost/blur strips when bars/backdrop are occluded) follows the same principle of protecting foreground frame time on the S8 GPU.
- **Effort/Risk**: Low (compositor-side guard behind flag). **Decision: ADOPT NOW** (`render_guard`).

### 16. *You Only Render Once (YORO): Enhancing Energy and Computation Efficiency of Mobile Virtual Reality* — ACM MobiSys 2025
- **Finding**: Decoupling static scene layers from motion-dependent elements avoids redundant GPU shading and significantly lowers energy and frame time.
- **Applies to ztOS**: Confirms caching static Cairo layers (wallpaper, icon squares, bars, frost when unchanged) and skipping `render_frame()` when nothing is dirty or animating.
- **Effort/Risk**: Low (`render_guard`). **Decision: ADOPT NOW** — pairs with existing `zt_layer` caching.

### 17. *Dissecting the Impact of Mobile DVFS Governors on LLM Inference Performance and Energy Efficiency* — arXiv (2025)
- **Finding**: Uncoordinated mobile CPU/GPU/memory DVFS governors introduce up to ~40% latency overhead on bursty workloads; correlating subsystem metrics yields much better latency-per-joule control.
- **Applies to ztOS**: Supports enriching `zrnperfd`'s `iblog` with correlated shell frame pacing (`p95`, over-budget count) alongside cluster frequencies, GPU Hz, and battery temperature before tuning IntelligentBoost.
- **Effort/Risk**: Low (logging only). **Decision: ADOPT NOW** (logging hook; controller tuning **LATER**).

### 18. *Mob-FGSR: Frame Generation and Super Resolution for Mobile Real-Time Rendering* — Zhejiang Univ. & OPPO Research (2024)
- **Finding**: Lightweight motion-vector-based frame generation targets 3D game rendering on weak mobile GPUs without heavy neural networks.
- **Applies to ztOS**: Synthetic intermediate frames add complexity and latency inappropriate for a 60 Hz 2D UI shell where deterministic native rendering is achievable.
- **Effort/Risk**: High, wrong problem domain. **Decision: SKIP**.

---

## Final Ranked Adoption List

1. **ADOPT NOW — Frame/TTID/TTFD/jank measurement** (Android docs, Jota CHI 2013, Deber CHI 2015) → Phase 2 (`zt_perf.c`, `perf-report.sh`).
2. **ADOPT NOW — Touch coalescing & vsync-aligned flush** (Chromium Input Framer / Vizard, 2025–2026) → Phase 4 #1 (`input_coalesce`).
3. **ADOPT NOW — Move blocking disk/shell/IPC off render & input threads** (FAST 2012) → Phase 4 #4 (`async_io`).
4. **ADOPT NOW — Render budget guard & skip hidden frost/blur** (YORO MobiSys 2025, GPUSched MobiSys 2025) → Phase 4 #3 (`render_guard`).
5. **ADOPT NOW — Immediate pressed feedback on `touch_begin`** (Ng UIST 2012, Deber CHI 2015) → Phase 4 #2 (`instant_feedback`).
6. **ADOPT NOW — Cached starting snapshot window on app tap** (Android starting window, FALCON MobiSys 2012) → Phase 4 #5 (`start_snapshot`).
7. **ADOPT NOW — Foreground memory protection audit (`memory.low`, `zram0`)** (Acclaim ATC 2020) → Phase 4 #8 (`fg_mem_protect`, audit first).
8. **ADOPT NOW — Log frame pacing + thermals next to `ib_rung` predictions** (zTT MobiSys 2021, arXiv DVFS 2025) → Phase 4 #9 (`boost_outcome_log`, logging only).
9. **LATER — Clamped 1-frame-ahead touch extrapolation** (Cattan ITS 2015, Nancel UIST 2016/2018) → Phase 4 #6 (`touch_predict`, gated on A/B gain).
10. **LATER — Unlock-triggered prefetch & offline DVFS retraining** (APPM/PREPP UbiComp 2013, zTT MobiSys 2021) → post-Phase 6.
11. **SKIP — Context pre-launcher, kernel reclaim/prepaging patches, custom GC swap runtime, 3D frame-gen** (FALCON full, Marvin ATC 2020, ASAP ATC 2021, PMR ATC 2025, Mob-FGSR 2024).
