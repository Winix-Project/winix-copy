# Winix Copy architecture

## Shared Dark/System appearance

Every build statically includes the verified Winix color runtime and resources
under `vendor/winix-colors`. `winixcopy-colors` links the public Qt Widgets,
KConfig Core and KColorScheme interfaces. `winixcopy-widgets` propagates this
component to the viewer and UI tests; no external color SDK is auto-discovered.
The viewer initializes it on every startup. Dark is the default; System follows
the native KDE palette and semantic status colors. The existing shared
`winixexplorer-appearancerc` setting and its live-change notifications are retained.
No Explorer executable, plugin or SDK installation is required.

The imported source files, original GPL-2.0-or-later notices and digests are
recorded in `vendor/winix-colors/SOURCE.md` and `source-manifest.json`. Update the
runtime, token map and palette together. The color suite is always registered
when tests are enabled. Pixel-level UI tests verify text visibility through
antialiased ink coverage and inspect an uncovered graph header separately from
its label; native font rendering and screen scale are left unchanged.

## Prebuilt capture selection

Binary packages carry complete maintainer-built KIOCore/JobWidgets pairs in an
installed catalog. `winix-copy-run` chooses a declared native upstream family,
checks both payload hashes and verifies dynamic loading in a separate helper.
Native packaging revision changes do not themselves request a rebuild. There
is no compiler, source acquisition, installed capture SDK, background renewal
process or compilation timer in this runtime path. Old user-cache generations
are not selected.

New upstream families are supported by a normal Winix Copy package update with
tested prebuilt components. An unsupported or damaged pair is reported as
unavailable; applications still open with native system libraries and explicitly
scoped operation-level records. Required supported-target validation must prove
that the installed pair produces complete detailed file outcomes, rather than
merely accepting this fallback. Existing processes are not restarted.

See [prebuilt distribution and maintainer builds](prebuilt-capture-20261127.md).
The historical [automatic renewal report](automatic-capture-maintenance-20261126.md)
records the superseded source-build design.

## Native Plasma applet layouts

The integration stages the installed notification applet before replacing its
own marked user overlay. Older releases provide loose files. Newer releases
embed QML in the native applet library; `winix-copy-applet-source` reads those
resources and metadata through public Qt Core APIs into a temporary directory.
The helper is installed privately under `libexec/winixcopy`.

Embedded layouts retain the native notification plugin ID and select the same
native factory by its qualified `.so` filename. This makes Plasma resolve the
presentation from the local package while preserving the ID saved in panels.
QML components and Globals resolve from the local copy; native C++ QML types
continue to come from the installed native module. Translation calls explicitly
retain KDE's notification catalog. Native module enums outside that alias remain
unchanged. Generator and upstream-source digests cause an explicit re-enable to
refresh an older Winix Copy overlay; unrelated user applets are still refused.

## Authoritative file logs

The optional detailed capture path is separate from the Plasma progress path
below. A private native-source KIOCore adapter, loaded with `winix-copy-run`, performs a preflight
inventory and queues source-side per-item execution events into a durable local
outbox. A state-directory recovery service starts isolated `winix-copy-log-writer`
workers to replay stable event tickets. Schema 8 commits event receipts with
inventory/attempt/result effects, isolates record-local errors with savepoints,
and retains original events through target storage faults and worker restarts.
The visible result sequence stays separate from inventory and delivery IDs.
A separate `.lease` file tracks writer liveness without opening/closing a SQLite
inode outside SQLite; legacy writer locks are read non-invasively from Linux
`/proc/locks`. Native completion hands off a sealed journal instead of waiting
for the SQL watchdog. Default transfers continue during delivery failures; strict
policy still requests cancellation. [Recovery semantics, fault classification and
limits](log-recovery.md) describe the authoritative current path. The original
versioned pipe/heartbeat mode remains for already-running legacy publishers.
Helper faults cannot signal the originating application's logging thread. `LogReadDatabase` / `LogReadQuery` preserve the
read-only snapshot/query semantics while sending requests to a helper connection;
results stream in chunks of at most 128 rows. The operation model retains its
four-page bound. Exports own independent read-only
connections, and only a successful export commits its QSaveFile. A reader's exit
or timeout becomes an error, not a signal in the viewer. A later read-only
connection can recover committed data without restarting a failed writer or
inventing native file outcomes. The viewer never derives
file successes from progress samples. The Winix Explorer launcher opts into the
installed adapter without rebuilding the host or replacing a system library.
CopyJob, DeleteJob, BatchRenameJob and RestoreJob provide detailed capture.
Other publishers receive a viewer-side JobLog of the real operation lifecycle,
explicitly scoped as an operation rather than a file inventory; native counters
remain unchanged. A late exact binding supersedes that temporary observation. See
[file-log architecture and limitations](file-logs.md).

Current publishers persist local batches before delivery. SQL workers use actual
committed progress and a 60-second watchdog rather than a separate liveness
thread as proof of useful work. Native completion hands off its sealed journal;
it does not wait for this watchdog. The original pipe/one-second-pulse mode is
retained for publishers that were loaded before the outbox upgrade. A pulse in
that legacy mode remains liveness only, never evidence of a commit. SQLite FULL
synchronization and bounded queue admission remain in place.

Schema 7 introduced the separation of the persistent operation/plan (`meta`), mutable inventory
(`items`), execution attempts (`attempts`) and immutable numbered outcomes
(`results`). `src/logstore.*` owns these transactional relationships inside the
existing helper. The viewer/export read results rather than sorting current item
states. Pending/progress do not allocate result numbers; native subtree outcomes
produce one scoped acknowledgement. Directory preparation is Folder Ready, not
Copy Completed. A later retry or destination mapping never rewrites old results.
Number allocation, result insertion, attempt closure and counters commit together.

Versioned native plans and metadata observations prepare future V2 local-copy
recovery and algorithm-independent verification without implementing either.
Metadata observation revisions are not content fingerprints. KDE still owns all
I/O, dialogs, controls and undo. Future verification is a separate action linked
to a captured file version; engine confirmation and verified content remain
separate facts. Old schema 2–6 logs retain a read-only legacy projection. Native
publishers already loaded before the upgrade remain compatible, but must restart
to acquire the new plan/observation hooks. The original event frame remains
readable by the new helper, with explicit new inventory/plan/result message types.

The log projects ID/Updated/Status/Name/Source/Destination/Size/Details into
fixed-height, single-line records. A native movable/resizable QHeaderView controls
visual column positions and widths while the body remains virtualized.
Name/Source/Destination have fixed 40-character defaults and Status has a fixed
16-character default, each converted using the monospaced font advance plus
8 logical pixels of padding on each side. These columns do not inspect row
contents to choose widths. Their content/state scans, workers, cancellation,
font-specific maxima and revision caches are removed. New writer databases no
longer create a width-only content revision column or its triggers; existing
logs are read without migration. Schema-7 ID is an independent, immutable result sequence with at least four digits;
Updated, Size and Details keep their existing width rules. Manual sizes have
heading-sized minima plus padding and no content-based cap; double-click resets
to the fixed default. Rendering and tooltips still project the full row text.
Header order and overrides are cached only in the operation model, never in
settings or SQL. A new operation/process resets them. Text elision/tooltips do not
alter canonical full copied/exported values. Wrapping and its planned setting are
removed; no variable-height index or per-record text layout remains.

The fixed caption and integration status sit above an operations `QScrollArea`.
Each `JobCard` owns sibling detail/log controls, one read-only inventory model and
a lazily created `FileLogPanel` sharing that same model. Details and log visibility
are independent. Each log has its own 220-pixel initial height, 160-pixel minimum,
resize edge, selection, scroll offsets and column state. Hidden logs keep these
choices; their capture remains independent of rendering. The card destroys its
panel before its shared model. No shared button or selected log pane is reparented.
A cosmetic separator above every card except the first delineates whole operations;
control rows have no internal separator.

Each card's root layout contains `operationUpper` and, once created, a direct
`FileLogPanel` child. `measureHeightForWidth()` fixes only the upper part and
returns its height plus the preferred log height and inter-card separator gap.
The two outer parts do not advertise nested height-for-width: wrapping is measured
explicitly, preventing Qt from substituting intrinsic label/scroll-area heights
and overlapping the parts at the log minimum.
`fitToWidth()` assigns the complete card height; the lower pane expands to own
every remaining pixel. `ResizableLogPanel` places its six-pixel height edge inside
the black pane's lower border with matching background. There is no separate
wrapper, handle row or filler below the log.

Layout measurement activates already-invalidated child layouts without invalidating them again; the jobs layout also avoids unconditional invalidation. Actual content/geometry changes still invalidate Qt caches. This breaks the posted LayoutRequest → scheduled fit → invalidation feedback loop. A dirty flag defers custom fitting while hidden/minimized and flushes it when shown/restored. Hidden cards stop their metric and log-reader timers, refresh their own committed model on show and restart only the applicable timers. Source capture/writing stays independent.

`ProgressWindow::fitContents()` measures preferred card heights, including wrapped
errors, and caps the complete automatic frame at floor(80% of the current screen
work-area height), including caption/status. Surplus manual/maximized viewport
height is allocated evenly among visible log panes. With all logs closed the
native maximum height equals the required upper content. `canMaximize()` permits
maximization if logs are open or upper content fills the screen. Closing the last
log with smaller content restores normal fitted height before imposing native
height constraints, avoiding mismatched Qt/KWin maximize state on Wayland.
The outer scrollbar uses `createLogScrollBarStyle()`. Its native interaction
extent is added to the usual 450-pixel frame when needed, preserving 448-pixel
content width unless the screen itself is too narrow. Manual widths and maximized
windows refit wrapping without horizontal scrolling of the operations list.
`rememberAnchor()` / `restoreAnchor()` keep the first visible card at its offset
through layout changes. User scrolling between a queued fit and its layout pass
updates that anchor; it cannot be reset by an older queued position. New jobs
preserve existing choices. Screen/work-area and scale changes schedule a refit.
Log boundary wheel events propagate to the outer list.

On the first live snapshot for a new token, `ProgressWindow::updateJob()` calls
`reveal()` with activation enabled: it shows hidden windows, restores minimized
ones and requests foreground activation through `KWindowSystem::activateWindow()`
on Wayland/X11 (Qt activation on other platforms). On Wayland the Plasma bridge
queues one fresh xdg activation token per new live job and passes it through the
trusted `ActivateNewOperation` D-Bus method. The viewer applies it only to an
existing non-stopped card. An inactive viewer cannot obtain this token itself;
plain Qt activation and reusing the launch token did not restore later minimized
windows in the compositor probe. Progress forwarding does not wait for activation.
Prior running, paused or completed cards
do not suppress this. Existing-token progress/state updates do not call `reveal()`,
so users can minimize or hide the current operations until another one starts.
`automaticHeightLimit()` computes the default ceiling from the current screen's
available geometry, excluding desktop panels. `canResize()` permits border/grip
resizing when a log is open, outer overflow exists or a manual width was selected.
`m_manualSize` preserves width independently of `m_manualHeight`; horizontal-only
resizing retains automatic height. Open logs own extra manual height. `resizeLog()`
commits the currently displayed per-log heights before changing one, so the other
panes retain their sizes. With no open logs there is no elastic lower part and
vertical enlargement is limited to upper content. If that content shrinks below
the automatic ceiling, later arrivals can grow naturally again. This is a layout
invariant for all refits, without a removal-specific trimming flag. Final-card
removal resets sizing. `logPresentation()` reports preferred `height` and actual
`allocatedHeight` per pane, plus the content/viewport heights and scrollbar range.
The scrollbar always reflects the actual viewport.

A new concurrent operation starts with logs closed without resetting the others;
a new session uses default geometry at the saved position. Shared visibility and
splitter preferences are retired. Geometry generations guard asynchronous Wayland
restore callbacks. `expireJob()` defers normal completion removal while its log is
open; closing that log removes an expired card. Explicit dismiss/window-close and
bridge/server loss retain their established cleanup behavior. Diagnostics expose
all per-card logs and the outer scroll range, offset, gutter, content dimensions
and viewport height, plus the automatic height limit and manual-size state.

The internal × routes through `WinixCopy::Control()` to the original native job.
A pending cancellation keeps its card until a stopped snapshot or bridge removal
arrives. Native cancellation (KJob error 1) or successful completion racing that
request removes the card immediately, even with logs open. A different native
error remains visible. The forwarder keeps an immutable notification identity and observes the native
`Job::stateChanged` signal directly. KDE sets its final error/text before emitting
Stopped, so the forwarder publishes a complete terminal snapshot synchronously,
bypassing its 80 ms proxy-role debounce, before KDE can delete a cancelled job.
The same D-Bus connection sends that Update before Remove. The snapshot reads
the native Job properties rather than delayed/invalidated proxy role values.
Already-observed results are not replayed and old history is not reopened.
Cancellation reported by KDE is dismissed neutrally even when initiated outside
Winix Copy. Completion racing a cancel request remains Completed; a native failure
retains its code/text. A Remove with no actual terminal snapshot still cannot
manufacture a result. Other tokens are untouched,
and `removeJob()` hides the window when the final card disappears. A bounded
256-token cache prevents queued snapshots reopening cancelled entries; bridge or
server ownership changes and integration resets clear cancellation state.
Source-side logs remain authoritative and independent. Fallback `JobLog` records
the user's request, labels a confirmed native cancellation neutrally, and retains
Unconfirmed if observation ends without a native result. Model removal alone does
not manufacture file outcomes or a confirmed log result. An unsolicited loss of
reporting retains the existing warning.

The originating application continues to own its native KIO job. Plasma continues to own its job-reporting server. Winix Copy supplies a separate presentation process.

```text
WinixExplorer / other KDE application
   native KIO job (unchanged)
        |
        | existing KDE job reporting
        v
Plasma notification manager (unchanged server)
        |
        | WinixCopy user-local presentation bridge
        v
WinixCopy window (Qt Widgets, WinixExplorer taskbar identity when installed)
```

The reverse path carries only pause/resume/cancel signals. The bridge uses each model's supported actions; it does not recreate the operation or assume control capabilities the job does not advertise.

## Desktop identity and badges

At viewer startup, `main.cpp` looks for `applications/org.winix.Explorer.desktop` in Qt's standard data locations. If present, Qt publishes `org.winix.Explorer` as the Wayland app ID / X11 desktop-file property and the progress window uses that application's icon. Plasma can then group it with the file manager. The executable, `winixcopyrc`, `org.winix.Copy` service, build dependencies and install paths stay independent. If the desktop entry is absent, or startup uses `--standalone`, the window retains `org.winix.Copy`. This is one shared progress window for all accepted jobs, with its existing Winix Copy captions; it is not an embedded folder tab. Grouping and hover layout follow the user's task-manager settings.

`tools/winix-copy-integration` sets only `[Applications][org.winix.Explorer] ShowBadges=false` in `plasmanotifyrc`, with KConfig live notifications. It records the prior value (including an absent key) in the user's data directory at `winixcopy/winixexplorer-badge.json`. Reinstallation retains the original value. Removal restores it only if the current preference still equals Winix Copy's applied value. Numeric badges are suppressed for this application; job execution/reporting and the separate progress overlay remain enabled. The existing initial-position KWin rule matches both identities and Winix Copy captions, so it does not move file-manager windows.

`tests/desktop_integration.py` checks standalone/companion identity and reversible badge settings on an isolated D-Bus/config/data session, including upgrade, repeated install and later user overrides. `tests/taskbar_probe.qml`, hosted by `winixcopy-bridge-host`, provides a read-only live TasksModel/SmartLauncher snapshot for compositor verification. On Wayland that test executable must temporarily declare `org_kde_plasma_window_management` in a desktop entry's `X-KDE-Wayland-Interfaces`; remove the test entry afterwards. `tests/live_smoke.py` identifies the viewer by PID and checks its native app ID, since its window class can now be Winix Explorer's.

## Files

- `src/bridge.*`: local QML extension, user configuration watch, asynchronous protocol handshake, state publication and control reception. Loaded only by the presentation overlay; it links Qt QML/DBus, not a replacement KIO library.
- `plasma/Forwarder.qml`: independent jobs-only model, stable per-job keys, native-state snapshots, final-state debouncing and native model control calls.
- `src/main.cpp`: viewer lifecycle, D-Bus API, bounded input, sender verification, enable/disable and diagnostic status. It creates no system tray item.
- `src/window.*`: regular top-level window with a custom Windows-style caption, compact per-job views, speed sampling/graph, expandable details and supported controls. Caption close hides the viewer; the per-job cancel button cancels that operation.
- `src/transfermetrics.*`: monotonic byte-rate sampling, robust weighting of brief deviations, adaptive historical speed and remaining-time estimates. This is presentation-only and links no replacement transfer engine.
- `assets/fonts/`: embedded Selawik fonts and upstream license/provenance. Installed Segoe UI takes precedence.
- `tools/winix-copy-integration`: user-local overlay generation with patch guards and ownership metadata; initial-position KWin rule. It preserves system files and unrelated window rules.

## Protocol

The viewer owns `org.winix.Copy`, object `/WinixCopy`, interface `org.winix.Copy1`. `Ping()` returns protocol version 1 only while enabled. The bridge owns `org.winix.CopyPlasmaBridge`; the viewer accepts job updates only from that connection. `Update(token, json)` publishes a bounded snapshot; `Command(token, action)` carries a control request. Tokens are prefixed with a new bridge-session UUID.

No transferred file content crosses this protocol. Strings are displayed as plain text, not executed or interpreted as HTML. The viewer holds at most 128 visible job entries. Successful completed entries expire once; errors remain until dismissed. User-requested cancellation removes only its own card when KDE ends its progress, without an error alert.

## Fallback

Native progress is suppressed only while the bridge has a responsive, enabled viewer. Handshakes time out after one second and recur every 1.5 seconds. If the viewer disappears, freezes or disables itself, the native model is shown again. Transfer execution does not depend on a viewer response.

The caption close button, Escape and window-manager close all call `ProgressWindow::closeEvent()`. It snapshots the card identities, dismisses already stopped cards and requests native cancellation for each active killable job, including paused jobs. Live cards remain visible until native termination/removal; an unsupported publisher remains visible with an explanation. Close requests never kill a shared file-manager process or fabricate cancellation. `WinixCopy::Close()` follows this path. Minimize and explicit `WinixCopy::Hide()` are presentation-only and keep operations running. Closing an idle window hides it; the viewer remains available for new jobs. Terminating the originating application retains KDE's original behavior; Winix Copy does not promise transfer survival in that case. KDE's native conflict and authentication dialogs retain their ownership and appearance.

## State ordering

Plasma can emit state/error/detail changes separately. Final snapshots are delayed briefly so an error is not accidentally presented as success. A job completed while the viewer is disconnected is recorded as already finished and is not reopened when the viewer returns. Existing history is not replayed when Winix Copy is enabled.

## Progress rendering

An expanded single-job window is 450 × 366 logical pixels, including its 30-pixel caption. Qt applies the screen's actual scaling; no global DPI override is used. A 100 × 100 logical-pixel `ProgressRing` sits to the left of the 280 × 100 graph (20-pixel text header plus the original 80-pixel plot), with a 16-pixel gap. Pause/cancel share the description row. The right-hand graph panel adds a 16-pixel current-item row and four-pixel gap above the graph; the circle aligns with the graph below that row. The compact layout remains 450 × 168, with a 396 × 12 progress bar and text percentage; it hides the circle and current-item row. The percentage label uses its font's full line height, with twelve logical pixels between it and the bar. Compact top/bottom margins of 10/10 pixels preserve the original overall height. Its track and completed fill have fully rounded ends, with a radius of half their smaller dimension, and no outline. The track is `#404040` in dark mode and `#dedede` in light mode; normal progress uses a uniform `#0e66f0` fill. Job cards stack inside the bounded operations scroll viewport. Each card fits its full wrapped error label and independent log panel at the current content width. The frame grows up to the available work area, then the operations list scrolls. Log scrolling remains independent; width changes refit wrapping. Native failure wording, plain-text handling and state colors are retained; intentional cancellation follows the lifecycle described above.

The graph stores `(completed fraction, displayed speed)` observations each animation frame. Confirmed progress uses byte precision when it agrees with the native percentage. A critically damped follower keeps the edge's horizontal velocity continuous across batched reports, bounded by confirmed work; the circular arc, its centered percentage, the caption and collapsed text percentage follow that same frame's fraction. `JobCard::refreshProgress()` updates `ProgressRing` from the graph callback without a second timer or progress model. The arc starts at twelve o'clock and advances clockwise; it uses a gray track and a blue vertical gradient (`#0e66f0` to `#1e87f8`), with yellow for pause and red for errors. The center and accessibility name distinguish preparing, complete, paused, stopped and completed states. Diagnostic presentation snapshots include `ringFraction` and `ringPercentage` for synchronization checks. Bounded critically damped motion, with a gentler response to small fluctuations, drives both the curve tip and the speed number in the graph’s upper-left corner from one value, without a delayed numeric average or horizontal guide. Zero is the bottom border; the highest displayed speed recorded in the job is the first horizontal grid line. A new peak rescales the entire history with the same linear mapping. Shape-preserving cubic interpolation passes through retained extrema without overshooting. Each of 512 progress bins retains its first/minimum/maximum/last observations (at most 2,048 total); no distance-based painting filter discards peaks. The expanded view has no independent bottom progress bar. Samples beyond a revised progress estimate are truncated. Unknown past speed is not recorded as fabricated samples. For painting only, `SpeedHistory::path(..., true)` anchors the first rendered point to `plot.left()` at its measured speed before interpolation, without modifying the observations. Later knots, extrema heights, the scale and the actual progress endpoint remain unchanged. A single observation renders from that left anchor to its own progress coordinate. This anchor is recalculated for every paint, so resize, maximize/restore and hide/reopen cannot scale an initial gap. Pause freezes history and changes the accent to yellow; failures use red. Collapsing details replaces the graph with a thin progress bar. ETA refreshes with data and the estimator clock, using its intentionally longer averaging window. Diagnostic job snapshots include the current presentation values. See [transfer estimates](transfer-estimates.md) for timing and validation.

The six aligned detail rows are Size, Progress, Time remaining, Duration, Source and Destination. Duration uses a per-card `JobDuration` accumulator with `QElapsedTimer` nanoseconds, preserving fractional active time across reports and pauses; the existing metrics tick only refreshes its `HH:MM:SS` label. Measurement begins with the first observed snapshot, excludes confirmed native pauses and freezes permanently at the first stopped snapshot. Hidden/collapsed views keep measuring without a separate timer. Diagnostic snapshots expose `durationMs` and the displayed `durationText`; earlier activity/pause history and viewer restarts cannot be reconstructed. The expanded default window grows by one 16-pixel detail row; compact sizing is unchanged. The filename is now above the graph in `currentItem`, with a separate `currentItemCaption` and middle-elided `fileName` label. `JobCard::updateData()` selects Now copying/Now moving for the reported English Copying/Moving summaries (case-insensitive), and Current item for other summaries. It uses the same source basename previously displayed in the Name row. The filename remains plain text, the tooltip retains its full reported name, and the accessibility name includes both caption and filename. Diagnostic snapshots expose `currentItemCaption`/`currentItemName`; changing the reported item updates both labels and tooltip. No old Name row remains. Size is the native transferred byte count of the entire reported payload; For captured operations, Progress and the operation description use the same per-job read-only FileLogModel as the selected log panel: files, directories and links share one total, and only confirmed Completed rows advance the numerator. The card refreshes this committed snapshot every 500 ms even with logs closed. New writers maintain an incremental completed count in meta; legacy logs calculate it only on revision changes within a read transaction. Incomplete inventory counts are marked known. Uninstrumented publishers retain explicitly labeled native file counters without a claim of confirmed completion. Unknown totals remain explicitly unknown. `SpeedGraph` owns the single `transferSpeed` label, inset eight pixels from the left and two from the top. Its 20-pixel header contains no grid, curve, fill or progress boundary. `refreshSpeedLabel()` runs on snapshot/animation updates from the same `m_speed` value as the curve tip; pause retains history and shows Speed: Paused. Completion/errors show Speed: Finished/Stopped. `JobCard::presentation()` reads `speedText` from the graph. The compact view hides this label. Directory paths use middle elision, with tooltips retaining the full reported path. URL passwords, queries and fragments are omitted from the detail paths. Missing destination descriptions fall back to the bridge's effective destination URL.

Active transfers omit configuration controls from their body. Enable/disable is accessible through the checkbox in the idle view, launcher desktop actions and CLI. The progress window has no context-menu handler or window context-menu actions; right-clicking its caption or background opens no menu. Labels use plain text; folder-name color ranges are drawn with QTextLayout rather than interpreting publisher-supplied markup.

After a job card processes a nested `LayoutRequest`, the window recomputes its content size and updates native size constraints. This matters on Wayland, where the click handler can run before nested layout hints settle. Tests wait for compositor replies so a transient requested size cannot conceal a later blank-area regression. Identical snapshots do not directly update widgets; active motion and a one-second estimation clock may continue independently. Paused graphs do not animate or resample. The trusted bridge owner is cached from D-Bus ownership notifications, avoiding a synchronous service-owner query for every progress report.

## Packaging and upgrades

System files are never patched. The installed applet is copied and its native progress filters gain one condition. The original source hashes and distribution package version are recorded. Reinstallation refreshes the overlay from the current system version; an unknown layout is rejected. A pre-existing unowned user overlay is a conflict, not permission to overwrite it.

The first installation/plugin upgrade needs a Plasma reload. Subsequent enable/disable changes are configuration-only. `WinixCopy` remains a separate project and requires no Winix Explorer fork or file-manager adapter.


Log preferences are shared through `logsettings.{h,cpp}` and the desktop
`winixcopyrc`. The private KIO capture checks recording before its extra inventory,
and the writer also refuses to start when recording is disabled. The viewer
retains its initial per-operation recording decision for fallback jobs. The
Winix Explorer settings page uses Winix Copy's CLI/D-Bus contract, rather than a
second application-profile preference. Folder history preserves late bindings.

`logcleanup.{h,cpp}` runs SQL inspection/deletion only in the isolated helper.
The viewer launches it at startup, every minute and after settings changes, excluding
current card paths. `logaccess.h` supplies a shared writer/reader/export lock
separate from writer leases and SQLite locks; cleanup requires exclusive access.
Schema 6's end/last-activity timestamps define retention without migrating older
logs. Retention stores a separate value and days/hours/minutes unit and converts to elapsed milliseconds with 64-bit arithmetic. Legacy day settings remain readable; invalid stored pairs fall back to 14 days. Clock injection makes expiry tests deterministic. Missing/inaccessible
folders, legacy/orphan logs and family validation are covered in the retention
suite; an existing native KIO process exercises the settings boundary.

## Source ownership after the 2026-11-22 audit

`src/window.cpp` owns the shared window, sizing, title bar and card lifecycle.
`src/jobcard.cpp` owns one operation's details, timers, counters and log panel.
`src/progresswidgets.cpp` owns the ring and speed graph. Private
`window_p.h` and `windowcontrols_p.h` share presentation policy and controls;
there is one progress/metrics model. The split preserves the public classes in
`window.h` and keeps each implementation below 500 lines.

Reader RPC chunks are bounded by bytes as well as the existing 128-row count;
a fetched lookahead row is retained for the next request. Export workers own
independent readers and files, and communicate completion through a context-bound
Qt connection. A removed recovery manifest stops its worker; the service also
terminates workers whose operation directories disappear, then exits when idle.
See [security and maintenance](security.md) and [audit evidence](audit-20261122.md).

The bridge requires the trusted `ResumePresentation(liveJobs)` handshake to return
presentation protocol 3 before suppressing native jobs. The count comes from the
forwarder's native `activeJobsCount` and includes suspended jobs; historical
stopped rows do not consume capacity. `PresentationProtocol()` reports 3 and
legacy `Ping() == 1` remains available. Older viewers keep native progress visible
until upgraded/restarted. Every Update reply is checked. Rejection, timeout or
loss of readiness restores native progress, asks the viewer to release its
incomplete presentation and schedules a retry after 1.5 seconds. The normal
1.5-second health timer also remains in use. An outstanding probe and a retry
timer bound attempts even when configuration-directory changes arrive rapidly.
Above 128 active jobs, native progress remains visible without cycling partial
viewer windows; reducing the count resumes forwarding automatically.

A successful handshake clears fallback and the forwarder's existing active-change
path sends current native running/paused snapshots with their original identities.
Stopped history is not replayed; pause/resume/cancel still target the original
native job. Generations change on failure, configuration change and viewer-owner
change, so delayed replies cannot invalidate a later recovery or bypass explicit
disabling. Fallback reasons and successful automatic recoveries enter the session
journal. Source-side log bindings survive release; native row removal retires them
even while forwarding is inactive. The ordinary ten-second unused-binding cleanup
preserves bindings during fallback. A new native job-server owner still clears
bindings, since those identities belong to a different server. Presentation cards remain allocated across temporary release, including their
JobDuration accumulator, TransferMetrics estimator, SpeedGraph samples/scale and
log panel/column choices. `suspendReporting()` holds the observed clock and rate
anchors without inventing samples; an identical fresh snapshot also resumes the
existing card. Source-side file outcomes remain independent.

The viewer hides suspended presentation, rejects stale controls/activation, and
reveals the retained operation after its first fresh running/paused snapshot.
The forwarder still delivers terminal facts for an operation it previously
published; the inactive bridge admits only those stopped snapshots during a
retryable failure. Unknown stopped jobs cannot create new history during fallback.
Retained terminal cards follow normal cancellation, auto-close and error policies.
The existing 128-card bound remains in force; completed cards can be displaced to
make room, and native progress stays available above the active-job limit.

`native-presentation-recovery` repeats three rejected-update outages, explicit
disabling, and two stopped-viewer outages during one real KIO copy. It checks
current identities/paused states, jobs starting/ending during fallback, recovered
controls, one HTTP source request, SHA-256, and the same exact source-side log with
one confirmed outcome. `native-capacity-fallback` includes paused jobs, leaves all
129 native operations visible and automatically resumes the remaining 109.


Configuration uses fresh private INI snapshots parsed by Qt's original codec.
Updates acquire the ordinary QSettings lock, merge after acquiring it, and commit
atomically. This avoids QSettings filename/size/mtime cache collisions without
changing the existing INI types, log directory lists or geometry encoding. The
same policy serves the viewer, bridge and captured publishers. Snapshot copying opens the source before
reading its metadata: a preliminary `QFile::exists()` could cache metadata for
a different inode during atomic replacement and make `readAll()` return empty.
The concurrent-reader/writer regression keeps enabled/disabled preferences intact
through 1,200 geometry replacements. Snapshot copying
is per settings access, not per captured file event or graph frame.

If temporary snapshot storage is unavailable, configuration reads fall back to
ordinary QSettings reads instead of substituting default preferences. Updates
still require a staging file and return failure without altering saved settings.
This preserves disabled logging/title-bar choices during temporary-storage faults.

CLI calls that save preferences (`SetEnabled`, `ConfigureLogs` and
`ConfigureWindowV2`) have a bounded 30-second D-Bus reply deadline so a durable
atomic settings commit can finish on busy storage. Read-only/status and operation
control calls retain their 2.5-second deadline. A timeout does not restart a
transfer or replace the logging/transfer engine. The final packaged behavior is
covered by the [2026-11-28 validation](release-validation-20261128.md).
