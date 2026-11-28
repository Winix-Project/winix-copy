# Fedora RPM validation — 2026-11-27

> Historical on-device-build candidate. The later [prebuilt validation](prebuilt-validation-20261127.md) supersedes its distribution design; this receipt does not approve a new public Beta RPM.

One x86_64 binary: `dist/rpm/winixcopy-0.1.0-0.2.beta2.x86_64.rpm`.
Size: 1,115,575 bytes. SHA-256: `ae7fe212f547c460b7a9d62b9d65e5e9ad50365aa4b094b701a6ca819b50dd07`.
The exact same file passes every target below, with SELinux Enforcing.

| Native Fedora + KDE runtime | Qt | KIO / JobWidgets | Plasma workspace | X11 + KWin Wayland |
| --- | --- | --- | --- | --- |
| Fedora 41 | 6.8.3-2.fc41 | 6.18.0-1.fc41 | 6.4.4-1.fc41 | Pass |
| Fedora 42 | 6.10.2-2.fc42 | 6.25.0-1.fc42 | 6.6.4-1.fc42 | Pass |
| Fedora 43 | 6.10.3-1.fc43 | 6.30.0-1.fc43 | 6.7.6-1.fc43 | Pass |
| Fedora 44 | 6.11.2-3.fc44 | 6.32.0-1.fc44 | 6.8.3-1.fc44 | Pass |
| Fedora 45 | 6.11.2-3.fc45 | 6.32.0-1.fc45 | 6.8.3-1.fc45 | Pass |

The application is built on updated Fedora 41: Qt 6.8.3 / Frameworks 6.18.
The common source floor remains Qt 6.7.2 / Frameworks 6.7; the actual binary
also requires the public `Qt_6.8` ELF ABI. DNF installs compatible Fedora 41
updates. Qt/KF dependencies have minimum bounds, with no equality release pins.
No Python minor ABI pin, versioned bytecode, direct Qt private ABI or build
RPATH is shipped. Private adapter libraries provide no global KDE capabilities.

## Changes and native renewal

Native RPM packaging retains system KIO and native dialogs. The same capture
hooks preserve older source layouts and newer list names/batched skips,
`finishWithError`, mkdir return types, delete notifications and tracker changes.
A native directory conflict exposed a skipped destination prefix reported as a
source. Capture now maps that active destination to its observed source before
recording the skip; the containing directory and all children finish Skipped.
The final SQL writer implementation remains unchanged after an ineffective SQL-side trial.
The complete applet's native identity, embedded/loose QML and translation path
continue using the already tested public-Qt source helper.

Native 6.18, 6.25, 6.30 and 6.32 pairs build/probe successfully in their actual
Fedora environments. The initial pairs on 42–44 build before test-only native
headers and Ark are added. The corrected SDK changes capture logic without
adding dependencies; its timer builds/probes/activates new ordinary-user
cache generations on 42–45. Fedora 41 uses its matching packaged pair.
Both adapters are selected together, after a real native copy and SQLite
integrity probe. Source/ABI identity checks are internal maintenance checks,
not fixed package dependency requirements. During renewal, applications
continue opening; overall logs remain and detailed logging returns for newly
opened applications once their pair is ready.

## Final checks on every target

| Installed package check | Result per Fedora version |
| --- | --- |
| Real X11: D-Bus /usr/bin activation, complete/reopened native Plasma applet, 37 Unicode files, HTTP window, exact source log binding, disable | 8 pass |
| Real KWin Wayland: the same installed behavior and data checks | 8 pass |
| Copy/move, cross-filesystem move, single/batch rename, links, private trash/restore, delete, HTTP upload/download | 14 pass |
| Cancellation, file/directory skips, rename/overwrite, permission/missing-source errors, storage faults, publisher crash | 10 pass |
| Writer SIGBUS/truncation, missing helper, strict stop, SQL recovery and isolated state | 8 pass |
| KDE terminal outcomes, cancellation/removal races, concurrent identities and source loss | 49 pass |
| Close/cancel, pause, hidden CPU and Ark compression/extraction | 8 pass |
| Earlier-version fixture, actual upgrade, removal and direct reinstall; preferences and logical SQLite content preserved | 4 lifecycle phases pass |
| Installed checksums, DNF consistency, active maintenance timer | Pass |

The earlier-version package is an explicitly identified QA fixture with the
candidate's full payload and older version metadata, not a historical release.
Removal stops only maintenance units and removes owned payload while preserving
user data. Reinstall enables maintenance in existing user sessions. No viewer,
Plasma process or live user transfer is restarted by package scripts.

The focused C++ result suite passes 15 QtTest entries (including setup/cleanup).
Source preparation regressions cover both components at 6.7, 6.12, 6.18, 6.24
and 6.29, in addition to the actual newer native builds above. The binary and
source bundles include native license notices and signed corresponding Fedora
SRPMs. The source RPM explicitly declares the installed native identity/worker
packages needed by a fresh builder. A source-only metadata/fixture refresh
preserves the tested binary SHA and all compiled sources and the runtime recipe.

## Test environment and retained diagnostics

Tests use owned writable cloud-image clones with distribution KDE runtimes,
private D-Bus/XDG sessions, Xvfb, and actual KWin Wayland. New KWin on 44/45
cannot composite in a guest without a render device. Adding a virtio GPU and
EGL display to the owned guests resolves that test-host limitation; the final
matrix uses actual KWin. Initial Weston/Pixman diagnostic passes are not used
as substitutes for these final KWin results.

Prepared test images for 42–44 lacked source repository definitions. Official
source counterparts were added to those disposable guests; the package's
maintenance code does not edit system repositories. Interrupted upstream RPM
downloads were retried. Initial runs during parallel package installations
exceeded the logger's fixed local durability deadline; later final runs retain
the strict error/count/hash assertions. Asynchronous SQLite delivery is awaited
before checking directory-skip and cancellation terminal rows. Noninteractive
permission fixtures suppress their own native modal delegate, preserving the
actual native error requirement. Original failures and the ineffective SQL
trial remain in QA evidence rather than being described as clean initial runs.

RPM lint reports zero errors and zero badness. Seven warnings describe shared
hard links for identical native license notices. Narrow configuration filters
cover intentional private SDK data and the local beta's unset public URL.

Evidence: `qa/fedora-rpm-20261127-130941/results.json`, each target's
`collected/rpm-audit/verified-corrected/`, lifecycle proof, screenshots,
source-input hashes, static checks and phase receipts. Existing DEB artifacts
remain byte-for-byte unchanged. These are the currently verified Fedora KDE
versions; unissued future Qt/Plasma layouts are not claimed as tested.
