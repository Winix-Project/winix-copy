# Prebuilt native capture distribution

Authorized on 2026-11-27 (Africa/Tunis). This document defines the distribution
contract. Exact supported targets, tested artifacts and coverage are owned by
the accompanying validation receipts; build success alone is not certification.

## Runtime contract

The binary DEB and RPM contain complete, maintainer-built KIOCore/JobWidgets
pairs. A catalog declares each pair's native source provenance, supported
upstream family and payload SHA-256 values. The launcher selects a complete
installed pair, verifies both files and checks dynamic loading in a separate
public-Qt helper. It never downloads sources, starts a compiler, selects an old
user-cache build or installs a compilation service/timer.

A packaging/security revision alone does not trigger compilation. An upstream
family requires a catalog entry; unsupported or damaged components produce an
explicit unavailable state. Applications still open with system libraries,
and operation-level records are clearly identified rather than described as
complete per-file histories. The required supported-target tests must prove
complete detailed capture, not merely successful startup with that fallback.

The logging events, durable outbox, SQLite writer/recovery, controls and native
transfer engine remain the existing implementation. No native system library
is overwritten. Components are selected together before the publisher starts.

## Maintainer builds

Build native pairs in the target distribution SDKs with `tools/build-log-capture`
and `tools/build-job-binding`. Export them using `tools/package_capture.py export`.
Exports retain native source archives, copyright/license records, source
identities, the shared capture implementation digest and native ELF requirements.
Merge exports for one packaging backend using `tools/package_capture.py merge`.

In each native SDK, after installing the native build prerequisites:

```sh
python3 tools/build-log-capture --build-root build-native/kio --jobs 2
python3 tools/build-job-binding --build-root build-native/jobwidgets --jobs 2
python3 tools/package_capture.py export --id SDK_NAME \
  --kio "$(python3 tools/build-log-capture --build-root build-native/kio --print-library)" \
  --jobwidgets "$(python3 tools/build-job-binding --build-root build-native/jobwidgets --print-library)" \
  --output /path/to/SDK_EXPORT
```

Use a lowercase identifier for `SDK_NAME`. Transfer the complete exports to the
packaging SDK and merge them into a new output directory:

```sh
python3 tools/package_capture.py merge --output /path/to/MERGED_BUNDLE \
  /path/to/FIRST_EXPORT /path/to/SECOND_EXPORT
```

Use `tools/build-deb --capture-bundle PATH` on the Ubuntu baseline, and
`tools/build-rpm --capture-bundle PATH` on Fedora 41. One package contains the
variants. Packaging checks the actual common Qt/KF SDK branches (Ubuntu 25.04:
Qt 6.8 / KF 6.12; original Fedora 41: Qt 6.7 / KF 6.7), not only the distribution
label. An updated builder must not silently raise the common client's ABI.
Inactive ELF variants do not impose their newer dependencies on older
systems: their actual requirements are guarded by the matching native family.
RPM variants sharing one family have alternative dependency sets, so a newer
SDK's requirements do not become mandatory merely because its component is
included. Exact native provenance is preferred; after a packaging revision,
the corresponding Fedora release's component is tried before other compatible
components. Each complete pair still passes the loader probe.
The common viewer/writer/helper dependencies remain generated normally. Final
package stripping is followed by catalog rehashing.

Corresponding source bundles retain the project source and all native inputs.
They include the exported maintainer-built component inputs used by packaging;
rebuilding those components uses their native SDKs, rather than expecting an
old baseline SDK to compile newer KDE sources. Build commands, image identities,
package inventories and artifact hashes must accompany the validation receipts.

The 2026-11-27 engineering candidate retained its old identity while publication
metadata was deferred. The first public release is **Winix Copy 0.1.0 Beta**,
package and public command **winix-copy**, maintained by **JokanderX**
(`abrt2551@gmail.com`). DEB encodes this as `0.1.0~beta`; RPM uses
`0.1.0-0.1.beta`. Normal package replacement handles the former `winixcopy`
package name while retaining private user configuration and log storage.

## Current validation

The [2026-11-28 Beta receipt](release-validation-20261128.md) records accepted
public-name installer hashes, twelve installed system states and legacy lifecycle
checks. The [2026-11-27 receipt](prebuilt-validation-20261127.md) retains the
older engineering package identities and results.

## Required validation

The following is a minimum acceptance gate for future builds; the current
receipt above records broader completed coverage.

The exact same DEB must pass Debian 13, Ubuntu 25.04 and Ubuntu 26.10. The exact
same RPM must pass Fedora 41 and Fedora 44. Test clean runtime roots without C/C++
compilers, CMake, native development packages, a source SDK or compilation timer.
Verify the selected pair, complete file inventories/outcomes, native errors and
controls, X11/Wayland integration, upgrade/reinstall/remove and user-data retention.
Record actual coverage and limitations. New upstream families are delivered by
normal Winix package updates built and tested by the maintainer.
