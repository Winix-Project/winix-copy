# Winix Copy: precompiled components validation

> Historical receipt: the files below retain the old winixcopy package identities. Current first-public metadata is 0.1.0 Beta / winix-copy; new artifacts have their own [2026-11-28 Beta receipt](release-validation-20261128.md). See [current testing](testing.md).

Accepted 2026-11-27 23:30:56 Africa/Tunis. Architecture: amd64 / x86_64.

One identical DEB and one identical RPM passed every recorded target for their
backend. Each package includes its complete native logging pairs and selects
an intact compatible pair automatically. Runtime roots had no compiler, CMake,
make, ninja or native source SDK. Package ownership and payload identity were
verified against the candidate file, including explicit same-version reinstalls.

## Accepted files

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| winixcopy_0.1.0~beta2_amd64.deb | 2991108 | c096d37194570e105565b24c165f51a2ff4eb70410f2c37f91dd10f19c07579b |
| winixcopy-0.1.0-0.2.beta2.x86_64.rpm | 3582208 | d1492b619ad833227ab26ee76694e61ee049bc1142b3557d26b5f58fb9f37331 |

The DEB contains five native pairs; the RPM contains six. Complete corresponding
project/native source archives, the source RPM, recipes and build receipts are
included beside the binaries. Native archive checks cover 32 DEB inputs and
12 RPM inputs. Final installed hashes were checked after stripping. The 22
private native ELF libraries have RELRO and no direct Qt private ABI imports;
their existing partial RELRO does not constitute a new security audit.

## Installed target matrix

| Actual system state | Package | Installed Qt package | KIO / JobWidgets family | Groups |
| --- | --- | --- | --- | --- |
| Ubuntu 25.04 | DEB | 6.8.3+dfsg-0ubuntu2 | 6.12.0 | 10/10 |
| Debian 13 | DEB | 6.8.2+dfsg-9+deb13u2 | 6.13.0 | 10/10 |
| Ubuntu 26.10 | DEB | 6.11.2+dfsg-4ubuntu2 | 6.29.0 | 10/10 |
| Ubuntu 25.10 | DEB | 6.9.2+dfsg-1ubuntu1 | 6.17.0 | 10/10 |
| Ubuntu 26.04 | DEB | 6.10.2+dfsg-7 | 6.24.0 | 10/10 |
| Fedora 41, original libraries | RPM | 6.7.2-7.fc41 | 6.7.0 | 10/10 |
| Fedora 41, updated user-space libraries | RPM | 6.8.3-2.fc41 | 6.18.0 | 10/10 |
| Fedora 42, updated user-space libraries | RPM | 6.10.2-2.fc42 | 6.25.0 | 10/10 |
| Fedora 43, updated user-space libraries | RPM | 6.10.3-1.fc43 | 6.30.0 | 10/10 |
| Fedora 44, original libraries | RPM | 6.10.2-2.fc44 | 6.25.0 | 10/10 |
| Fedora 44, updated user-space libraries | RPM | 6.11.2-3.fc44 | 6.32.0 | 10/10 |

All ten groups passed: compiler-free installed capture, X11 desktop activation
and full Plasma applet, real KWin Wayland activation/copy/log binding,
native operation coverage, native error/conflict/cancellation and storage faults,
writer isolation/recovery, X11 startup timestamps, 49 terminal-result scenarios,
exact operation/card associations with real Ark jobs, and window-close controls.
Operations include Unicode data, links, hidden files, cross-filesystem moves,
rename, batch rename, trash/restore, deletion, HTTP download/upload and native
errors. Inventory/outcome checks require final exact SQL state, integrity,
foreign keys and nonduplicated results; data-content checks use generated files.

The common DEB application was built on Ubuntu 25.04 / Qt 6.8.3; the common RPM
application was built on original Fedora 41 / Qt 6.7.2. The complete source suite
verified 36 groups per backend. Ubuntu retained the full run and a successful
UI-only recheck after removing an exact-first-second timing assumption.
The Fedora source run passed all 36 groups in one run. Packaging-only RPM cleanup
preserved the recorded product source inputs; every installed RPM target was
retested using the final new file hash.

## Replacement and removal

The actual previous DEB on Debian 13 and previous RPM on updated Fedora 41 were
replaced using the final files without changing the deferred release metadata.
The old compilation service command was overridden with sleep inside these
disposable SDKs. Its running PID and timer were observed, then confirmed stopped
after replacement. The source SDK and compilation units were removed.

A real native HTTP transfer stayed alive throughout each replacement and
finished with exact content and a complete detailed file log. Configuration,
default/custom saved-log canaries and database integrity survived replacement,
removal, DEB purge and direct reinstall. Fresh installed capture then passed.
Ordinary package-manager durability was used for candidate installation.

## QA corrections and reproducibility

Raw successful reports, source runs, lifecycle archives, package inventories and
final validation tools are under validation. Corrected QA attempts are retained
in the task evidence at qa/prebuilt-20261127-192549. They include the supported dummy RPM database
evaluator, a genuine post-COMMIT fault boundary, a live elapsed-time UI check,
short Unix-socket runtime directories, the precompiled fault injector, and
bounded cleanup of the test-owned Plasma window.

The updated Fedora 44 KWin test initially lacked the GLES runtime library in its
minimal compositor installation. Installing libglvnd-gles in that disposable
runtime resolved the compositor startup failure. Wayland and the compiler-free
installed-capture check then passed with the identical final RPM; its inventory
and both attempts are retained. The Fedora QA recipe now requests that runtime
library explicitly.

Trash fixtures use the home filesystem rather than a tmpfs without user trash.
Asynchronous SQL checks wait for the complete committed database, including
documented local-pending warnings and the service's bounded retry backoff.
Warnings are retained in the reports; exact final data/count/integrity checks
remain mandatory. The final validation tools supplement the build-time source
snapshots with these harness corrections and require no runtime compilation.

Final RPM lint: zero errors, one warning for the local Source0 archive while
publication URLs remain deferred. The valid term prebuilt is exempted from the
old dictionary's spelling warning. Private module copies have no executable
shebang; shared license text retains every original notice path through owned
relative links. Lintian has no errors and retains the intentional warning for
retiring the globally enabled old user timer.

## Coverage and maintenance limits

This is functional validation of the listed library/system states with KDE /
Plasma integration, isolated X11 and virtual KWin Wayland. It is not certification
of every desktop, GPU, CPU architecture, historical package combination or
future native family. Fedora updated states upgraded user-space libraries while
retaining the image kernel; exact kernels and inventories are in the receipts.
Debian's task VM used its working graphics configuration after an unrelated
virtual-GPU boot loop. No general throughput claim follows from these fixtures;
a real-data logging-overhead profile is separate work.

New upstream families require a Winix package containing a ready component.
Missing, damaged or unloadable pairs produce an explicit unavailable diagnostic
and native application fallback without compilation. Bundled native security
fixes are delivered by the maintainer through Winix package updates; a system
library update alone does not replace the private copies.

The artifacts tested in this historical receipt retain winixcopy, version 0.1.0~beta2 for DEB and
0.1.0-0.2.beta2 for RPM. Identity, email, public project URLs, final 0.1.0 Beta
metadata and historical version renumbering were deferred at the time of that run. Current public identity is owned by AppStream; later builds need fresh validation.
For an already installed previous binary with the same version, use explicit
reinstall:

    sudo apt install --reinstall ./deb/winixcopy_0.1.0~beta2_amd64.deb
    sudo dnf reinstall ./rpm/winixcopy-0.1.0-0.2.beta2.x86_64.rpm

For a fresh Fedora installation use dnf install with the same local RPM path.
