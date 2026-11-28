# File logs and resizable progress window

Current delivery uses a durable local outbox and schema-8 event receipts. Failed
events remain available for retry, independent results continue, and a visible
count distinguishes unconfirmed storage from failed file operations. See
[recoverable log delivery](log-recovery.md) for the current error policy and tests.

Each operation with logging enabled owns a **Show logs / Hide logs** control beside its independent
**More details / Fewer details** control. Both remain available when details are
collapsed. Several logs can be open together; incoming jobs never retarget or
close an existing panel. A single subtle line separates complete operation blocks,
with no line above their control rows. Panels are created on first opening and
reuse the card's read-only model, column choices and reading positions.
The log is a plain,
monospaced, single-line record view with an interactive header and a dark `#141414` background matching the
supplied reference (light themes use `#f4f4f4`). A fixed first row labels ID, Updated, Status, Name, Source,
Destination, Size and Details. The
log background fills the entire lower panel, with no outer top, right or bottom
padding. A 20-logical-pixel inset keeps text and labels at their previous left
position; both scrollbars reach the panel edges. The routine Recording/Completed
heading is omitted; its status remains in the view tooltip. Waiting, incomplete
log, failure and export messages remain visible on the same log background.
The labels scroll horizontally with their text and remain visible while browsing
older entries. Both scrollbars have transparent tracks and the same Breeze
thumb drawing, colors, rounding and 5.6-logical-pixel thickness as Winix Explorer's
Explorer Experience (7 device pixels at 125% scale), with the full native drag
target. The horizontal bar applies the same treatment. These styles are built
into Winix Copy; no Winix Explorer installation or plugin is required. Without the
Breeze widget style, the native scrollbar appearance remains available.
Each operation has only two layout parts: fixed upper progress/details/controls,
and an optional expanding black `FileLogPanel`. The log starts with a preferred
height of 220 logical pixels (minimum 160, capped to the current screen). Its
six-pixel resize edge overlays the pane's black lower border; it is not a third
layout row. Arrow keys change its height, Home uses the minimum and double-click
restores the default. Dragging commits the current displayed sizes and changes
only the selected log, adjusting the normal frame or outer overflow as needed.
Extra height from enlarging the frame is shared evenly among visible logs, so
each pane always reaches the bottom of its operation. New rows do not grow it.
Rows/columns scroll within the pane; wheel scrolling continues through the
operations list at a vertical log boundary.

The operations list sits below the fixed caption and integration status.
Automatic fitting caps the complete window at 80% of the current screen
work-area height, excluding desktop panels. Content below the cap uses only its
required height; content beyond it scrolls inside that capped frame. The default content width remains 448 logical pixels inside
the 450-pixel frame. When vertical scrolling is needed, the actual native scrollbar
extent is added to the frame width, within the current display's available area.
This is the full interaction track, not merely the visible 5.6-pixel thumb. The
list reuses the same built-in scrollbar style as the logs, in both layout directions.
Errors retain their full wrapped height inside their operation and stay reachable
through the outer list. Resizing/refitting retains the first visible card and its
offset; additions do not jump to the bottom and removals above it preserve reading.
Automatic fitting shrinks with content and removes the outer bar/gutter when
everything fits. The current screen's full work area remains available for manual
enlargement and maximization: 80% limits only the automatic frame. Resizing is
available when any log is open or the outer list overflows, even with logs closed.
A selected content width and resize controls persist after logs close or cards
leave. Height is tracked separately: a horizontal-only resize retains automatic
height. With logs open, manual enlargement adds height to those panes; removing
other operations redistributes available height to the remaining open logs.
Without logs, the frame cannot grow taller than the actual upper content.
Closing the last log while maximized restores normal fitted height if the
remaining upper content fits on screen. Larger upper content can still use
maximization and outer scrolling. When closed-log content shrinks below the 80%
ceiling, automatic height resumes for later arrivals while the selected width is
retained. There is no independent region below the last operation, and no
removal-specific trimming flag. The bar disappears whenever content fits the
actual viewport and returns when necessary. A normal frame uses the work area;
maximization can use all of it when there is content to fill it.
One ordinary expanded or compact operation still measures 450 × 366 / 450 × 168
logical pixels before any manual override, provided it fits the automatic cap.
A new
concurrent operation starts with its own logs hidden, preserving the current
window and other operations. A fresh session starts at the default size; only the
window position is reused. Shared-panel visibility/splitter preferences are retired.
Log settings are available in Winix Explorer’s Settings → Winix Copy page. File verification remains deferred.

## What is recorded

For captured operations, the description and Progress detail count files,
directories and symbolic links from the same committed inventory as the log.
Progress reads `completed of total items completed`; only an explicit Completed
state contributes to its numerator. Running, paused, pending, skipped, failed
and cancelled entries do not. The log status tooltip also includes the completed count while recording. Confirmed item failures have a cached counter and keep the log warning visible even if a publisher reports nominal whole-job success. Each operation owns one read-only model, shared with the
operation’s own log panel and refreshed every 500 ms while its card is visible; hidden cards catch up when shown. Native progress
reports do not independently advance this item count. Byte progress, percentage,
speed, ETA and the separately displayed current filename retain their existing
sources. An incomplete inventory labels its count as known items.

Current durable publishers create schema 8; the legacy pipe helper creates schema 7. Both use immutable result records. Inventory totals/completions and the independent result count are maintained in the same transaction as their changes, including whole-subtree effects. Refreshing these
counts does not scan or materialize all rows. Version 2–6 item-state logs remain readable without migration and are explicitly labeled legacy logs. Version 2 databases, including
operations already running in an older source process, remain readable without
migration: their completed states are counted only when the committed revision
changes. A read transaction keeps legacy totals and completions consistent.
Each concurrent operation keeps its own model and inventory. Before a bound log
is readable the count says Calculating. Publishers without a detailed log keep
the native counter explicitly labeled files; its tooltip explains that the
reported counter may include the current file and cannot confirm completions.

Binary packages provide detailed capture through maintainer-built components from verified native KIO sources. The selected component is
loaded only into applications explicitly run with `winix-copy-run`, including the
Winix Explorer development launcher when this component is installed. System
libraries, the native transfer engine, conflicts/authentication dialogs and undo
remain owned by KDE. Other applications still supply their normal progress; a
progress-only publisher does **not** acquire a fabricated per-file history.

Before starting a captured copy/move/link, delete, batch rename or restore job, an independent KIO stat/recursive listing
records its inventory, including hidden entries, directories and symbolic links.
Listing errors make the inventory explicitly incomplete. Native discovery adds
newly encountered items too. Start, completion, skip, rename, overwrite, error and cleanup hooks update internal scheduling state. Terminal native acknowledgements append independent result records; progress states do not allocate result numbers. Delete completions come from the
native local worker or remote subjob result. Batch rename results belong to one
parent log; their internal move jobs do not create duplicate databases. Restore
uses the trash worker's original-path metadata and successful native result.
Internal symlink cleanup during a move also stays in the parent operation log.
A subtree confirmation preserves any earlier individual completion evidence;
where the native API reports only a subtree result, one numbered result identifies that scope. Internal descendant states record the inherited effect without inventing an individual execution event for every child.
The preflight owns a detached source list so it cannot invalidate native mutable
iterators. The 200 ms progress signals and the
500 ms viewer refresh are not used to infer success or discover transferred files.

Every inventoried item has a stable internal ID and one mutable scheduling row; a hash of its original URL
identity prevents distinct query-based download URLs from being merged when their
display paths are redacted. Passwords, URL queries and fragments are omitted from
display paths. A directory moved by a native atomic rename updates all inventoried
descendants with an explicit containing-item explanation. This extra listing has
a cost even when the native directory rename itself would be almost instantaneous.
The logger never substitutes recursive copy/delete for an atomic rename.

Successful completion comes from native completion events, not a changed filename
or a percentage. Remaining unconfirmed rows after a nominally successful job make
the log incomplete. Cancellation/failure retains all inventoried rows and marks
unattempted items accordingly. A process crash leaves its committed inventory and
unconfirmed result readable; it does not fabricate missing completion events or
restart the transfer. Changes to the source during transfer can cause explicit
unconfirmed/incomplete records. Source enumeration errors cannot prove the number
or names of unreadable children, and this is disclosed rather than guessed.

## Operation identity and text interaction

A matching private native-source **KJobWidgets** adapter sends `BindLog` with
the source job's database path, the returned native JobView object path and the
JobViewServer's unique D-Bus owner captured before registration. Winix Copy validates
the user, owner, native path and log directory, then attaches that path to the
Plasma bridge's exact notification ID. Pending association may arrive before or
after the progress card. Server ownership changes invalidate the mapping.
No timestamp/path guessing or directory scan selects a log. An uninstrumented
publisher receives an operation-level lifecycle log, never a previous operation's
files or an invented per-file inventory. When an exact detailed binding arrives,
it supersedes the temporary operation record without mixing the two inventories.

Each new operation has its own reader, selection, scroll positions and database.
Reports and late exact bindings update only the matching card. Removing the final
card hides the window. Successful cards normally expire after 2.5 seconds; an open
log retains its completed card until that log closes or the card is dismissed.
New operations preserve these open completed logs. With automatic closing enabled,
closed successful/cancelled cards can be discarded; failures and unconfirmed
results remain visible until dismissed or displaced at the documented card limit. Closing a window containing only stopped operations explicitly clears them.
Hiding ongoing progress keeps its presentation choices and independent source-side
recording. Existing databases stay on disk and never become another job's log.

The caption ×, Escape and window-manager close request native cancellation for every active killable operation, including paused jobs. Stopped cards are dismissed. Active cards remain until KDE reports a result/removal, and an unsupported publisher remains visible with an explanation. Explicit hiding/minimizing continues the operations. Hidden cards suspend their display/reader polling and refresh their own committed model when shown again; source capture and database writes continue independently.

The internal × requests native cancellation and removes only that operation's
card once KDE reports its cancellation/completion or removes its progress entry,
including when its log is open. Removing the last card hides the window. It does
not leave a red stopped card or a reporting-ended message. Detailed source logs
retain the actual completed, cancelled and not-processed records. The bridge captures the native job's final state/error/text before its row is
removed, so a received cancellation acknowledgement is recorded as Cancelled
rather than lost as Unconfirmed. Completed and Failed are preserved when they
race a cancellation request. Results express what KDE reports and do not imply
that a third-party application's internal threads have already exited. An observed
native cancellation in a fallback operation log says Cancelled by the user;
if no final native result arrives, that log preserves the cancellation request
and explicitly marks the result Unconfirmed. Other operations and their logs
continue independently. Actual native errors remain visible.

Pending, Running, Waiting and Paused items stay in the internal inventory. They
never reserve a public result number and do not appear in result-log text export (schemas 7–8).
The current item remains in the operation's progress area. Cancellation/failure
updates unfinished scheduling rows internally and adds one whole-operation
termination record, rather than thousands of invented per-file outcomes.
Explicit native failures and skips remain individual results. The adapter records terminal CopyJob subjob failures when KDE identifies the file/directory. If only a job-level failure is known, an active item remains Unconfirmed and only the operation failure receives a public result; no individual failure is inferred.

Results are immutable snapshots ordered by `seq DESC`. A result receives the next
number in the same transaction as its insertion, attempt closure, inventory state
and cached counters. Repeated acknowledgements of the same closed attempt do not
allocate a new number. An explicit new start after a terminal state creates the
next attempt, retaining all previous results. Result count is not a copied-file
count: one item can have a failed attempt and a later successful attempt.

The initial visual order and canonical copied/exported field order are:

```text
ID | Updated | Status | Name | Source | Destination | Size | Details
```

ID is the result sequence, independently of the internal inventory ID. It uses
at least four digits (`#0001`) and expands only when the result sequence requires
more digits. Inventory growth cannot change its value or padding. Updated uses
`DD-MM-YYYY HH:mm:ss`; underlying millisecond event timestamps remain available.
Result sequence represents recording order, not a claim about a global physical
completion order across parallel workers.

Directory preparation appears as `[FOLDER READY]`, meaning created or merged;
it does not assert that the directory's contents have been copied. A confirmed
source-directory removal during a cross-filesystem move appears as
`[FOLDER REMOVED]`. Native atomic moves/renames/restores/deletions carry explicit
subtree evidence. They retain KDE's native execution path.

Name is independent of the containing Source and Destination locations. Renamed
items show `old-name → new-name`, including conflict-driven renames. Trash's
internal identifiers do not appear as apparent user renames; restoration displays
the restored name. Permanent deletion has Destination `—`; unavailable applicable
locations say `Unknown`. Remote URLs preserve their protocol/host and omit secrets.
Names with newlines, tabs or backslashes are escaped in readable text; the database
keeps the original values.

Name, Source and Destination have fixed default content widths of 40 measured
monospaced characters. Status has a fixed default of 16 characters, sufficient
for `[COPY COMPLETED]`. Each adds the same 8-logical-pixel left and right padding
as every other heading and body cell. The minimum fits the heading plus padding.
Records, hidden Pending inventory, state transitions and name/path changes never
expand these defaults. ID uses its result-sequence digit count and width;
Updated retains its timestamp-format width, Size 14 characters and Details 40.

Every record occupies exactly one fixed-height line. Values that do not fit their
cell are visually elided (names/locations in the middle); a cell tooltip exposes
the full escaped value, and copy/export retains the complete original projection.
There is no wrapping implementation or planned Wrap option.

The QHeaderView header supplies native resize handles and drag/drop column
ordering, including moving any column into the first position. The minimum width
of each section fits its heading with the same 8-pixel padding on both sides.
Manual widths have no content-based cap and survive ordinary updates. Double-click
a divider to return that column to its default width.
Headers have a left divider matching the heading text color (`#b8b8b8` in dark
mode, `#505050` in light mode), except for the first section in the current visual
order. Every divider stays exactly one physical pixel wide, including at fractional
display scales. These dividers do not extend
through the body. Reordering changes display positions, not record chronology or
canonical copied/exported field order.

Width overrides and column order live only in the operation model's memory.
Hiding/reopening logs and switching concurrent cards retain that operation's
choices. A new operation or new application process starts with default order and
the default widths; no header state is saved in settings or SQL.

There are no background width queries, measurement workers, measurement caches
or width-revision fields. New log databases no longer create the former
width-only metadata column or its triggers. Existing logs remain readable
without modifying their schema. The shared display/export text projection and
ordinary paged row reads remain independent of column sizing.

The body paints only visible rows from bounded SQL pages. Pixel scrolling and
hit testing use fixed row height, with no per-record text layouts or height index.
Home reaches the newest entries and End the oldest. Headers stay fixed vertically
and scroll horizontally with the corresponding cells. There is no history
selector or follow checkbox.

Ctrl+C copies selected logical records and Ctrl+S exports a committed snapshot in
a background thread. Each exported/copied item remains one unwrapped line with
explicit field separators and the same readable field values; visual elision
never truncates the underlying names or paths. Schema-7/8 export contains the same numbered results as the panel, including failures and skips, in the same order. Its committed snapshot does not expose pending inventory. Legacy export preserves the original item-state format, including Pending rows. Retention follows the configured log settings. Retained log-event delivery can recover as described in the recovery guide; interrupted-transfer resumption and content verification remain deferred.

## Schema 7/8 and the V2 foundation

`meta` owns a persistent operation UUID, cached inventory/outcome counters, explicit termination
reason and a versioned JSON plan. `items` retains stable internal IDs, current
native-action state, source observations and observation revisions. `attempts`
links each execution attempt to its item, action, ordinal, source observation,
actual paths, timestamps and result. `results` links each immutable numbered
record to its item/attempt when available; operation-level records can have null
item/attempt references. Foreign keys are enabled in the writer. Schema initialization commits atomically. A bounded 128-entry attempt cache avoids repeated lookups; identical Pending discovery updates are skipped, and inventory writes do not materialize RETURNING rows. No full-inventory RAM map is retained. SQL triggers
reject updates/deletes of result history. Whole-log retention still removes an
expired database as a unit under the existing access/lease protections.

The KIO plan records original redacted source roots/destination, operation mode,
as-method and recursion semantics, and the initial CopyJob permission/conflict
options exposed by the adapter. Resolved targets are retained in inventory and
result snapshots. Listing observations retain available type/size/time/link
information. Local starts record `lstat` device/inode, size, mode and nanosecond
modification/change-time components without reading file contents. Observation
revisions identify captured metadata versions; they do not prove byte identity.
Already-running old publishers remain readable through the original Item frames,
but their new logs cannot acquire plan/observation data the publisher never sent.

Both `resumeImplemented` and `verificationImplemented` are false. No transfer-recovery
scheduler, byte-offset continuation, file digest, hash comparison or verification
UI is enabled. The stored plan is a foundation, not a promise that every operation
or old database can be replayed. Future recovery must validate required options,
source/destination versions, devices, conflicts and live-writer ownership first.
It must distinguish original-plan recovery from rescan, preserve deliberate skip
and cancellation, and protect recoverable jobs from ordinary history expiry.

Future content verification must retain an algorithm identifier, digest, input
scope, provenance and the source/destination observation being checked. It is a
separate action/attempt; a verification failure must not erase the historical
copy result. No fixed MD5/SHA columns or cached mutable library hash contexts are
needed. A missing hash is not a verified match. Native copy confirmation is not
content verification or a guarantee of storage durability. KDE remains the engine;
its optimized copy paths are not replaced to obtain a source byte stream.

Committed result pages are pinned to the refresh sequence, so concurrent appends
cannot shift uncached pages. Existing selection and reading positions follow the
same result identities when new results arrive above them. Inventory-only commits
refresh counters/status without resetting the result model or reloading pages.

## Operation coverage and publisher limits

The decisions recorded on 2026-11-20 at 12:00 Africa/Tunis were authorized for
implementation in this chat; wrapping was subsequently replaced by single-line
records and temporary interactive header controls. Current coverage is:

| Operation | Recorded source and outcome |
| --- | --- |
| Copy, local/remote transfer, download and upload | Detailed CopyJob inventory and native item completion/error events |
| Move, including atomic and cross-filesystem paths | Detailed Move records; native atomic completion updates inventoried descendants |
| Trash | Detailed CopyJob events labeled Trash, with actual final trash locations |
| Restore | Detailed RestoreJob inventory, original-path metadata and actual native restore results |
| Single rename in the same folder | Detailed moveAs records labeled Rename, with old/new names |
| Batch rename | One detailed parent inventory and confirmed result for every native child rename |
| Permanent deletion | Detailed DeleteJob inventory and native file/directory/subtree outcomes; no destination |
| Link creation | Detailed Link records and native link completion |
| Compression, extraction and any other forwarded KDE publisher without item capture | One explicitly labeled whole-operation record, based on its real running/paused/final state |

Progress operations presented through the bridge have a log when logging is enabled. This does
**not** provide per-file events that a publisher does not expose. Operation-scoped
logs say that per-file events are unavailable, preserve native file counters and
never count one operation record as one transferred file. Successful job termination
confirms the whole operation only. Missing terminal reporting or viewer termination
leaves that observation Unconfirmed. Source-side detailed recording remains
independent of the viewer; fallback operation observation requires the viewer.
Generic records are not a replacement for future publisher-specific item adapters.

Native operations are verified on disposable fixtures with filesystem/content,
complete inventory, stable identity, real final-destination, failure and binding
checks. Visual checks cover the same fixed layout with actual operation databases,
long and Arabic text, themes, selection/copy/export, scrolling and resizing.
The implementation evidence is retained under `qa/log-coverage-20261120/`.

## Storage, failure policy and durability

The default directory is `$XDG_STATE_HOME/winixcopy/logs`, falling back to
`~/.local/state/winixcopy/logs`. Each operation gets a timestamp/UUID SQLite database.
The Winix Explorer launcher preserves the desktop's directory outside its isolated
application profile. New databases are owner-readable/writable; new log directories
are owner-only. A local thread persists an immutable outbox; a recovery service starts installed
`winix-copy-log-writer` helpers for SQL delivery. All SQLite writes and WAL mappings
belong to separate processes. Schema-8 receipts commit with their event effects,
so helper restarts can replay without duplicating results. Batches contain at
most 1,024 events, normally with at most 80 ms aggregation. The local queue stays
bounded at 8,192 events / approximately 8 MiB, with 500 ms admission backpressure;
frames are limited to 32 MiB. Target disk failure does not occupy that RAM queue.
Failure of the local journal itself is explicitly reported as a different limit.
The reader materializes at most four 128-row pages, independently of total rows.
A kernel-held lock on a separate owner-only `<database>.lease` file identifies a
live writer. Recording checks never open/close the SQLite database inode: doing
so would discard that reader process's POSIX database locks. Existing logs and
still-running old writers remain supported on Linux by inspecting `/proc/locks`
and file metadata, without opening the old database to probe its lock. Lease files
may remain after completion; an unlocked file is not a live writer. Existing databases are read without schema migration.

## Log settings and automatic cleanup

Winix Explorer's **Settings → Winix Copy → Logs** section exposes three preferences:

| Preference | Default | Stored in the shared `winixcopyrc` |
| --- | --- | --- |
| Enable logs | On | `Logs/Enabled=true` |
| Log folder | Existing default directory above | `Logs/Directory` |
| Automatically delete logs after | On, 14 days | `Logs/AutoDelete=true`, `Logs/RetentionValue=14`, `Logs/RetentionUnit=days` |

The retention controls are a separate integer field (1–36500) and a Days, Hours or Minutes selector. Changing units keeps the entered number; the selected pair defines the duration. Turning automatic deletion off keeps logs indefinitely. The folder has Browse and Default buttons. Apply/OK validates an absolute path, creates a missing directory with owner-only permissions and checks a temporary write before committing. Failed validation leaves the saved preferences intact; Cancel discards the draft. Restore Defaults stages logging on, the original default directory and deletion after 14 days. Existing integration, geometry and unrelated settings are preserved.

`winix-copy --configure-logs '{"enabled":true,"directory":"/absolute/folder","autoDelete":true,"retentionValue":14,"retentionUnit":"days"}' --background` is the shared configuration API, including when the viewer is stopped. A running viewer owns the `ConfigureLogs` D-Bus call; a stopped viewer saves without starting a persistent presentation process. The source adapter reads these settings for each new native operation, including applications already open. `WINIXEXPLORER_DESKTOP_CONFIG_HOME` keeps capture and Settings on the desktop `winixcopyrc` outside the host's isolated profile; `WINIXEXPLORER_DESKTOP_STATE_HOME` preserves the default state directory. An explicitly saved folder takes precedence over the launcher's default `WINIXCOPY_LOG_DIRECTORY`. The existing `WINIXCOPY_LOG_ENABLED=0` override still disables recording.

Existing `Logs/RetentionDays` settings are read as days when the new pair is absent. Saving writes both new keys plus a legacy day value rounded upward, so older helpers retain logs at least as long as requested. The legacy CLI `retentionDays` field remains accepted as an explicit choice of days; mixing it with the new pair is rejected. Invalid or incomplete stored pairs fall back to 14 days. API saves reject invalid pairs, booleans/strings instead of numeric values, fractions, and unknown units before changing configuration.

Disabling logs stops the source inventory and writer, and suppresses viewer-side fallback records. It does not disable native progress or controls. The disabled operation's Show logs control is hidden. An already-recording operation keeps access to its existing log. Recording/folder changes apply to new operations; an existing writer finishes in its original directory, and an operation first observed with recording disabled does not acquire a partial fallback log after reenabling. Existing logs are not moved when selecting another folder. `Logs/Directories` retains previous folders for cleanup and late exact bindings.

An internal one-minute `QTimer`, startup and successful settings changes request a separate `winix-copy-log-writer --cleanup` process. SQL inspection stays outside the viewer and host. No system service or external scheduled task is installed. If Winix Copy is closed at expiry, cleanup runs on its next startup. Cleanup remains enabled independently of recording. A concurrent settings change is observed before deletion; cleanup can finish a file family without being killed halfway through and a pending scan uses the latest preferences. Failures are retained in `winix-copy --status` under `cleanup` and reported on stderr for retry on the next scan.

Schema 6 adds `meta.ended` and `meta.last_activity`. Normal retention starts at the operation's final event, including failed/cancelled operations. Crash/orphan and schema 2–5 logs use conservative last-activity/database/WAL modification times when no reliable end exists. UTC epoch milliseconds define elapsed minutes, hours and days; no local-midnight or daylight-saving boundary is involved. A day is 24 hours and an hour is 60 minutes. Exactly the selected duration is expired; a future timestamp is retained after a clock rollback.

Cleanup visits only the remembered directories, non-recursively. It recognizes timestamp/UUID database names and Winix Copy metadata/item schemas, checks ownership and regular-file status, and excludes symbolic links, hard links and unexpected companions. A separate shared `.access` lock covers writers, model readers and exports; cleanup needs the exclusive lock as well as an unlocked writer lease. Paths retained by current cards and logs with pending recovery outboxes are also protected. After closing its SQL inspection connection, cleanup removes the expired database and its WAL/SHM/journal/lease/access companions. Missing folders are harmless; inaccessible folders and deletion failures are reported without removing unrelated files. Existing readers and writers must be restarted after upgrading from a version without access locks.

Reproduce the temporal and actual capture checks with:

```sh
cmake --build build --parallel 2
ctest --test-dir build -R '^(log-settings-and-retention|native-log-settings)$' --output-on-failure
```

`tests/log_settings.cpp` injects an explicit time into `cleanupLogs()` without changing the OS clock. It covers 18 value/unit combinations (1, 2, 59, 60, 1440 and 36500 in each unit), the millisecond before/exactly at/after expiry, end versus creation, changed retention, cleanup/recording switches, clock rollback, live leases/readers/displayed paths, orphan/legacy logs, old folders, unrelated files, unsafe links and missing/unwritable folders. `tests/log_settings.py` uses the real CLI, fallback progress and one persistent KIO source process to prove that disabling capture creates no logger/database/inventory, reenabling uses the chosen folder, existing operation decisions persist, old-directory bindings work, displayed logs survive cleanup, settings survive restarts and startup cleanup resumes. It also rejects malformed/fractional/zero/negative/oversized JSON input without changing saved preferences, checks live and stopped-viewer saves, and observes the actual one-minute timer removing an expired generated native log. See `qa/log-settings-20261120/` for build, full-suite, installed-artifact and native Wayland UI evidence.

## Failure policy and durability

A helper crash, missing executable, storage error or frozen SQL worker leaves
original events available in the local outbox. The visible status shows the
unconfirmed-result count, reason and retry state. Independent record errors use
savepoints; storage failures retry complete batches with bounded backoff. A
60-second progress watchdog can replace a frozen worker under an exclusive
lease. Native completion waits only briefly for healthy delivery and hands off
a sealed journal to the service; it does not wait 60 seconds. Default mode keeps
KDE running. Strict mode requests cancellation when a logging error is observed.
See [recoverable log delivery](log-recovery.md) for exact ordering, time bounds,
corruption handling and resource limits.

Reading uses the same installed executable in a read-only mode. Each operation
model owns a separate reader; exports own independent read-only
connections. SQL cursors stream at most 128 rows per pipe reply, and the model
still retains at most four pages. Even externally truncating an already-mapped
WAL shared-memory file can therefore terminate only helpers, not the source
application or viewer. A reader failure reports an incomplete/unavailable log;
a later read-only connection can reconstruct SQLite's index and read the
committed data. A failed writer can replay only retained observed events; missing native
confirmation remains incomplete. Reader failure alone does not cancel a healthy
source-side capture. Exports commit their output only after a complete successful
stream. This isolates log SQL faults, not arbitrary crashes in the native
application or its other plugins.

For development/testing the capture process also supports these environment variables:

* `WINIXCOPY_LOG_ENABLED=0`: disable capture entirely; default is enabled.
* `WINIXCOPY_LOG_STOP_ON_FAILURE=1`: request native cancellation on observed logging
  failure; default is **continue the transfer and report an incomplete log**.
* `WINIXCOPY_LOG_DIRECTORY=/absolute/path`: override the directory for testing or a
  custom persistent location. Relative overrides are ignored.
* `WINIXCOPY_LOG_RECOVERY_DIRECTORY=/absolute/path`: isolate the local outbox and
  recovery service; ordinary use defaults to the shared user state directory.
* `WINIXCOPY_LOG_WRITER=/absolute/executable`: select the matching helper for a
  development/custom installation. Relative paths are refused. `winix-copy-run` supplies
  its installation's sibling executable; the viewer also checks its own executable
  directory and then PATH. A missing helper follows the same logging-failure policy.

Strict mode prevents a transfer from starting if the initial log cannot be
created. During a transfer it requests cancellation at detection, with checks
between native file operations and a health timer for a long current operation.
An already completed operation cannot be undone by a later logging failure.
No rollback of completed copies/moves is promised. Permissive mode never silently
claims that a failed log is complete. Viewer failure does not stop source-side
capture. FULL synchronization protects committed transactions; a crash/power loss
can still lose an uncommitted batch. This is not a per-event synchronous audit
guarantee across power failure.

The older pipe helper mode still supports opt-in one-second work pulses. These
pulses indicate liveness, not commit. Current publishers use durable outboxes
and transactional receipts instead. The eight-second SQL sync regression still
proves that slow durable I/O does not produce early acknowledgement or visible
uncommitted results. Native fault tests now verify replay, rather than expecting
permanent writer shutdown after a recoverable failure.

## Build and install

All components start from the common **Qt 6.7.2 / KDE Frameworks 6.7.0**
source baseline, targeting Ubuntu 25.04+ KDE and Fedora 41+ KDE. There is no
fixed Debian KIO/KJobWidgets release and no Qt private-header requirement.

The source builders query the installed packages, download their authenticated
native sources and apply distribution patches using `dpkg-source` or RPM's
`%prep`, followed by the same Winix Copy patch set. APT derives authenticated source settings from the installed package's binary
repository into a user-local index; enabling system `deb-src` is unnecessary.
DNF5 uses the source counterpart of the enabled native binary repository.
Builders never modify system repository settings, install system packages or
replace libraries under `/usr/lib`.

Binary packages install a catalog and complete prebuilt pairs beneath
`lib*/winixcopy/capture/variants`. The launcher checks both native upstream
families, file hashes and dynamic loading, then selects one pair. No automatic
source downloads, compiler invocation or cache generation occurs on the user's
machine. Unknown families require an updated prebuilt package; application launch
falls back to native libraries and overall logs with an explicit diagnostic.
Existing running applications keep their already loaded libraries. See
[the prebuilt packaging workflow](prebuilt-capture-20261127.md).

The commands below are for developers building from source, not prerequisites
for installing a DEB or RPM. A flat developer install must be rebuilt explicitly
when its recorded native source identity changes.

For Ubuntu 25.04 KDE, install:

```sh
sudo apt install build-essential cmake python3 python3-dbus patch dpkg-dev qt6-base-dev libqt6sql6-sqlite \
  extra-cmake-modules gettext libkf6archive-dev libkf6auth-dev libkf6config-dev \
  libkf6colorscheme-dev libkf6guiaddons-dev kde-style-breeze \
  libkf6coreaddons-dev libkf6crash-dev libkf6dbusaddons-dev libkf6i18n-dev \
  libkf6service-dev libkf6solid-dev libmount-dev libacl1-dev libattr1-dev \
  qt6-declarative-dev libkf6windowsystem-dev libkf6widgetsaddons-dev \
  libkf6notifications-dev libx11-dev libxkbcommon-dev
./install.sh
```

For Fedora 41 KDE, use its native release or update repositories, with their
native source repository counterparts available:

```sh
sudo dnf install gcc-c++ cmake make python3 python3-dbus patch rpm-build dnf5-plugins \
  extra-cmake-modules gettext qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qt5compat-devel \
  kf6-kio-devel kf6-kjobwidgets-devel kf6-kcolorscheme-devel \
  kf6-kguiaddons-devel kf6-kwindowsystem-devel kf6-kconfig-devel \
  kf6-karchive-devel kf6-kauth-devel kf6-kcrash-devel kf6-kdbusaddons-devel \
  kf6-ki18n-devel kf6-kservice-devel kf6-solid-devel \
  kf6-knotifications-devel kf6-kwidgetsaddons-devel \
  libmount-devel libacl-devel libattr-devel libX11-devel libxkbcommon-devel
./install.sh
```

For existing user-local development dependencies, pass their prefixes to
`python3 tools/build-log-capture --prefix-path '/prefix/one;/prefix/two'`.
The source package must match the installed native package; an unrelated upstream archive is not substituted.
`python3 tools/build-job-binding --prefix-path '/prefix/one;/prefix/two'` builds
the companion JobWidgets adapter from the native authenticated source. Both
commands accept `--build-root` and `--jobs`; `--print-library` returns their actual
built SONAME path without assuming a release suffix. The X11 timestamp uses the
public `KUserTimestamp` API, preserving X11 support without linking Qt private ABI.
`install.sh` builds both adapters, the viewer and `bin/winix-copy-log-writer`, and
installs them together. The private capture library no longer links Qt SQL; the
helper uses the existing Qt SQL/SQLite runtime dependency; the viewer's log code
also delegates SQL to it instead of linking Qt SQL directly. A viewer
restart loads the new panel; restart the **originating** application to load capture.
No Plasma restart is required for this viewer/capture update. Existing transfers
are not restarted and have no retroactive complete log.

An explicit terminal transfer can be captured with:

```sh
~/.local/bin/winix-copy-run kioclient copy /absolute/source /absolute/destination
```

## Verification and performance

```sh
ctest --test-dir build --output-on-failure
QT_QPA_PLATFORM=offscreen build/winixcopy-log-tests 1000000
python3 tests/log_capture.py build-log-capture/build/bin --files 100000 \
  --report qa/native-performance.json
python3 tests/log_edges.py build-log-capture/build/bin build/winixcopy-capture-driver
python3 tests/log_isolation.py build-log-capture/build/bin build/winixcopy-capture-driver
```

Build the optional edge-case driver by configuring `WINIXCOPY_KIO_INCLUDE_DIR` to the
KIOCore header directory. It uses the same private runtime as real transfers.
Tests use isolated temporary files/profiles and inspect native outcomes, complete
source inventories, unique IDs, destination contents, SQLite integrity, bounded
reader pages and failure policies. `native-log-edges` applies a file-size limit
to the helper to simulate a real SQL write/commit failure without filling the
user's disk. `file-log-locking` checks a separate reader process's real POSIX locks
before/after repeated recording probes and after the writer closes, for current
and legacy writers. `file-log-reader-isolation` kills a reader, verifies that
source-side capture continues and a new reader recovers, then invalidates a
generated shared-memory mapping for writer and reader together and checks that
the viewer survives with an initial warning, then reads every retained result after recovery.
`native-log-isolation` deliberately sends SIGBUS, truncates
only a generated WAL shared-memory file, stops the helper, removes its configured
executable and crashes it during startup. Current isolation cases use 64 fixture files each. Permissive copies must retain
matching contents while reporting or recovering the logging fault; strict-policy
cases must stop/prevent the native operation. No user transfer is fault-injected.

The million-row test is **a writer/model stress test**, with pending/start/done
events for each item. The separate 100,002-file test performs actual native KIO
copy and directory move, including a hidden file, symlink and Unicode/percent/quote
names. The paired disabled/enabled runs use the same generated source, in that
order; storage/cache/system activity can influence timing. These results are not
a universal overhead bound. Reports for this change are retained in
`qa/logs-20261119/` and summarized in the development log.

The result-ledger change was also checked with 100,000 synthetic results and a
real 10,000-file copy on 2026-11-21. The synthetic writer/model run retained no
missing or duplicate results, used a 288-row reader cache, and measured 33,556 KiB
peak publisher RSS; this is not a physical 100,000-file transfer measurement.
The real fixture included 10,002 non-directory entries after adding its hidden
file and symlink, and checked their contents. With logging disabled it took
1.505 seconds; with full inventory/results it took 2.523 seconds (about 68% more)
and produced a 17,047,552-byte database. The disabled run preceded the enabled
run, so this single pair is not a general performance bound. Detailed logs have
a measurable cost, especially for tiny files. Reports are retained in
`qa/result-log-architecture-20261121-101840/`.


## 2026-11-22 audit follow-up

Reader chunks now also have a byte bound and preserve lookahead rows; long detail
fields cannot silently exceed an RPC frame. Export protects database companions
and delivers completion through a GUI-context connection. Fresh Qt INI snapshots
avoid metadata cache collisions, while locked atomic updates preserve the original
INI types and unrelated keys. Overflow or rejected forwarding restores native
Plasma progress through presentation protocol 2. The audit's [findings and actual
checks](audit-20261122.md) and [security boundaries](security.md) supersede older
verification descriptions above where delivery and test counts have evolved.
