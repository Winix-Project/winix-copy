# Winix Copy features

Winix Copy brings Windows-inspired progress presentation and persistent file-operation history to KDE Plasma 6. The originating KDE applications remain responsible for file operations, conflict handling and authorization.

## Visual design, progress and time estimates

The Windows-inspired layout combines a circular indicator, a live graph, clear typography, consistent controls and meaningful state colors. Compact and expanded views suit different amounts of detail.

- Compact progress bar or expanded circular percentage indicator and speed graph.
- Current file, transferred size, item count, source, destination, speed, remaining time and active duration.
- Shared graph/numeric speed presentation, retained peaks and explicit initial Measuring state.
- An approximate remaining-time estimate adapts to measured throughput and progress, while active duration is tracked separately.
- Active-time duration excludes confirmed pauses and stops at the native terminal result.
- Running, paused, failed and successful states have distinct blue, yellow, red and green accents.
- Unknown sizes, unavailable speed and unconfirmed outcomes remain explicit.
- Long paths and filenames have full-value tooltips; reported passwords and URL query/fragment data are removed from displayed paths.

See [transfer estimates](docs/transfer-estimates.md) for measurement and presentation behavior.

## Native controls and operation lifetime

- Pause, resume and cancel are available when the native job offers them.
- Individual card cancellation affects that operation.
- Closing the main window requests cancellation of displayed active operations; minimizing or hiding it keeps them running.
- Successful operations normally disappear after 2.5 seconds. Automatic closing can be disabled.
- An open log postpones dismissal of its completed card.
- Errors and unconfirmed results remain visible until dismissed or handled by the documented capacity policy.
- Native Plasma progress returns if the viewer is unavailable or cannot present the complete operation set; recovery does not restart file operations.

## Several operations and flexible logs

- Independent cards, detail toggles and log toggles.
- Several open logs retain their own selection and scrolling.
- Per-log resize edge with keyboard controls; larger windows distribute available space between open logs.
- Automatic fitting to the available workspace, with an internally scrolling operation list for overflow.
- Compact operations retain a small fitted window; logs and overflow enable resizing and maximization.
- Minimize/hide choices are respected during ordinary updates; a newly reported operation reveals the shared window.

See [window behavior](docs/window-and-controls.md) and [file-log layout](docs/file-logs.md).

## Persistent file-operation history

- Native item inventory and immutable numbered result history are kept separately.
- Completion, skip, failure and cancellation come from native observations; pending/current items do not reserve result numbers.
- Retries retain earlier outcomes. Folder Ready describes folder creation or merging independently of transferred contents.
- Captured operations include copy, move, links, renaming, batch rename, deletion and trash/restore where the native component supplies those events.
- Uninstrumented publishers have clearly identified operation-level records.
- Resizable/reorderable columns, complete tooltips, record copying and text export.
- Committed logs remain after window closure. Recording and viewing use separate helpers.
- Retained logging events can be retried after storage problems; an unconfirmed-result count distinguishes delivery problems from file-operation failures.
- Configurable log directory and expiry, including indefinite retention. Cleanup protects active writers/readers and includes previously selected log directories.

See [file logs](docs/file-logs.md) and [logging recovery](docs/log-recovery.md). Helper separation provides crash isolation, rather than an operating-system sandbox.

## Integration and appearance

- Opt-in KDE Plasma progress presentation, using the installed notification applet.
- Normal notifications, original transfer engines and conflict/authentication dialogs retain their responsibilities.
- Complete prebuilt native logging pairs are selected and checked before an originating application starts.
- Native family updates are delivered as tested Winix packages; unsupported or damaged components receive an explicit unavailable diagnostic.
- Dark and System appearance with live updates, using the bundled Winix color runtime.
- Custom Winix-style caption or native desktop title bar.
- Optional Explorer settings integration plus standalone command/window use.

## Package scope and planned features

DEB and RPM packages target the [documented KDE environments](README.md#download-and-install). Source build requirements, package compatibility and native capture-family support are separate concerns.

Interrupted-transfer resumption and content hashing/verification remain planned for [0.2.0](TODO-v0.2.0.md). Recovering retained log events does not resume an interrupted transfer. Detailed logging adds inventory and recording work; a general speedup or fixed overhead percentage is not claimed. The [real-data benchmark matrix](docs/speed-benchmarks.md) records the required measurement process.
