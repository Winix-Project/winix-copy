# Ubuntu DEB validation — 2026-11-27

> Historical on-device-build candidate. The later [prebuilt validation](prebuilt-validation-20261127.md) supersedes its distribution design; its exact artifact hashes remain historical evidence.

## Unified beta2: Ubuntu 26.04 and 26.10 KDE

Artifact: `dist/winixcopy_0.1.0~beta2_amd64.deb` (1,148,654 bytes, amd64).
SHA-256: `f114c420d7c988abb9acf07a67ce50c5d484c294a78a7e800cae59340c53c426`.
The same binary file is used on both systems, built on the Ubuntu 25.04 ABI
baseline. The Qt 6.7.2 / KF 6.7 common source floor is unchanged. This run focuses
on 26.04 onward; the earlier full 25.04 regression is not repeated.

| Actual installed environment | Qt | KIO / JobWidgets | Plasma workspace |
| --- | --- | --- | --- |
| Ubuntu 26.04.1 LTS | 6.10.2+dfsg-7 | 6.24.0-0ubuntu1 | 4:6.6.7-0ubuntu0.1 |
| Ubuntu 26.10 | 6.11.2+dfsg-4ubuntu2 | 6.29.0-0ubuntu2 | 4:6.7.5-0ubuntu1 |

Both are owned disposable clones with their own writable disks. KDE runtime
packages are installed from the distribution repositories. Host programs and
live user transfers are untouched. Qt/KDE version values come from the guest's
package database, rather than a projected release matrix.

**Corrections:** preserve native directory-creation return types and newer
DeleteJob notifications; bind logs across both native tracker implementations.
Read embedded notification QML through a small private public-Qt-Core helper.
Retain the native applet ID saved in panels, native C++ QML types and KDE's
translation catalog while loading the modified local presentation. Generator
hashes refresh older Winix Copy overlays on explicit re-enable. Declare
`qt6-wayland` and serialize background adapter compilation after two concurrent
compilers exhausted the 1.5-GB test guest's memory.

Both adapter pairs build from matching authenticated distribution sources,
pass the real copy/log probe, and activate as ordinary user cache generations.
This completes **before** test-only KIO/JobWidgets headers and Ark are added.
The final package verifies against its declared file checksums and selects the
same native generations. No development installation beyond package dependencies
is needed by renewal. Exact native identities remain an internal adapter
validation requirement; they are not runtime dependency equality pins.

| Validation on each modern target | Result |
| --- | --- |
| Final installed package: complete applet, actual /usr/bin D-Bus activation, native saved ID and applet restart | Pass |
| X11: real 37-file Unicode copy, exact unique inventory, HTTP window and exact source log binding | Pass |
| Native KWin Wayland: same installed checks, content hashes and SQLite integrity | Pass |
| Copy/move/cross-filesystem move, rename, batch rename, trash/restore, delete, HTTP upload/download | 14 cases pass |
| Cancellation, conflict outcomes, permission/missing-source errors and persistent storage-full recovery | 9 cases pass |
| SQL worker crash/truncation, missing helper, strict stop and isolated-profile recovery | 8 cases pass |
| Exact KDE terminal results and cancellation/removal races | 49 cases pass |
| Close/cancel, pause, hidden/paused CPU, Ark compression and extraction | 8 cases pass |
| Preferences and logical SQLite records across upgrade, removal, purge and direct reinstall | Pass |
| Native package consistency and automatic user timer lifecycle | Pass |
| Lintian | No unoverridden errors/warnings; documented local-contact overrides only |

The older loose Ubuntu 25.04 applet also passes its focused complete-applet
regression with the final integration generator. Both adapter patches prepare
successfully on all six component/version combinations: KIO and JobWidgets
6.12, 6.24 and 6.29. Source/runtime Fedora 41 evidence remains the earlier 34/34
result; this work produces an Ubuntu DEB, not a Fedora RPM.

Test-host corrections keep trash fixtures on the home filesystem, use short
runtime socket paths, publish native HTTP progress with an explicit desktop
identity, and pass the Wayland display to private D-Bus activation. KConfig is
allowed to flush on its native schedule. These do not relax the file counts,
integrity checks, hashes or exact log-binding assertions. One initial 26.04
worker-crash recovery check exceeded its 15-second test deadline; two unchanged
reruns passed all eight cases, including crash recovery in under five seconds.
That initial timeout is retained in the evidence; its exact cause was not proven.

The minimal guests omit optional Plasma audio/screencast components, so their
native applet/compositor logs include optional-module warnings. The actual
Winix Copy integration, native operations and both display checks pass.

Evidence: `qa/ubuntu-modern-20261127-121154/`, especially each target's
`final-evidence/` and final phase receipts. The package supports the verified
Ubuntu KDE environments above; unreleased future Qt/Plasma layouts are not
claimed to have been tested. During native adapter renewal, the existing
operation-level/detailed-log boundary described in `deb-packaging.md` applies.

## Earlier beta1: Ubuntu 25.04 clean package validation

Artifact: `dist/winixcopy_0.1.0~beta1_amd64.deb` (1,143,536 bytes, amd64).

SHA-256: `eaa74b0f8854232c4543c2716b4920c23b269bfe26f5c10c3fc5c7377012d82c`.

The package was built on native Ubuntu 25.04 and tested using a separate clean
Ubuntu 25.04 cloud image with KDE runtime components installed through APT.
Before installation the guest had no Plasma workspace, Qt development packages,
KIOCore or build-essential. Xvfb was added separately as a test host after the
application dependency closure had resolved. The host installation/session was
not replaced, and no user's live file operations were restarted.

## Results

| Check | Result |
| --- | --- |
| Clean APT dependency resolution and installation | Pass |
| Packaged desktop action and `/usr/bin` D-Bus activation | Pass |
| Complete native notification applet loads packaged bridge | Pass |
| 37 Unicode files, 37 unique file records, 38 total inventory entries | Pass |
| Real HTTP transfer opens progress and binds the exact native log | Pass |
| SQLite integrity and transferred content hashes | Pass |
| Upgrade preserves preferences and complete database records | Pass |
| User maintenance timer starts automatically on upgrade/direct install | Pass |
| Missing-adapter recovery using declared development dependencies | Pass |
| Renewed pair passes real native copy/log probe and launcher selection | Pass |
| Repository configuration unchanged during adapter renewal | Pass |
| Remove/purge preserve user preferences and logs, stop maintenance | Pass |
| Final beta directly reinstalls after purge and purges cleanly | Pass |
| No equality version pins, invalid runtime library paths or direct private Qt ABI imports | Pass |
| Lintian | No unoverridden errors/warnings; two local-contact overrides |

This is the first `.deb`; no historical released package exists. The upgrade
fixture `0.1.0~beta0qa1` used the initial package's identical runtime payload with
an earlier package version, then upgraded through APT to the final beta. This
checks package lifecycle/preservation, without claiming migration coverage from
a previously published release.

The bare guest downloaded about 410 MB and installed about 1.5 GB of KDE,
development and runtime packages. Existing KDE installations already contain
many of these. Native adapter renewal took 254 seconds in the owned 2-vCPU,
2-GB-RAM guest. It ran as the user, with no additional development installation
beyond package dependencies. Both old and new adapters were restored/verified
before final removal. During preparation, applications keep opening with native
libraries and overall records; newly opened applications regain detailed logs
after preparation completes.

A source-only smoke-test permission correction was incorporated into the
corresponding source archive. The rebuilt binary `.deb` stayed byte-identical
to the tested artifact. Matching source archives/descriptors, our modifications,
licenses, build metadata and SHA-256 receipts are included in `dist/`.

Evidence and phase receipts: `qa/deb-package-20261127-111058/`.
The earlier source/runtime regression coverage remains 34/34 on Ubuntu 25.04
and 34/34 on updated Fedora 41; this package validation is a separate set of
installed-application and lifecycle checks. The package has not been submitted
to a public package archive.
