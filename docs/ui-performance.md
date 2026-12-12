# UI responsiveness and planning performance

## Order editing on mature campaigns

The session shares three read-only inputs between workspace windows.

| Input | Consumers | Rebuild when |
| --- | --- | --- |
| Received player view | Reports, map, colony selection, command checks | New evidence, player, turn or document, including reload at the same turn |
| Fleet plan | Cargo, route sources, contacts, movement preview | Orders affecting fleets or their services, or a new received state |
| Production plan | Queue, Research, exotic materials, station queue | First reader after an order edit or replacement of the received view |

Both plans start from received evidence. Production replays all pending orders
in their original sequence, so a transfer is applied once and a later transfer
cannot retroactively change an earlier admission decision. Panel edits retain
valid movement data. Replacing or withdrawing a research order uses the same
invalidation path as adding one. Avoid holding references to projections across
a modal dialog or a callback that can replace the document.

Selecting another friendly fleet updates the highlighted marker, labels and
courses. Editing a course retains the background and scanner items when the
rest of the plan consists of courses, panel orders, renames or splits of other
fleets. A split of the edited source, a possible merge or transit, and a stale
scene revision still trigger a full redraw. Map overlays follow scene
construction, mode selection and the stock scale. Repainting the viewport
or hovering a marker does not recalculate radio links or planet portraits.

Closed tools can wait for their next opening. The transport editor also checks
the displayed revision before saving. A same-turn import can reuse a line ID
and revision with a different stop list, so the editor compares the loaded
stops before retaining local edits.

The simulation uses immutable equipment ratings and reads ship stacks
directly for maxima. Radio routes can be shared by reports from the same
receiver during one observation pass. A communication query scope ends before
changing the network. Held reports, emission channels and delivery times
remain part of the simulation. The UI continues to use
[minimal estimates](minimal-ui-estimates.md).

### Repeating a late-game measurement

Build the optional probe on both revisions with the same compiler options,
Qt version and probe source. Run one process at a time after builds finish.

```sh
cmake --build build --target suns_ui_performance_probe
QT_QPA_PLATFORM=offscreen build/tests/suns_ui_performance_probe --save "$SAVE" --idle-ms 500
```

The probe opens a temporary copy, works through the editor and verifies a
temporary save by reading it back. It measures Factory Add, Move Up, coordinate
waypoint insertion and removal, selection, research and file operations. Use
only rows with `performed=1`. Compare medians of repeated runs. `sync_ms`
covers the call itself, while `queued_wall_ms` includes a 20 ms event-loop
window for deferred work. Neither measures physical display latency.
Regression tests check identities, orders, telemetry and received data without
machine-specific timing thresholds.

### Measurements on 12 December 2026

Linux, GCC 14.2, Qt 6.8.2 offscreen, Debug with assertions enabled. The same
probe source ran five times per build, alternating main at `0fe9249` and the
updated build on a late campaign. The table gives medians in milliseconds.
The event-loop column includes the probe's 20 ms window.

| Action | Main sync | Updated sync | Main with event loop | Updated with event loop |
| --- | ---: | ---: | ---: | ---: |
| Open save | 562.5 | 187.8 | 676.1 | 304.2 |
| Select system | 9.7 | 5.3 | 36.6 | 44.3 |
| Select fleet | 62.1 | 22.8 | 105.3 | 51.3 |
| Queue Factory | 39.8 | 14.7 | 77.1 | 35.3 |
| Move Up | 40.0 | 12.6 | 60.5 | 33.4 |
| Add waypoint | 104.2 | 31.8 | 136.6 | 60.3 |
| Remove waypoint | 103.6 | 28.9 | 142.7 | 57.7 |
| Open Research | 132.1 | 38.4 | 190.9 | 90.6 |
| Change research allocation | 151.8 | 15.7 | 186.3 | 49.6 |
| Write temporary save | 50.6 | 53.3 | 71.2 | 73.7 |

The individual system click took longer with the event-loop window. A
separate run stepped through 27 consecutive systems, processing Qt events
15 times per selection and allowing a short pause between selections.
Excluding the first two, median elapsed time was 79.8 ms on main and 47.5 ms
after the changes. The temporary writes varied widely and showed no consistent
speedup. All temporary files passed readback.

A separate Turn Messages check with all turns visible measured 357.2 and
6.4 ms of CPU time for five successive selections, respectively. Rebuilding
the full list took 131.5 and 34.0 ms. These are medians over five batches.

For a year without new reports, each window checks its own age filter.
An unchanged list keeps the current row and scroll position. Expiring hidden
reports updates their count, and changed contact names can update rows in
place. New reports, explicitly changed filters and document replacements
still rebuild the list.

A separate offscreen check used 25,000 synthetic reports in All turns,
selected row 40 and scrolled to row 13,000 before advancing a quiet year.
With the received player view already available, median time inside
`appendTurnMessages` fell from 73 ms on `207c051` to under 0.1 ms over
five runs. The model reset five times on the prior build and zero times
after the fix. The regression checks row identity and scrolling without a
timing threshold.

For two late-game inputs, resolving a single controlled turn including
computer orders took 3.02 and 2.69 seconds on main, then 0.36 and 0.31
seconds after the changes (median of three runs each). The serialized next
state and emitted events matched byte for byte between builds on both inputs.
No campaign files are required by the regression tests.

### Remaining costs and review checks

* A full scene rebuild still creates graphics items for every visible system
  and fleet. Check the slow path for interacting split, gate and merge orders
  before extending the list of edits that can reuse the scene.
* The session keeps separate full states for fleet and production projections.
  This trades memory for fewer replays. Measure peak memory as well as redraw
  time before adding another projection. The simulation and UI use the same
  admission rules and must keep the received state separate from host truth.
* Turn Messages still builds a row for every matching report. Opening a very
  large unfiltered history and saving the host archive both scale with that
  history. A large archive test covers file integrity. UI latency at the
  maximum archive size remains unmeasured.
* The local probe exercises Linux Qt offscreen. Native Windows painting, font
  layout and high DPI can change the visible delay. Use the same diagnostics
  on a native build for platform-specific performance reports.

## Late-campaign system selection — 3 November 2026, #265/#266

MainWindow separates selection redraws from state/order boundaries. Selecting a
star cannot invalidate the physical logistics/movement/ETA projections: their
inputs are game state, player and accepted pending orders, not the selected star.
The original implementation rebuilt the scene for fleet changes. The current
selection path above updates existing markers and courses.

A queued selection refresh keeps existing map objects when the rendered planning
revision and selected fleet still match. It updates star highlights, label
placement and system/production/route panels. Scene selection signals are blocked
during highlight restoration, preventing recursive selection redraws. Load/new
campaign/turn changes use the normal invalidating rebuild. Coalesced callbacks
always read current selection.

A received-player projection is shared by related panel/route/map readers. It is
keyed by planning revision, player and turn, and explicitly refreshed at control
updates. It is always built through make_player_view; the cache never contains
raw host truth. Readers that modify projected orders work on copies. Command
checks, including Designer reopen/refresh/Save, still request fresh knowledge
rather than relying on a previously rendered panel snapshot.

This removes redundant work; it does not replace the real disposable movement
simulation with an approximate model or alter game rules. The supplied private
year-89 campaign reproduces the issue but is not included in the repository.
The automated regression uses a synthetic fixture and checks retained map items,
selection and planning caches plus invalidation on a real boundary. Absolute
wall-clock limits are avoided in CI; comparative save-based measurements belong
to the project-status checkpoint and PR.

## Change-driven workspace refresh — 1 November 2026, #250

The user selected Production Add reliability and late-campaign UI responsiveness
as the first two fresh playtest notes. Baseline main is `787f499`, save v108 /
orders v47. A real mouse press held across the 150 ms production timer loses its
release: `refreshProductionQueue()` transiently disables the enabled Add button,
which cancels Qt's pressed state. A new regression fails on that main code.

Production now refreshes from the existing planning invalidation path after
orders, selection, state replacement and load. Its revision/selected-star/display
key retains the displayed queue and forecast for unchanged input. Kind/template
controls use the already projected availability; changing quantity does not
rebuild the queue. A valid Add button stays enabled through a genuine refresh.

The main context (120 ms), colony (150 ms) and route (180 ms) polling loops also
become change-driven. Context/route notifications coalesce through single-shot
zero-delay callbacks; route draft controls explicitly schedule updates. Mineral
table geometry follows show/resize/font/style events, including the existing
11/14/18-point font acceptance cases, instead of relying on polling to fit rows.
The production forecast algorithm and received-information model are unchanged.

Validation: full GCC14.2/Qt6.12 Debug build; **100/100 CTest passed (35.74 s)**.
The real press/350-ms-hold/release produces exactly one Mines ×10 order both
while idle and when a research order changes the plan during the hold. Draft
edits/idle preserve the existing model index; accepted builds and research
changes update queue/ETA immediately. Loading an older same-turn save restores
its queue/ETA; deferred selection clears production on an unavailable world.
Existing cargo/workforce, PBEM, routes and layout suites also pass.

The manual probe now uses one passive human and seven computer empires, seed
20261027, and `--turns` resolves the ordinary campaign before opening its UI.
Run the identical commands on main and this branch, without concurrent builds
or tests:

```sh
cmake --build work/build --target suns_ui_performance_probe
QT_QPA_PLATFORM=offscreen work/build/tests/suns_ui_performance_probe --systems 288 --turns 0
QT_QPA_PLATFORM=offscreen work/build/tests/suns_ui_performance_probe --systems 288 --turns 69
```

Linux/offscreen, Debug, two-second requested idle window; elapsed wall time is
reported rather than assumed. Turn 1 has 8 fleets; turn 70 has 26.

| Turn | Measurement (ms) | Main before | Change-driven refresh |
| --- | --- | ---: | ---: |
| 1 | Idle CPU / wall | 188.51 / 2100.09 | 5.54 / 1946.57 |
| 1 | Longest heartbeat gap | 28.23 | 20.25 |
| 1 | Scene redraw | 51.94 | 51.90 |
| 1 | Save | 1.76 | 1.98 |
| 70 | Idle CPU / wall | 264.14 / 1968.12 | 8.27 / 1940.29 |
| 70 | Longest heartbeat gap | 44.16 | 21.66 |
| 70 | Scene redraw | 71.17 | 71.94 |
| 70 | Save | 5.43 | 5.35 |

All four saves read back successfully. The late campaign's idle CPU falls by
about 32×; full redraw/save cost is essentially unchanged in these samples.
These are controlled diagnostics, not measurements of the player's unprovided
save or proof that every late-game bottleneck is resolved. The historical
October measurements below used the earlier probe/setup and remain separate.

## Report and confirmed cause — 27 October 2026

The player reported slow map/panel interactions on a Medium map (about 300
systems) and a separate apparent freeze while saving. Main is `6d04c44`, merged
#233, save v98 / orders v40. Branch `codex/ui-preview-performance` is independent
of the pending orbital-retirement PR #234 and does not change save formats.

`movementPhasePreviewState()` uses the full TurnProcessor on a disposable world
to preserve existing logistics/fuel-generation semantics. `updateControls()` and
`selectedFleetPlanningView()` independently recomputed that identical preview.
The dashboard, readability and base controls call the latter from refresh
callbacks, including the command-context timer every 120 ms. A turn costing
roughly 70–80 ms on a fresh 288-system campaign was therefore repeatedly run
even with no input or changes. This saturated the UI thread during idle and
also ran inside modal Qt event loops.

The fix shares one preview per MainWindow planning revision, player and turn.
`rebuildScene()` invalidates that revision for order edits, state/telemetry
changes, load and new campaigns. Merely refreshing a panel or changing an
unsubmitted control does not run the simulation again. The actual projection
algorithm, received-knowledge rules, fuel generation and order validation are
unchanged. The cache is per window and retains at most one world projection.

Regression checks exercise repeated panel reads, real same-size colonist-order
replacement, clearing orders and loading a different file with the same turn
and fleet IDs. They verify physical cargo stays unchanged and forecasts refresh
after edits/load rather than reusing the preceding session.

## Reproducible timing probe

With app/tests enabled, build the optional manual target:

```sh
cmake --build build --target suns_ui_performance_probe
QT_QPA_PLATFORM=offscreen build/tests/suns_ui_performance_probe --systems 288
QT_QPA_PLATFORM=offscreen build/tests/suns_ui_performance_probe --systems 1000
```

It installs the production workspace, creates a fresh seed-20261027 campaign
with eight human empires, redraws, pumps pending updates, measures a two-second
idle event loop with a 20 ms heartbeat, then saves to a temporary directory and
loads that file. `idle-ms` changes the requested measurement window. Wall time
may exceed the target when callbacks block; idle CPU time measures process CPU,
not total machine utilization. This target is excluded from the default build
and CTest: timings have no portable pass/fail threshold.

Measured locally with GCC 14.2 / Qt 6.12.0 Debug, Linux/offscreen, no concurrent
build or test workload. The control links main's original `main_window.cpp`
with the same remaining UI/core libraries; the changed version uses the shared
preview. These are fresh-campaign diagnostics, not a guarantee for every save.

| Systems | Measurement | Before | Shared preview |
| --- | --- | ---: | ---: |
| 288 | Scene/panel rebuild, ms | 186.3 | 124.4 |
| 288 | Idle CPU / wall, ms | 2308.9 / 2309.0 | 85.1 / 1945.1 |
| 288 | Longest heartbeat gap, ms | 316.7 | 21.5 |
| 288 | Save, ms | 1.46 | 1.48 |
| 1000 | Scene/panel rebuild, ms | 1431.1 | 1066.3 |
| 1000 | Idle CPU / wall, ms | 3571.3 / 3571.4 | 630.5 / 2111.2 |
| 1000 | Longest heartbeat gap, ms | 1169.8 | 52.7 |
| 1000 | Save, ms | 12.61 | 8.86 |

All four files loaded successfully. On Medium this changes idle duty from
roughly one full core to 4.4%; a full scene reconstruction still takes time.
At 1000 systems, other repeated panel/map work remains a measurable cost.
Future work can narrow refresh invalidation or introduce a dedicated movement
phase projection; it must preserve existing received evidence and order rules.

## Save-freeze investigation boundary

The actual reported save freeze has **not** been reproduced. In the measured
fresh campaigns, direct `saveGameToPath()` and read-back complete normally.
This does not validate a native file chooser, network filesystem or a specific
long-running user campaign. OS/build provenance and whether the freeze occurred
before the chooser appeared or after accepting a filename are still pending.
Do not describe the cache correction as a proven fix for that separate report.

## Full-audit follow-up

The next correction branch also fixes the independent route-warning hotspot:
all route types use received state, and chart-only systems without a received
planet are omitted from the disposable navigation world. On the same 288-system
W1 candidate, cold warning CPU changes from1379ms to32ms (W5:270ms to8ms).
Received planets/stations, sent commands and their timing remain in the model.
See the complete audit for the network/probe measurements and regression map.
