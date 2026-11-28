# Automatic native capture maintenance — 2026-11-26

> Historical design, superseded by [prebuilt native capture](prebuilt-capture-20261127.md). Current binary packages do not compile or download native capture sources on the user machine.

The supported source floor remains **Qt 6.7.2 / KDE Frameworks 6.7.0** for
**Ubuntu 25.04+ KDE and Fedora 41+ KDE**.

This follow-up removes the launcher failure and the user's manual adapter
rebuild step after native KIO/KJobWidgets updates. It retains the native-source
ABI check internally: private KIO instrumentation still needs a matching native
build, now maintained automatically rather than imposed as a fixed package
release or a manual user task.

## Behavior

`winixcopy-run` selects a matching installed or automatically built adapter pair.
An unavailable, stale or damaged adapter never prevents the requested application
from opening: it starts with native system libraries and schedules maintenance
in the background. Inherited stale capture paths are removed before execution.

A user systemd timer checks support after login and every 30 seconds. The
installed source support kit rebuilds both adapters from authenticated native
sources, runs a real isolated copy/log integrity probe and atomically switches
the active generation only after success. Concurrent attempts use one lock;
failed attempts retain their diagnostics and retry without publishing a partial
pair. Existing processes are not killed or restarted. Finished build trees are
removed; validated library generations remain available.

**During preparation, newly started operations have overall operation records
through the existing Plasma bridge, without per-file records.** The log panel
explains this limitation. Detailed capture returns for applications launched
after preparation finishes; earlier operation histories are not fabricated or
retroactively reconstructed. This temporary change in detail is explicit, not a
claim that a stale private library can safely work with every future version.

`winixcopy --status` exposes the maintenance state and any retry diagnostic in
`capture`. State is stored in the user's Winix Copy state directory; build inputs
and validated generations live in the Winix Copy cache. The source installer
retains the ordinary compiler/CMake/Qt/KF development prerequisites needed for
automatic rebuilding. No Qt private SDK or Python GUI bindings are required.

## Native source acquisition

On APT systems, the helper derives the repository containing the **installed**
binary version, including its signing-key configuration. It creates a source
index configuration and cache under the user's build tree, verifies the normal
APT repository chain and downloads matching sources. System repository files
are not edited and users do not have to enable `deb-src` manually.

On Fedora, DNF uses the enabled native binary repository's source counterpart;
SRPM signatures are checked before native `%prep`. Package transactions that
briefly report both old and new RPM versions defer selection instead of combining
version strings or loading a mismatched pair.

The same patches handle original Frameworks 6.7, Ubuntu's 6.12 and Fedora's
updated 6.18. Batch rename hooks locate their native dispatch independent of
indentation and record the explicit unchanged-name skip in newer implementations.
Optional Python bindings are disabled when building JobWidgets: the C++ adapter
does not need Python development headers, Shiboken or PySide.

## Verification

Evidence: `qa/automatic-capture-20261126-213241/`.

- The owned Fedora 41 guest received a real native package update from Qt 6.7.2 /
  KF 6.7 to **Qt 6.8.3 / KF 6.18 / Plasma 6.4.4**. The installed timer, not a user
  build command, performs native capture renewal.
- During the stale-adapter interval, a real launcher invocation returned success
  in **0.071 seconds**, stripping an inherited stale capture library path.
- Ubuntu authenticated source acquisition succeeds with a user-local source
  configuration. Missing-adapter recovery runs automatically against its native
  Qt 6.8.3 / KF 6.12 packages; system repository configuration is checked unchanged.
- Regression checks cover complete-pair activation after the probe, refusal of
  mixed native identities, failure rollback/backoff, native RPM transaction
  detection, repository selection and preservation of signing settings.

Final distinct-suite coverage is **34/34 on Ubuntu and 34/34 on updated Fedora**,
with zero skipped suites, combining the initial full runs and the targeted
reruns after fixes. The earlier original Fedora 41 baseline retains its 33/33
result. `qa/automatic-capture-20261126-213241/results.json` maps every suite to
its final evidence rather than describing the first runs as clean.

- Installed launchers and installed writers copy 37 Unicode-named files with
  exactly 37 unique file records, a complete 38-item inventory and SQLite
  integrity checks on both environments. Stale manifest fixtures still permit
  application launch and remove inherited stale library paths.
- A real Dolphin process remains running during renewal and after automatic
  activation; the latter uses the automatically renewed pair. Both adapters
  have no direct `Qt_6_PRIVATE_API` import.
- Native KDE 6.18 batch rename with three unchanged names matches native return
  values, preserves all filenames and records all three explicit skips.
- Native cancellation, crash recovery and logging-failure policies pass. The
  persistent storage-full fixture now isolates its recovery service so the
  fault applies to automatically restarted SQL workers; clearing it restores
  complete, readable journals in both stop-on-failure modes.

Initial failures and corrections are retained. UI transition assertions now wait
for the exact expected asynchronous geometry. The window-close fixture waits
for its actual test-host D-Bus name. Plasma fixture diagnostics force stderr
logging, and allow cold-start time. Fedora's partial Qt/KF update initially left
`spirv-tools-libs` 2024.3 with Qt ShaderTools 6.8.3, producing an undefined SPIR-V
validator symbol in the system's GraphicalEffects plugin. Updating that native
package to its repository version 2025.1 fixes the complete notification applet;
this is a coherent native-system requirement, not a Winix Copy version pin.

The host's installed binaries, current Plasma session and running user transfers
were not replaced or restarted by these isolated tests. The two task-owned QA
virtual machines are shut down after evidence collection.
