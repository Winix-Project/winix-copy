# Testing and validation

Use isolated settings, generated fixtures and private D-Bus/display sessions. Source checks, application tests and installed-package validation establish different scopes.

## Source publication

```sh
python3 -B tools/check-public-source.py --json qa/public-review/source-check.json
python3 -B -m unittest discover -s tests -p 'test_publication.py' -v
```

The checker inventories current files, including new public files, while rejecting private files even when force-added. It checks common credential patterns, workstation paths, approved binary inputs, screenshot metadata/digests, SVG content and local Markdown targets. It is not a full security audit.

## Application and native integration

After a test-enabled build:

```sh
ctest --test-dir build --output-on-failure
```

CMake registers the suites whose prerequisites are available. Inspect the configured list and report missing/omitted native capture suites. The native tests need matching adapters; display and Plasma fixtures need their normal services. Existing tests use private buses and temporary configuration where documented.

Targeted examples include `configuration-snapshots`, `transfer-estimates`, `graph-motion`, `file-log-reader-isolation`, `log-recovery-faults`, `window-preferences` and `desktop-integration`. Logs under `qa/` and build test outputs stay local.

Live smoke, large-file copies, screenshots and throughput benchmarks are explicit opt-in work. Do not run a real-data copy benchmark merely to verify a documentation change.

## Local repository preparation

The [2026-11-28 source review](validation/2026-11-28-source-review.json) records documentation, public-file selection, image/metadata checks and portable benchmark planning. It is not a package certification or a new real-data performance result.

## Current Beta packages

The [2026-11-28 installed-package receipt](release-validation-20261128.md) identifies the exact **winix-copy 0.1.0 Beta** DEB and RPM by SHA-256. The same DEB passed Debian 13 and Ubuntu 25.04, 25.10, 26.04 and 26.10. The same RPM passed original and updated Fedora 41, Fedora 42 and 43, original and updated Fedora 44, and Fedora 45.

Each of these twelve system states passed ten installed groups, including X11, KWin Wayland, native file results, error/control paths, logging isolation and window closure. Both legacy-package lifecycle cases also passed. These recorded local results belong to those exact installer bytes; a later binary or native-library family needs its own acceptance. No hosted CI or remote publication is implied.

## Historical receipts

Current binary delivery uses [prebuilt native components](prebuilt-capture-20261127.md). The [2026-11-27 receipt](prebuilt-validation-20261127.md) describes older `winixcopy` packages and their original matrix. Their bytes, hashes and observed results remain historical evidence; the new public Beta has the separate receipt above.

Earlier [DEB](deb-package-validation-20261127.md), [RPM](rpm-package-validation-20261127.md), [baseline](compatibility-baseline-20261126.md), color and automatic-capture reports describe their dated designs. Later corrections supersede earlier blockers where explicitly recorded.

## Release and performance verification

Verify the exact final file on each claimed native/library target: installed launchers and desktop actions, prebuilt selection, complete file outcomes, controls/errors/cancellation, X11/Wayland presentation and lifecycle preservation. Retain failures and permitted skips.

Use the [real-data logging benchmark matrix](speed-benchmarks.md) for throughput claims. The next performance pass must measure per-file logging overhead with logging both enabled and disabled, including many-file workloads. No universal overhead percentage or transfer-speed improvement is established by functional fixtures.

The source-review receipt and installed-package receipt cover separate work; repository documentation updates do not change or recertify a built installer.
