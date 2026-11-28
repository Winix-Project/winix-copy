# Debian and Ubuntu KDE package

The DEB targets Debian 13 and Ubuntu 25.04 or newer compatible releases with KDE Plasma 6. The common binary is built on Ubuntu 25.04.
The common source floor remains Qt 6.7.2 / KDE Frameworks 6.7. A binary package
is built on Ubuntu 25.04 and declares the actual ABI dependencies discovered
there; lowering a source minimum does not lower a compiled binary's ABI.
Fedora uses the same application source but requires a separate RPM package.
The public 0.1.0 Beta maintainer is JokanderX <abrt2551@gmail.com>.
Homepage: https://github.com/Winix-Project
Source: https://github.com/Winix-Project/winix-copy
Issues: https://github.com/Winix-Project/winix-copy/issues

## Build

Use a disposable native Ubuntu build environment with the dependencies in
`debian/control` installed (`sudo apt build-dep .` after enabling native source
repositories if required by that command). Then run:

```sh
python3 tools/build-deb --capture-bundle /path/to/merged-apt-bundle --jobs 1
```

Prepare each native KIO/JobWidgets pair in a disposable SDK for its target
library family, export it with `tools/package_capture.py export`, then merge
the exports. See [prebuilt capture](prebuilt-capture-20261127.md) for the exact
commands and provenance format. The package builder validates the supplied
bundle and builds the common application on Ubuntu 25.04. It does not compile
native variants against the wrong SDK or install a build SDK on user machines.

The output includes the `.deb`, a corresponding `.source.tar.xz`, build metadata
and SHA-256 receipts. The source archive contains application sources, native
source archives/descriptors including distribution patches, our modifications
and the build recipes. Keep it with any redistributed binary.

Library dependencies come from [dpkg-shlibdeps](https://manpages.debian.org/trixie/dpkg-dev/dpkg-shlibdeps.1.en.html).
The application source floors are read from `cmake/WinixCopyDependencies.cmake`
when staging package metadata. Dependency equality pins are not added.

## Install and enable

Install the local package using APT so its dependencies are resolved:

```sh
sudo apt install ./winix-copy_0.1.0~beta_amd64.deb
/usr/bin/winix-copy --enable
```

Use the actual filename supplied with the release. The package installs under
`/usr`; it does not replace files under `~/.local`. An older user-local
installation may take precedence when running a bare command from a terminal.
The packaged desktop and D-Bus activation entries explicitly use `/usr/bin`.

The first integration enable requires one Plasma reload, normally logout/login.
Enable/disable takes effect live once the forwarding component is loaded.
No native transfer is restarted by package installation or the enable action.

The installed launcher selects a complete prebuilt capture pair, verifies its
hashes and probes whether both libraries load against the current system.
Selection compares the upstream native-library family, allowing distribution
packaging revisions within a tested family. Compiler, CMake, development headers
and source-download tools are build prerequisites only, absent from runtime
`Depends`. Variant-specific ELF dependencies apply only to the matching family.

No compilation timer or source SDK is installed. Upgrading this package stops
and disables the previous compilation timer without changing user preferences
or interrupting file transfers. If the native family is absent from the bundle,
the launcher reports that an updated prebuilt package is required. Applications
still open with native libraries and overall logs, but detailed per-file logging
is unavailable for that unsupported family; it is not silently claimed as tested.

The package includes `qt6-wayland`. Both older loose notification applets and
newer embedded applets are read from the installed system.

## Upgrade and remove

Install the newer `.deb` with the same `sudo apt install ./filename.deb` command.
User preferences, logs and recovery journals are preserved. A changed loaded
bridge may require a subsequent Plasma reload; active transfers are left alone.

Disable Winix Copy from its application action before returning to native
presentation. `sudo apt remove winix-copy` removes packaged binaries and disables
any legacy compilation timer. `sudo apt purge winix-copy` also removes package-manager
configuration. Both preserve user preferences and file logs, as well as
user-local overlays/configuration. A per-user overlay without a responding
viewer falls back to native progress. `winix-copy-integration remove` can remove
Winix Copy's own overlay before removing the package when explicitly desired.

## Verification

Use `tests/deb_smoke.py PACKAGE PROFILE` only inside a disposable native test
system, with Xvfb installed as a test prerequisite. It exercises the installed
desktop action and D-Bus activation, complete Plasma applet, real native Unicode
copies and HTTP progress bound to the exact file log. Package lifecycle tests
also cover a clean APT installation, compiler-free prebuilt selection,
upgrade and removal/purge without deleting user data.

`tests/deb_wayland.py PACKAGE PROFILE --driver NATIVE_DRIVER` runs the installed
checks with a private native KWin Wayland compositor. The test environment also
needs the native capture-driver fixture; recent `kioclient` versions do not
publish progress without a desktop identity, so the fixture publishes through
the real KIO tracker with an explicit identity. Both displays exercise the same
installed package and native adapters. These are disposable test sessions.

The [2026-11-28 Beta validation](release-validation-20261128.md) records the final
`winix-copy_0.1.0~beta_amd64.deb` on Debian 13 and Ubuntu 25.04, 25.10,
26.04 and 26.10, using the same exact package file for all five states. Every
state passed all ten installed groups; legacy replacement, remove/purge/reinstall
and user-data preservation passed separately. Earlier beta2 results remain
historical. A changed binary or native-library family requires its own checks;
see [prebuilt validation requirements](prebuilt-capture-20261127.md#required-validation).
