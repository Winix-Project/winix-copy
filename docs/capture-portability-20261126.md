# Native logging adapter portability — 2026-11-26

> Historical portability snapshot. Current binary delivery follows [prebuilt native capture](prebuilt-capture-20261127.md); later automatic-renewal and prebuilt results supersede the earlier installation behavior.

> Follow-up: [automatic maintenance](automatic-capture-maintenance-20261126.md)
> replaces the manual-rebuild and launcher-refusal behavior described in this snapshot.

The common source baseline is defined once in
`cmake/WinixCopyDependencies.cmake`: **Qt 6.7.2 and KDE Frameworks 6.7.0**.
The distribution targets are **Ubuntu 25.04+ KDE and Fedora 41+ KDE**.
Native distribution packages remain the dependencies; no Debian release is
required and no bundled adapter directly uses Qt private ABI.

## Native test environments

| Component | Ubuntu 25.04 KDE packages | Fedora 41 KDE original release packages |
| --- | --- | --- |
| Qt base | 6.8.3+dfsg-0ubuntu2 | 6.7.2-7.fc41 |
| KIO | 6.12.0-0ubuntu2 | 6.7.0-1.fc41 |
| KJobWidgets | 6.12.0-0ubuntu2 | 6.7.0-1.fc41 |
| Plasma workspace | 4:6.3.4-0ubuntu2 | 6.2.1.1-1.fc41 |

These are two isolated cloud-image guests with native KDE development/runtime
packages. Tests use private D-Bus sessions, the real notification applet and
an isolated X11 server. They are not manual full-login Wayland desktop tests.
The user's host packages, resident viewer and existing VMs were not modified.

## Changes

- Both source builders use `tools/capture_build.py` and the same patches.
  APT resolves the installed source package/version and authenticates its
  source archives through repository metadata. `dpkg-source` applies its native
  distribution patches. RPM resolves the installed SRPM, downloads through
  DNF5, verifies its signature and runs the native `%prep` in an owned tree.
- KIO worker installation paths come from the installed package files. The
  resulting libexec directory is passed through KDE's CMake configuration;
  there is no Ubuntu/Fedora path or package-version catalogue.
- KJobWidgets uses public `KUserTimestamp::userTimestamp()` in place of
  `QX11Info::appUserTime()`. Older source header-availability guards also check
  the public header. Native X11 timestamp semantics remain enabled.
- Installer artifacts and manifests use their actual built SONAME paths.
  CMake resolves library symlinks before installation, so installed adapters
  do not point to absent versioned build files. Both `lib` and `lib64` prefixes
  are exercised by installed-launcher tests.
- `winixcopy-run` checks source identities from the build manifests instead of
  requiring Debian KIO 6.13.0-6 / KJobWidgets 6.13.0-1. It refuses a stale
  instrumented binary after the corresponding native source package changes.
- Plasma delegates retain the underlying native job identity. Reconstructing
  a proxy delegate for a still-running job no longer sends a false removal
  that discarded its exact source-side log binding. The native binding test
  explicitly destroys/recreates delegates during a real 12,000-file copy.
- Older `kwriteconfig6` releases without `--notify` use the existing public
  KConfig D-Bus change signal, preserving live per-application badge preferences.
  This capability fallback uses `python3-dbus`, with no release whitelist.
- Test D-Bus clients and KWin reconfiguration resolve Qt 6 executable naming
  conventions (`qdbus6`, `qdbus-qt6` and Qt's native tool directories).

## Compatibility boundary

This is one source baseline and one adapter implementation, with a native build
for each target environment. It is not one universal Linux capture binary.
KIO instrumentation touches private implementation classes; rebuild/reinstall
both adapters after a native KIO/KJobWidgets source-package update. The build
scripts select that source automatically, without a fixed release whitelist.
New upstream layouts fail closed if their hooks cannot be matched exactly;
future distributions are not claimed to have been tested in advance.

The viewer, colors, outbox/recovery, writer, export, copy engine and database
schema are not replaced by this portability work. Dark/System appearance and
all source-side log events remain in place. Existing user operations were not
restarted.

## Validation and evidence

Validation receipts and full command output are under
`qa/capture-portability-20261126-175451/{ubuntu,fedora}`. Native source
manifests are installed next to the two capture libraries. The isolated image
commands, source preparation output, initial failures and corrected runs are
retained there for review.

| Result | Ubuntu 25.04 KDE | Fedora 41 KDE |
| --- | --- | --- |
| First full CTest run | 32/33 passed | 26/33 passed |
| Final distinct suite coverage after targeted fixes/reruns | **33/33 passed, 0 skipped** | **33/33 passed, 0 skipped** |
| Installed launcher + installed writer + stale-manifest guard | Passed | Passed |
| Real 12,000-file copy, exact binding, reconstructed live delegates | 0 missing, 0 duplicates | 0 missing, 0 duplicates |
| Native X11 user timestamp | Passed | Passed |
| Real KConfigWatcher receives live badge changes | Passed | Passed |
| Direct `Qt_6_PRIVATE_API` imports in either bundled adapter | None | None |
| Unresolved installed binary/adapter dependencies | None | None |

The final coverage combines the full run with focused reruns of affected suites;
it does not describe a second full-suite run. `results.json` maps each of the 33
suite names to its successful final log. Storage, outbox recovery, UI, colors and generic integration/cancellation
suites passed in both first full runs.

Ubuntu's initial exact-binding failure was traced to a live delegate's removal
notification discarding its native log identity. The corrected QML retains the
actual underlying job and is tested with forced delegate reconstruction.
Fedora additionally exposed an older private-header availability guard that
silently disabled X11 timestamps, a native KIO libexec layout difference, and
`kwriteconfig6` lacking `--notify`. These use shared capability/native-package
handling, without distribution-version branches.

Fedora Plasma 6.2's Theme constructor crashes without an XCB connection when
run with Qt's `offscreen` plugin. The full applet smoke test now uses a real
isolated Xvfb server on both distributions; no upstream Plasma library was
patched. A native KConfigWatcher test verifies notification delivery, rather
than checking only the saved preference file.

The legacy configuration notification encoding follows the native
[KConfig 6.7 watcher implementation](https://raw.githubusercontent.com/KDE/kconfig/v6.7.0/src/core/kconfigwatcher.cpp).

Both owned test guests were shut down normally. Fedora image storage is retained
under `$QA_STORAGE/myLinux/WinixCopy-qa/capture-portability-20261126-175451`;
the corresponding QA command/metadata records that location.
