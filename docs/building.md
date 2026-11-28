# Building Winix Copy

The common source floor is **Qt 6.7.2 and KDE Frameworks 6.7.0**, defined in [WinixCopyDependencies.cmake](../cmake/WinixCopyDependencies.cmake). The common RPM application is built on Fedora 41; the DEB baseline uses Ubuntu 25.04. Actual binary ABI requirements come from the build environment.

## Dependencies and application build

Install a C++20 compiler, CMake, Python 3 and Qt Core/Gui/Widgets/DBus/Qml/Quick/Sql development files, plus KDE ColorScheme, GuiAddons, WindowSystem and Config. The native package lists in [debian/control](../debian/control) and [Fedora package metadata](../packaging/fedora/package.json) are the maintained dependency references. Runtime tests also need KDE/Plasma, KIO tools, Python D-Bus, a private session bus and the relevant display fixtures.

From the repository root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel 2
```

The Winix appearance runtime and Selawik fallback fonts are included in source. A separate Explorer installation or color SDK is not needed.

CMake enables applicable native tests when matching capture components are supplied. An ordinary application build alone does not produce or validate a complete redistributable package.

## Native logging components

For development, the maintained source tools build the native KIOCore/JobWidgets adapters against authenticated distribution inputs:

```sh
python3 tools/build-log-capture
python3 tools/build-job-binding
```

They are maintainer/developer tools and require source repositories, development packages and network access for missing inputs. Paths and native requirements follow the detected distribution. Export variants from each matching SDK and merge them before building a binary package; see [prebuilt distribution](prebuilt-capture-20261127.md).

## Local source installation

`./install.sh` builds the native adapters and application, installs to `~/.local` by default and creates the owned Plasma overlay. `WINIXCOPY_PREFIX` can select another installation prefix. This is an explicit development installation, distinct from installing a prebuilt DEB/RPM.

Enable with the installed `winix-copy --enable` command and refresh the Plasma session when required. Source builds and documentation checks do not imply installing anything on the current workstation.

## Binary packages

Use [DEB packaging](deb-packaging.md) or [RPM packaging](rpm-packaging.md) with a verified merged capture bundle. Binary packages contain complete prebuilt pairs and install no compiler, source SDK or compilation timer on the user's machine.

Retain corresponding project/native source, distribution patches, recipes, notices, artifact hashes and exact validation receipts beside each redistributable binary.
