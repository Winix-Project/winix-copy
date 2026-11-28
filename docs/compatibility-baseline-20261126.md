# Ubuntu 25.04 KDE package baseline for Winix Copy

> Historical baseline investigation. Its initial build failures and optional-color assumptions are preserved as dated evidence; current delivery uses [prebuilt components](prebuilt-capture-20261127.md) and the bundled color runtime.

> Follow-up: the later [common native capture baseline](capture-portability-20261126.md)
> replaces the logging dependency restrictions recorded in this historical snapshot.

Recorded: 2026-11-26 13:03, Africa/Tunis (24-hour time).

## Result and scope

The unchanged viewer, log writer/reader helper and Plasma bridge compile on Ubuntu
25.04's native Qt 6.8.3 and KDE Frameworks 6.12 packages. CTest reports
**21 passed, 1 failed, 0 skipped out of 22 configured suites**.
The ordinary installer fails before installation while configuring the separately
bundled KIO capture adapter. The separate JobWidgets binding build fails at the
same version check: both source trees require ECM >= 6.13.0, whereas the native
package is 6.12.0. Adapter compilation stops there, so further porting issues
cannot be ruled out by this initial attempt. No version guard was bypassed and no compatibility code was changed.

This is the agreed initial baseline investigation. The target remains Ubuntu
25.04 and Fedora 41 with KDE, including Fedora's original-package floor. The
Ubuntu machine is a headless Ubuntu Server cloud image with official KDE runtime
and development packages, not an interactive Kubuntu desktop acceptance test.

## Verified environment and inputs

| Component | Installed package version |
|---|---|
| Ubuntu | 25.04, amd64, Plucky |
| Qt Base | 6.8.3+dfsg-0ubuntu2 |
| Qt Declarative | 6.8.3+dfsg-0ubuntu1 |
| KIO / JobWidgets | 6.12.0-0ubuntu2 |
| ColorScheme / WindowSystem | 6.12.0-0ubuntu2 |
| GuiAddons | 6.12.0-0ubuntu1 |
| Plasma Workspace | 4:6.3.4-0ubuntu2 |
| Extra CMake Modules | 6.12.0-0ubuntu1 |

The full package inventory and installed/candidate origins are retained in
`../qa/ubuntu2504-baseline-20261126-124030/evidence/packages.txt` and `policy.txt`. Only official Ubuntu repositories
were used for installed packages. The first build omits the optional Experience
Colors SDK and exercises the system-color fallback. A separate SDK control is
described below.

The retained official [Ubuntu cloud image](https://cloud-images.ubuntu.com/releases/plucky/release/)
was verified against its recorded SHA-256 before use:
`534cbf0c44e86862535502f853829cefb771d19991892a31d14827d985829612`. A task-owned QCOW2 overlay, 3 GiB RAM, two virtual CPUs
and a localhost-only SSH forwarding port isolated the run. The backing image and
existing libvirt domains were not modified. The VM is shut down after evidence
collection; its overlay remains in the ignored QA directory for the next stage.

The exact source snapshot contains 237 files with per-file hashes in
`../qa/ubuntu2504-baseline-20261126-124030/baseline.json`. Its archive SHA-256 is
`3f816ef076d02205116fe7a538ba47963e06e769c32a2e08284ca7a3c97a722f`. The guest integrity check verifies all
snapshot files are unchanged. Existing verified upstream/Debian source archives
were copied as cache inputs for the two original adapter builders; their
checksums and filenames are retained in `adapter-inputs.json`.

## Reproduction and results

Create a fresh Ubuntu 25.04 VM from the verified image; install the explicit
package list in `../qa/ubuntu2504-baseline-20261126-124030/setup.sh`. Restore the source snapshot and the four
checksum-pinned adapter inputs. The exact VM invocation and seed are local QA
artifacts; do not publish its SSH key.

Build without the unavailable optional capture libraries:

```sh
cmake -S . -B build-baseline -G Ninja -DCMAKE_BUILD_TYPE=Release   -DCMAKE_INSTALL_PREFIX="$HOME/winixcopy-stage"   -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build-baseline --parallel 2
```

Configuration and all 100 build steps pass. No host libraries, SDK prefix or
prebuilt host executables enter the VM. The normal full-install attempt is:

```sh
WINIXCOPY_PREFIX="$HOME/winixcopy-install-baseline" ./install.sh
python3 tools/build-job-binding
```

Both attempts fail with the recorded ECM 6.13.0 versus 6.12.0 mismatch. The
installer never reaches its viewer build/install or notification overlay step.
See `../qa/ubuntu2504-baseline-20261126-124030/installer.log` and `binding.log` for exact output.

The test invocation is in `../qa/ubuntu2504-baseline-20261126-124030/tests.sh`; it uses fresh XDG directories,
`QT_QPA_PLATFORM=offscreen`, `QT_QUICK_BACKEND=software` and each native fixture's
private D-Bus session. Results and case details are in `evidence/ctest.xml`,
`tests.log` and the collected `guest-tests/` artifacts.

| CTest suite | Result | Seconds |
|---|---|---|
| configuration-snapshots | passed | 2.02 |
| log-protocol-bounds | passed | 0.05 |
| log-settings-and-retention | passed | 19.06 |
| file-log-reader-isolation | passed | 8.11 |
| file-log-locking | passed | 1.32 |
| file-log | passed | 14.74 |
| log-recovery-faults | passed | 46.78 |
| log-recovery-lifecycle | passed | 7.48 |
| result-log-architecture | passed | 19.65 |
| ui-regressions | failed | 218.13 |
| transfer-estimates | passed | 0.02 |
| graph-motion | passed | 0.01 |
| integration | passed | 33.57 |
| cancellation | passed | 5.43 |
| native-presentation-recovery | passed | 30.69 |
| native-capacity-fallback | passed | 4.38 |
| window-preferences | passed | 6.6 |
| automatic-close | passed | 19.22 |
| native-duration | passed | 14.13 |
| native-terminal-results | passed | 27.1 |
| plasma-applet | passed | 2.8 |
| desktop-integration | passed | 3.38 |

The successful native-operation suites, if listed as passed above, exercise real
system KIO transfers through the unchanged progress bridge. The unavailable
capture-adapter suites are not configured in this build. Passing SQLite/log unit
checks does not establish complete native per-file capture support on Ubuntu.

Runtime inspection resolves all shared libraries for the viewer, helper and QML
bridge. These three freshly built files import no Qt private API and generate no
`qt6-base-private-abi` dependency. The combined ordinary dependency calculation
contains Qt Core/Gui >= 6.8.2; using Qt 6.8.3 to build does not mechanically make
6.8.3 the generated floor. Actual symbol dependencies and package metadata decide
that floor. See `../qa/ubuntu2504-baseline-20261126-124030/inspect.log` and `runtime-inspection.json`.

## Color SDK control and the initial UI failure

The initial UI suite reports 152 passing and 20 failing QtTest cases, while the
other 21 CTest suites pass. The failures concern expected dark tokens, pixel
colors or rendered text. In `tests/ui.cpp::setTestTheme()`, the no-SDK branch is
explicitly a no-op, but these cases still assert SDK dark-mode colors. This is
an optional-build/test contract issue exposed by the clean standalone build.

To isolate it, the existing color SDK source was copied without edits into the
same Ubuntu guest, built against its native Qt/KF packages, and installed under
an isolated prefix. Only the small SDK component was built, not Explorer. Source
hashes are in `../qa/ubuntu2504-baseline-20261126-124030/colors-sdk-source.json`. The generated CMake driver lives
only in the task VM; Copy source remains byte-identical. `sdk.sh` configures a
separate `build-colors` tree so the original baseline results remain intact.

The seven affected UI test methods (including all their data rows) were rerun:
**21/30 QtTest cases passed**.
The dedicated `interface-colors` CTest control reports
**1/1 suites passed**.
Exact commands and results are in `sdk-tests.sh`, `sdk-tests.log`,
`evidence/sdk-ui.xml` and `evidence/sdk-colors.xml`. Nine SDK UI cases still fail the pixel assertions: eight live-theme text checks
and one graph-header color check. A separate `QT_SCALE_FACTOR=2` control makes all
ten live-theme rows pass while the graph-header assertion still fails. Adding a
private Fontconfig configuration with grayscale antialiasing makes the remaining
control pass: **13/13 QtTest cases**, without source changes. The
Fontconfig file is scoped to this test invocation; no guest or host system font
setting was edited. This isolates sensitivity to text rasterization, DPI and
subpixel color sampling. It does not silently turn the default baseline green.

The Dark and System captures in `visual-control/` were inspected: window content,
labels and progress controls are legible in both. These controls identify
build/test environment assumptions requiring a reproducible CI profile; they do
not certify a full native desktop session or every font/DPI combination.

The full 22-suite baseline was not rerun with the SDK; these are targeted controls of the newly observed UI
failures, not a replacement of the original 21/22 receipt.

Make the color SDK choice explicit when packaging/testing the intended Winix
appearance. The fallback system-color build must have tests matched to its
supported mode. No Qt/KF source compatibility fix is indicated by the color
control when those affected cases pass with the SDK present.

## Confirmed compatibility work

1. `tools/build-log-capture` and `tools/build-job-binding` select Debian 6.13
   sources/patches. Adapt the capture hooks to the target distribution sources and
   patches, starting with Ubuntu KIO/JobWidgets 6.12. Replacing a minimum-version
   string in these private source trees alone is not an ABI compatibility fix.
2. `install.sh` names both output libraries with `.so.6.13.0`; derive the paths
   from the selected, verified adapter build instead.
3. `tools/winixcopy-run` explicitly accepts only Debian KIO 6.13.0-6 and
   JobWidgets 6.13.0-1. Introduce verified target combinations and appropriate
   package detection rather than accepting arbitrary newer private ABIs.
4. The current bundled JobWidgets X11 path uses `Qt6::GuiPrivate` and
   `QX11Info::appUserTime()`. Its installed Debian ELF imports
   `Qt_6_PRIVATE_API`, which previously generated
   `qt6-base-private-abi (= 6.8.2)`. That cause remains unmodified by this baseline;
   remove it while preserving X11 behavior before claiming the exclusive Qt
   requirement is gone.
5. Keep Fedora 41's original Qt 6.7.2 / Frameworks 6.7.0 / Plasma 6.2.1.1 as the
   next older build/test target. The three top-level KF minimums are currently
   6.9; the optional native audit driver requires CoreAddons 6.13. Lower those
   only after checking the interfaces against the Fedora baseline. Ubuntu alone
   cannot certify the older floor.

The bounded next step is the native Ubuntu capture/binding adaptation, followed
by its native per-file outcome tests and an early Fedora build. No new copy
engine or broad UI rewrite is established as necessary by this investigation.

## Limits and preserved state

No full Ubuntu capture/install compatibility, native Wayland/X11 acceptance,
Fedora runtime support or public release package is certified here. No host
application binary, desktop configuration, running copy or Plasma service was
changed. Changes in the repository are this report and the English development
log; scripts, logs, image overlay and receipts stay under ignored `qa/`.
No staging or commit was performed.
