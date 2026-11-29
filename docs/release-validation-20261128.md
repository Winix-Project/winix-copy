# Winix Copy 0.1.0 Beta — installed-package validation

Recorded: 2026-11-28, Africa/Tunis. The release task completed these checks locally; the source/documentation review subsequently verified the installer bytes and existing receipts. No remote publication or hosted CI result is claimed.

## Exact accepted installers

GitHub download filename: `winix-copy_0.1.0.beta_amd64.deb`. The local validation artifact was named `winix-copy_0.1.0~beta_amd64.deb`; the public attachment has identical bytes and SHA-256. Its internal Debian package version remains `0.1.0~beta`.

| Package | Bytes | SHA-256 |
| --- | ---: | --- |
| `winix-copy_0.1.0.beta_amd64.deb` | 2983144 | `f7ae4a53e367cfdc8fb9842fa8c00dba23cec655c048501983c33e1db365d1bf` |
| `winix-copy-0.1.0-0.1.beta.x86_64.rpm` | 3737100 | `d16b872e38ded399fabcb9750cd5e1f617fffc360b48fe6625d41da9d6c96762` |

The product display version is **0.1.0 Beta**; the public package and command are **winix-copy**. Installed metadata matches the current AppStream descriptions, JokanderX identity, contact and project URLs. Private settings, log-storage and D-Bus identities remain unchanged.

## Installed matrix

The same DEB passed all five DEB states below. The same RPM passed all seven RPM states. Each state passed all ten installed groups: **120 effective groups** in total. These are exercised KDE/Plasma library states on amd64/x86_64.

| System state | Package | Selected native pair | Passed groups |
| --- | --- | --- | ---: |
| Ubuntu 25.04 | DEB | `ubuntu2504` | 10 |
| Debian 13 | DEB | `debian13` | 10 |
| Ubuntu 25.10 | DEB | `ubuntu2510` | 10 |
| Ubuntu 26.04 | DEB | `ubuntu2604` | 10 |
| Ubuntu 26.10 | DEB | `ubuntu2610` | 10 |
| Fedora 41, original libraries | RPM | `fedora41-original` | 10 |
| Fedora 41, updated libraries | RPM | `fedora41` | 10 |
| Fedora 42 | RPM | `fedora42` | 10 |
| Fedora 43 | RPM | `fedora43` | 10 |
| Fedora 44, original libraries | RPM | `fedora44-original` | 10 |
| Fedora 44, updated libraries | RPM | `fedora44` | 10 |
| Fedora 45 | RPM | `fedora45` | 10 |

The ten groups cover:

1. Compiler-free prebuilt selection, installed payload and complete Unicode file capture.
2. X11 desktop action, D-Bus activation, complete Plasma applet, real copy and HTTP progress.
3. The installed integration under private native KWin Wayland.
4. Native operations, controls, errors and conflicts.
5. Logging edge cases and committed observations.
6. Reader/writer and logging-failure isolation.
7. Native X11 startup timestamps.
8. Exact terminal operation results.
9. Native operation publishers, including actual Ark operations and log association.
10. Window-close cancellation behavior.

Both packages include maintainer-built native KIOCore/JobWidgets pairs. Runtime roots require no compiler, native development SDK, source acquisition or compilation timer. Selection verifies family, payload hashes and dynamic loading; unsupported families need a tested package update.

## Legacy transition and lifecycle

Both formats passed replacement of an actual archived legacy package, takeover by the public command, retirement of the old compilation service/timer/SDK, removal and direct reinstall. A real native HTTP transfer continued during replacement, finished with exact bytes and produced a committed detailed file log. User preferences and saved-log canaries survived. Debian purge also preserved user data.

The legacy compilation command was replaced with `sleep` only inside the disposable lifecycle fixture. The RPM fixture verified the installed legacy payload header to prevent a same-version candidate from being mistaken for the old package.

## Corrections and evidence

Earlier candidates exposed stale desktop/D-Bus executable names and a settings-write reply deadline that was too short on busy storage. The accepted packages contain corrected launch routes and a bounded 30-second deadline for preference writes; read/status/control calls retain 2.5 seconds. A delayed-reply regression exercises the preference-write behavior. Earlier failed receipts retain their actual hashes.

Final format lint reported zero errors, with documented conventional/legacy-timer warnings. Corresponding project/native source, build recipes, notices and exact-hash receipts accompany the local installers. The source review checked the existing installed and lifecycle receipts against the two binary hashes above; it did not rerun those native tests.

Raw receipts remain in the private release QA workspace: `copy-installed-deb-matrix.json`, `copy-installed-rpm-matrix.json`, the per-target `audit-release-beta/results.json` files and both lifecycle `results.json` files. No private profiles, operation databases or raw desktop captures are included in this summary.

## Scope and remaining work

This validates the recorded installer bytes and native states. It does not certify every desktop, GPU, future native-library family, live SMB/SFTP setup or GNOME integration. Real-data throughput and per-file logging overhead remain unmeasured by this work; functional copies do not establish a speedup or fixed overhead percentage.

Interrupted-transfer resumption and file-content verification remain planned for [0.2.0](../TODO-v0.2.0.md). Receipt checksums and test-fixture content comparisons do not implement those product features.

The [2026-11-27 report](prebuilt-validation-20261127.md) remains historical. See [testing](testing.md), [prebuilt delivery](prebuilt-capture-20261127.md) and the [development log](development-log.md) for current behavior and dated implementation history. Later documentation-only changes do not change or recertify the installers above.
