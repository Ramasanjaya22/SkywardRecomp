# 120 fps Measurement and Optimization Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Know, with numbers, whether the 120 fps preset (the FSR 4 default-preset change, `554981a4`) holds `1% low >= 110 fps` on the test machine, and where the time goes when it does not.

**Architecture:** Stage 1 (this plan) builds the one missing measurement (a 1% low in the existing `[perf]` log line), fixes a repeatable capture protocol, and turns the first results into a decision. Stage 2 (optimization tasks) is **not** written here: it can only be chosen from stage 1's numbers, and a plan that guessed the bottleneck would be exactly the "fix the symptom" the project rules forbid. Task 3 ends by writing stage 2 with `superpowers:writing-plans` from the recorded numbers.

**Tech Stack:** C11 (`runtime/perfstat.c`), the `[perf]` and `[vk]` log lines, clang from MSYS2 UCRT64, the game on the test machine (AMD RX 9060 XT, 4K display of 120 Hz or more, Windows).

## Global Constraints

- Pass criterion (the owner's): 120 fps shown, `1% low >= 110 fps`, in the heaviest scenes of the list in Task 2.
- The test machine and display: RX 9060 XT, 4K, refresh rate 120 Hz or more. Every number in this plan is for that machine only; no claim about other GPUs, Linux, aarch64 or macOS without a measurement on them.
- A stub, skipped call, clamp, retry or longer timeout is not an optimization: a fix goes where the cost is (project rule: fix the cause, not the symptom).
- Never close or restart a copy of the game the owner is playing. Measure on your own run.
- Work in the `development` worktree; one change = one commit; explicit paths only; nothing is pushed.
- No personal paths, names or emails in anything tracked (this folder is published). Log excerpts pasted into the results section drop the user's folder names.
- Run game-free tests with `pwsh -NoProfile -File .agents/run_tests.ps1 <filter>`.

## File Structure

| File | Responsibility | Change |
|---|---|---|
| `runtime/perfstat.c` | the `[perf]` line (frame-time percentiles, every 10 s) | add `p99` to the busy column |
| `tools/test_perfstat.py` | builds and runs `tools/test_perfstat.c`, prints its stderr | assert the new column |
| this file | the capture protocol and, once filled, the results table | Tasks 2 and 3 write into it |

---

### Task 1: The `[perf]` line reports the 1% low

**Files:**
- Modify: `runtime/perfstat.c:90-92`
- Test: `tools/test_perfstat.py`

**Interfaces:**
- Consumes: `perfstat_pct(const float *v, int n, float p)` (already used for p50 and p95; its window is the last 600 frames, so at 120 fps about 5 s of the 10 s line).
- Produces: the `[perf]` line's busy column reads `busy p50 <a> p95 <b> p99 <c>`. Task 2 and 3 read the `p99` number: a busy time of 9.1 ms or less per frame is 110 fps or more.

- [ ] **Step 1: Write the failing test**

In `tools/test_perfstat.py`, after the `print(run.stderr + run.stdout, end='')` line and before the existing `assert run.returncode == 0 ...` line, add:

```python
    assert 'busy p50 12.0 p95 12.0 p99 12.0' in run.stderr, run.stderr  # the 1% low column (every frame is 12.0 ms)
```

- [ ] **Step 2: Run the test to verify it fails**

Run: `pwsh -NoProfile -File .agents/run_tests.ps1 perfstat`
Expected: `FAIL  test_perfstat.py` with an `AssertionError` printing the current `[perf] ... busy p50 12.0 p95 12.0 | game ...` line.

- [ ] **Step 3: Write the minimal implementation**

In `runtime/perfstat.c` replace the `LOG("[perf] ...` statement with:

```c
    LOG("[perf] fps %.1f | busy p50 %.1f p95 %.1f p99 %.1f | game p50 %.1f | rq wait p50 %.1f | render cpu p50 %.1f | %s ms | %s\n",
        (double)frames / secs, perfstat_pct(busy, filled, 50), perfstat_pct(busy, filled, 95), perfstat_pct(busy, filled, 99),
        perfstat_pct(game, filled, 50), perfstat_pct(rq, filled, 50), perfstat_pct(rcpu, filled, 50), g, mem);
```

- [ ] **Step 4: Run the test to verify it passes**

Run: `pwsh -NoProfile -File .agents/run_tests.ps1 perfstat`
Expected: `ok    test_perfstat.py`, `0 failed`.

- [ ] **Step 5: Check nothing else parses the old line**

Run (Git Bash): `cd` to the worktree, then `git grep -n "busy p50" -- tools runtime docs .github`
Expected: matches only in `runtime/perfstat.c`, `tools/test_perfstat.py` and, if any, a doc that quotes the line; update that quote to the new format in the same commit. A CI step or triage script that matches `busy p95 .* | game` must be adjusted the same way.

- [ ] **Step 6: Commit**

```bash
git add runtime/perfstat.c tools/test_perfstat.py
git commit -m "perf: the [perf] line reports the busy 1% low (p99)"
```

---

### Task 2: Capture the baseline (no code)

**Files:** this file, section "Results" at the bottom (create it in Step 5).

**Interfaces:**
- Consumes: Task 1 built into the exe; plan 1 Tasks 1 and 4 done (the preset applied, `fetch_fsr.sh` DLLs beside the exe).
- Produces: a results table with one row per (scene, configuration). Task 3 reads it.

- [ ] **Step 1: Fix the configurations to compare**

Four ini setups, each a copy of `skywardrecomp.ini` kept for the run (use `LARECOMP_SETTINGS=<file>` to pick the file):

| Name | upscaler | fps | framegen | what it answers |
|---|---|---|---|---|
| A | `fsr_aa` (the preset) | 120 | auto | does the new default hold 110? |
| B | `fsr_aa` | 60 | auto | the 60 real + generated path |
| C | `fsr` (Quality) | 120 | auto | how much Native AA at 4K costs |
| D | `fsr` (Quality) | 60 | auto | the lightest path |

Set the keys in the file by hand (`upscaler = fsr_aa`, `fps = 120`, `framegen = auto`, etc.) from a copy made after a first run; the keys and values are those `settings.c` writes (`upscaler`, `fps`, `framegen`).

- [ ] **Step 2: Fix the scenes (the heaviest first)**

1. Skyloft, daytime, standing at the plaza (many actors, long view).
2. Skyloft, flying the Loftwing across the island at speed.
3. Faron Woods first screen (foliage).
4. The Bazaar (a crowd, UI-heavy). Expect issue 56's crash on some systems: note it, do not fight it here.
5. A fight in a dungeon room (particles, many draws).

Each scene: stand or fly for 60 s after the area has loaded, no menu opened, 6 `[perf]` lines per scene.

- [ ] **Step 3: Run each configuration**

For each configuration A to D, for each scene: start the game, reach the scene, wait for 6 `[perf]` lines, then close it. The log is `skywardrecomp.log` (it always holds the latest run; move it aside after each run).

- [ ] **Step 4: Read the lines**

Each `[perf]` line carries: `fps` (frames per second presented, including made frames), `busy` p50/p95/p99 (ms per game frame), `game` (the game thread), `rq wait`, `render cpu` and `gpu p50/p95` (ms). Use the median of the six lines' `p99` and `gpu p95`. Also copy the `[settings]`, `[temporal] FSR` and `[framegen]` lines of the run (what the engine and frame generation really did).

- [ ] **Step 5: Write the table**

Append a "Results" section at the bottom of this file:

```markdown
## Results (RX 9060 XT, 4K, <refresh> Hz, driver <version>, <date>)

| Config | Scene | fps | busy p50 | busy p99 | game p50 | render cpu p50 | gpu p50 | gpu p95 | framegen said | pass (p99 <= 9.1 ms) |
|---|---|---|---|---|---|---|---|---|---|---|
```

One row per (config, scene). Fill every cell from the log; write `n/a` where the log has none (for instance `gpu` when it is not timed), do not guess.

- [ ] **Step 6: Commit**

```bash
git add docs/superpowers/plans/2026-12-07-120fps-measurement-and-optimization.md
git commit -m "docs(perf): the 120 fps baseline on RX 9060 XT at 4K"
```

---

### Task 3: Read the numbers, decide, write stage 2

**Files:** this file ("Decision" section at the bottom); the stage 2 plan file named in Step 4.

**Interfaces:**
- Consumes: the Results table from Task 2.
- Produces: a written decision and the stage 2 plan.

- [ ] **Step 1: Decide by this table, row by row**

For configuration A (the preset) in every scene:

| What the numbers say | Meaning | Next |
|---|---|---|
| `busy p99 <= 9.1` everywhere | the preset passes | stop: plan 1 is the whole result; record it in the defaults row |
| `gpu p95` is close to `busy p99` (within 1 ms) and above 9.1 | GPU bound | compare C: if C passes, the 4K default should be Quality, not Native AA; ask the owner (it changes the owner's choice of Native AA) |
| `game p50` or `render cpu p50` is close to `busy p99` and `gpu p95` is well below | CPU bound (the recompiled game thread or the render thread) | profile that thread (`LARECOMP_FNPROF`, see `docs/debug-hooks.md`) before any change |
| `rq wait p50` is large | the game thread waits for the render thread | the render thread's queue (`runtime/nvn/rqueue.c`) is the place to read |
| B passes and A fails | frame generation path works; real 120 does not | the "automatic" governor in Step 3 is justified |
| A fails only in the Bazaar | likely issue 56's neighbourhood, not performance | keep it out of the verdict |

- [ ] **Step 2: Write the "Decision" section**

Append to this file a short section: which row above matched, the evidence (config, scene, the numbers), and the one thing stage 2 will change. If more than one row matches, take the largest gap first and say so.

- [ ] **Step 3: If B passes and A fails, specify the governor**

Only in that case, add to the Decision section: the rule that moves a High-tier machine from "120 real" to "60 real + frame generation" (the metric is `busy p99` over the last 600 frames, the threshold is 9.1 ms, the hysteresis is at least 30 s before switching back), where it lives (`runtime/hle/framepace.c` owns the target and `runtime/nvn/pace.c` paces the frames), and its test (a pure function over a list of frame times, in `tools/`, built the way `tools/test_perfstat.py` builds `perfstat.c`).

- [ ] **Step 4: Write stage 2 with the writing-plans skill**

Run `superpowers:writing-plans` with the Decision section as its spec. The output file is `docs/superpowers/plans/2026-12-<date>-120fps-<cause>.md`. It must name the exact functions the profile pointed at; no step may say "optimize" without the measurement it moves and the number it must reach.

- [ ] **Step 5: Commit**

```bash
git add docs/superpowers/plans
git commit -m "docs(perf): the 120 fps decision and stage 2 plan"
```

---

## Self-Review

**Spec coverage:** "stabil 120 fps" (Task 1 gives the 1% low, Tasks 2 and 3 judge it), "pakai cara apapun, optimized, efisien" (Task 3's table picks the cause; stage 2 changes the code where the cost is), the 4K Native AA question (configuration C vs A), "automatic path" the owner chose (Task 3 Step 3). Not covered here on purpose: optimization code, because none can be chosen before the numbers exist.

**Placeholder scan:** the only deferred item is stage 2, stated as such with the rule for writing it; every other step has code or an exact command.

**Type consistency:** `perfstat_pct(const float *v, int n, float p)` is used as it is declared in `runtime/perfstat.h`.

**Known risks:** the `[perf]` window is 600 frames (5 s at 120 fps), so the 1% low is a rolling figure, not a whole-session one; a spike shorter than 10 ms among 600 frames shows in p99 only when it repeats at least six times. `fps` in the log counts presented frames; whether made frames are included depends on where `perfstat_frame` is called, which Task 2 Step 4 must confirm by comparing `fps` with configuration B before trusting the table.

## Findings before the baseline (2026-12-07)

- Owner's first run of the preset build: frame drops when the area changes (a door, a new scene). No log of that run was saved (the log is `build/skywardrecomp.log` beside the exe, and a run only writes it when the exe started from that folder).
- The existing logs on the test machine (an older exe, ini at `fps = auto`) show steady frames: `busy p95` 3.8 ms, `gpu p95` 0.2 ms, no `[slow]` line. They say nothing about the drop.
- `runtime/nvn/slowframe.c` counts a slow frame that falls inside 2 s of a level change (or outside play) as "during loads" and prints only the count, never the detail. The drops the owner describes are exactly those frames, so the default `[slow]` log cannot show their cause. The default limit is also 50 ms: a hitch of 10-40 ms (a missed 120 fps frame) is not logged at all.
- Consequence for Task 2: run with `LARECOMP_SLOW_FRAME_MS=12` and a way to log the load-window frames (not yet there; a small switch in `slowframe.c` is the first stage 2 candidate), and read pipeline / shader / texture-upload counts per slow frame before choosing a fix.

### What other machines' logs show (a Windows 11 + RTX 4080 session of 5 runs, read 2026-12-07)

The `[vk] t=... frame N F fps max Mms ... compile C ... upload U MB` line (every 2 s) is the only existing record of a load-time hitch; there is no `[hitch]` line in them and every `[slow]` line is the "during loads" count only.

| 2 s window | max frame | compile | upload |
|---|---|---|---|
| run 1, t=14.4 | 1191 ms | 91 | 72 MB |
| run 2, t=71.7 | 783 ms | 119 | 187 MB |
| run 4, t=6.3 | 627 ms | 123 | 134 MB |
| run 3, t=16.5 | 490 ms | 116 | 179 MB |
| run 1, t=12.3 | 254 ms | 24 | 353 MB |
| steady play | 19-20 ms | 0 | ~57-64 MB |

Reading: the worst windows (>= 250 ms) come with 24+ shader/pipeline compiles or a texture-upload burst of 120 MB or more; steady play has neither. One 453 ms window has compile 0: it is an upscaler setting change (`[pace] upscaler setting changed`), a different cause. These are hypotheses about a different GPU; the baseline on the RX 9060 XT (Task 2) must confirm or refute them before any fix.
