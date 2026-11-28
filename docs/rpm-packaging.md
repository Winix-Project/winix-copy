# Fedora KDE package

Build one x86_64 RPM on **Fedora 41**, then install that exact file on newer
Fedora KDE releases. The shared source floor stays Qt 6.7.2 / Frameworks 6.7;
the common application is built against the original Fedora 41 Qt 6.7.2 /
Frameworks 6.7 SDK. Each capture pair is built separately against its native SDK.
A lower source minimum cannot undo a newer compiled ABI requirement.

## Build

On a disposable Fedora 41 builder with its official binary/source repositories
available:

```sh
sudo dnf install $(python3 tools/build-rpm --dependencies)
python3 tools/build-rpm --capture-bundle /path/to/merged-rpm-bundle --jobs 1
```

The builder refuses a different Fedora release so a workstation upgrade cannot
silently raise the unified package's ABI baseline. `--output-dir` and
`--work-dir` select artifact/build locations. `--resume` reuses unchanged owned
inputs; after reviewing source changes, `--resume --refresh-source` recreates
the source archive and reruns preparation/build/install/check. A refreshed
archive must never be packaged using a stale prepared source tree.

Prepare and export native capture pairs in their corresponding disposable SDKs,
then merge them with `tools/package_capture.py`. See
[prebuilt capture](prebuilt-capture-20261127.md). The oldest SDK builds the common
application; it cannot compile all newer native-library families itself.

Outputs under `dist/prebuilt/rpm/` include one binary RPM, its source RPM,
source archive, rendered spec and SHA-256 receipts. The source archive carries
the prebuilt variant inputs together with their complete authenticated native
source archives, distribution patches, capture patches and recipes. Reproduce
those inputs in the recorded native SDKs before packaging. This is the local
multi-SDK distribution workflow, not an official Fedora archive submission.
Native license notices are retained in the binary; QA disks and keys are excluded.

## Install

```sh
sudo dnf install ./winix-copy-0.1.0-0.1.beta.x86_64.rpm
```

Open **Winix Copy** and choose **Enable**. Both X11 and Wayland use the installed
Qt platform packages and the native Plasma notification applet. GNOME is outside
this integration's supported scope.

Runtime dependencies contain the application libraries and platform tools.
Compilers, CMake and Qt/KF development headers are build prerequisites only.
Variant-specific ELF requirements use conditional RPM dependencies so an inactive
newer variant does not impose newer libraries on an older system. Private capture
libraries do not provide global KDE capabilities or replace native system files.
Private Python sources have no fixed Python minor-version dependency.

The launcher selects and hashes a complete prebuilt pair, checks its native
upstream family, then probes both libraries before launching the application.
There is no source SDK, background compiler or compilation timer in the RPM.
Upgrade scripts stop and disable legacy compilation units without restarting
Plasma, viewers or native transfers. An unsupported family requires an updated
prebuilt package; native application launch and overall logs remain available,
but detailed logs are explicitly unavailable for that unsupported combination.

Removal preserves user settings, operation databases and recovery state.

## Verification

`tests/rpm_smoke.py PACKAGE PROFILE --driver NATIVE_DRIVER` checks a real X11
session, installed D-Bus activation, complete/reopened native applet, Unicode
file inventory, real HTTP progress, exact native log binding and disable behavior.
`tests/rpm_wayland.py` runs the same assertions on KWin Wayland. A virtual guest
must offer a working render device for newer KWin; Weston/Pixman is an explicit
alternative Wayland diagnostic, not evidence of a successful KWin run.

Run `rpmlint -c packaging/fedora/rpmlint.toml PACKAGE` on Fedora. Any retained
lint filters must describe the actual payload.

The [2026-11-28 Beta validation](release-validation-20261128.md) records the final
`winix-copy-0.1.0-0.1.beta.x86_64.rpm` on original and updated Fedora 41,
Fedora 42 and 43, original and updated Fedora 44, and Fedora 45. The same
exact RPM passed all ten installed groups in each of these seven states;
legacy replacement, remove/reinstall and user-data preservation passed separately.
Older RPM receipts remain historical. A changed binary or native-library family
requires its own checks; see [prebuilt validation requirements](prebuilt-capture-20261127.md#required-validation).
