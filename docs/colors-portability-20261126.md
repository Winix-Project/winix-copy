# Guaranteed Dark/System colors and portable UI checks

> Historical implementation and validation report. The color work remains in the current source; later capture and installed-package results are recorded in [current testing](testing.md). The remaining adapter blockers below describe this dated stage.

> Follow-up: the later [common native capture baseline](capture-portability-20261126.md)
> replaces the logging dependency restrictions recorded in this historical snapshot.

Recorded: 2026-11-26 13:37, Africa/Tunis (24-hour time).

## Result

Every Winix Copy build now includes the existing Winix Dark/System runtime and
resources. A clean standalone build no longer depends on discovering a separately
installed Explorer color SDK. Dark remains the default; System follows the native
KDE palette. The shared appearance preference and live updates are retained.

On Ubuntu 25.04, all **23 configured CTest suites have passing final results**,
including **172/172 UI cases**. No global font, DPI or antialiasing override is
used. The first full run passed 22/23 suites; two completion-color assertions
inside the UI suite still counted subpixel-colored text edges. After restricting
those assertions to the plot, the entire UI suite passed on rerun. The other 22
suites ran successfully against the same unchanged production code. These are
combined final results, not a claim that the first invocation passed everything.

## Implementation

- `vendor/winix-colors` contains six unchanged source/resource files from the
  maintained Explorer color component. `source-manifest.json` records the origin
  and per-file SHA-256 values; original GPL-2.0-or-later notices and license text
  are retained. `SOURCE.md` documents coordinated updates.
- `CMakeLists.txt` always compiles the private static `winixcopy-colors` component
  and links it through the widgets target. KConfig is now an explicit normal
  build dependency at the existing KF 6.9 source floor. No external color SDK
  lookup, installation or exported development API is involved. The component's
  license/provenance files are installed with the application.
- `src/colors.h` always exposes the real runtime API. `src/main.cpp` initializes
  it unconditionally. The previous system-only fallback and conditional test
  registration are removed.
- `tests/ui.cpp::liveThemeChanges()` checks exact palette roles plus visible
  antialiased ink coverage, rather than requiring several near-solid glyph
  pixels. Blank or background-only captures still have zero ink coverage.
- `graphSpeedHasReservedHeader()` checks the speed label independently, then
  hides it briefly while requiring a uniform graph-header background. This
  detects grid, fill or boundary paint leaking into the header without confusing
  colored glyph edges with graph data. Pixel coordinates account for device
  scale. `completedProgressAndRetention()` counts success colors in the plotted
  region, with the header covered by its separate test.
- README and architecture documentation describe mandatory bundled colors,
  standalone mode selection, normal dependencies, licensing and test behavior.

The saved preference is unchanged: `[Appearance] Mode=Dark|System` in
`winixexplorer-appearancerc`. Explorer's existing interface can change it; an
independent installation can use `kwriteconfig6` as documented in README. The
runtime reads the same setting without requiring an Explorer process. No separate
Copy appearance UI or desktop-theme modification was introduced.

## Verification

Ubuntu environment: Qt 6.8.3, KDE Frameworks 6.12, Plasma packages 6.3.4, GCC 14.2.
Debian host: Qt 6.8.2, Frameworks 6.13, GCC 14.2. All GUI checks use isolated XDG
profiles and offscreen rendering; native-transfer fixtures create private D-Bus
sessions and generated temporary files.

| Check | Result |
|---|---|
| Clean Ubuntu Release build | All 110 Ninja steps pass |
| Ubuntu final CTest matrix | 23/23 suites pass, using the failed-UI-suite rerun |
| Full Ubuntu UI rerun | 172/172 cases pass |
| Initially affected UI methods | 30/30 cases pass with default fonts |
| Theme/graph checks at 2x scale | 13/13 cases pass |
| Completion checks at 1x and 2x | 6/6 cases pass at each scale |
| Debian focused UI and colors | 30/30 UI cases and color suite pass |
| Debian completion checks | 6/6 cases pass |
| Isolated staged installation | Viewer, helper, bridge and license files installed |
| Staged runtime inspection | No missing libraries or private Qt imports in those payloads |
| Source integrity in the guest | All 247 final snapshot files match |

The passing functional suites include real system-KIO copying, cancellation,
presentation recovery, capacity fallback, window preferences, automatic close,
duration, terminal outcomes, complete notification-applet loading and desktop
integration. Storage, retention and log-recovery checks also pass. The unavailable
private capture-adapter tests are not configured and are not counted as passed.

Exact scripts, source snapshots, pre-change backups, command receipts, XML
results, screenshots and the task-specific patch are retained under ignored
`qa/colors-portability-20261126-131844/`. The important receipts are `tests.log`, `retest.log`,
`colors-fixed-evidence/ctest.xml`, `rerun.xml`, `stage.json` and
`source-integrity.json`; `results.json` combines the final per-suite status.
The exact shared source/resources are tracked by the checked-in vendor manifest.

For a new standalone build, use the normal documented dependencies, including
`libkf6config-dev` on Debian/Ubuntu:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ctest --test-dir build --output-on-failure
```

Run the tests in private XDG directories as in `../qa/colors-portability-20261126-131844/tests.sh`. No
`ExperienceColors_DIR`, external Explorer build directory, `FONTCONFIG_FILE`,
`QT_FONT_DPI` or `QT_SCALE_FACTOR` setting is required for the default checks.
The explicit 2x checks are extra validation of normal scaling support.

Dark and System captures were inspected at normal scale; labels, progress and
controls remain legible. Local images: `../qa/colors-portability-20261126-131844/screenshots/copy-Dark-running.png`
and `copy-System-running.png`.

## Remaining compatibility work

This change resolves guaranteed color support and the observed font-sensitive UI
checks. It does not lower the other Qt/KF source minima, port the Debian-pinned
KIO/JobWidgets capture adapters, remove their existing private-Qt dependency,
produce public packages, or certify Fedora 41/native Wayland/X11 acceptance.
Those adapter blockers from the earlier baseline remain the next compatibility
stage. The host's installed viewer, desktop settings and active operations were
not changed; the staged install is inside the isolated Ubuntu VM. The VM is
shut down and its small task-owned overlay is retained for reuse. No staging or
commit was performed.
