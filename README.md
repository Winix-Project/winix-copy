# Winix Copy

**Windows-inspired progress, transfer graphs and detailed logs for KDE file operations.**

Winix Copy presents native KDE jobs in one window with UI and UX enhancements inspired by Windows. It provides pause, resume, cancellation, transfer graphs and durable file logs, while preserving KDE's transfer engine and conflict dialogs.

Compatible native logging components are included prebuilt and selected automatically. No components are compiled on the user's machine.

**Version: 0.1.0 Beta.**

A polished Windows-inspired window brings the important details together: a circular progress indicator, a live speed graph, readable file information and consistent controls. Switch between compact and detailed views, follow several operations and open their file histories without losing your place.

**[Download & install](#download-and-install)** · [Releases](https://github.com/Winix-Project/winix-copy/releases)

## What you can do

- **Follow your transfers:** see percentage, transferred size, item counts, current file, speed, remaining time and active duration.
- **Choose compact or expanded progress:** keep a small progress bar or open the circular indicator and live speed graph.
- **Control supported jobs:** pause, resume or cancel using the controls provided by the originating KDE operation.
- **Watch several operations:** keep independent progress cards and file logs together in one movable window.
- **Keep a file history:** inspect recorded outcomes, copy rows and export a committed text snapshot.
- **Match your workspace:** choose Dark or System colors, custom or native title bars and automatic closing preferences.

See the [feature guide](features.md) for more detail.

## A polished interface for file operations

The compact view shows the essential progress in a small window. Expand an operation to reveal its circular percentage indicator, speed graph and aligned transfer details.

The graph and numeric speed display follow the same measured value. Current file, source, destination, transferred size, item progress, remaining time and duration stay together. Long filenames and paths are shortened for display, with their complete reported text available in tooltips.

Running operations use blue, paused operations yellow, failures red and confirmed success green. Unavailable speed begins as **Measuring…**, and unknown totals remain identified as unknown. Duration follows active operation time and excludes confirmed pauses.

### Before — KDE Plasma progress

![Native KDE Plasma progress presentation](docs/images/screenshots/plasma-progress-before.jpg)

### After — Winix Copy

![Winix Copy progress window with circular percentage, speed graph and transfer details](docs/images/screenshots/winix-copy-progress.jpg)

## Speed, remaining time and duration

See how the operation is progressing through the live speed graph and its matching numeric speed. Winix Copy smooths the presentation so brief fluctuations do not dominate the display, while sustained changes remain visible.

**Time remaining** is an approximate estimate that adapts to measured progress and throughput. **Duration** shows the observed active operation time, excluding confirmed pauses. They answer different questions: how much longer the job may take, and how long it has actively run.

## Pause, resume and cancel

Available controls follow the native job's capabilities. You can pause or resume a supported operation and cancel a single operation from its card.

**Closing the window while operations are active requests cancellation of all displayed operations.** Minimize or hide the window to keep them running. KDE and the originating application continue to perform the file operations and show their conflict and authorization dialogs.

Successful cards normally close after a short delay. Turn off automatic closing to retain them. An open log keeps its completed operation visible until that log is closed or the card is dismissed.

## Multiple operations in one window

Each operation has its own progress, detail toggle and log toggle. Open several logs independently and keep their reading positions while other jobs arrive or finish.

Resize an open log using its lower edge, or enlarge the window to give visible logs more space. The operation list scrolls when it outgrows the available workspace; individual logs keep their own scrolling. New operations reveal the shared window while ordinary updates respect your decision to minimize or hide it.

## Detailed file logs

Open **Show logs** to inspect the operation's recorded results. Columns include time, status, name, source, destination, size and details.

### Follow the files as they complete

![Winix Copy with its live per-file result history open](docs/images/screenshots/winix-copy-file-logs.jpg)

[View the log screenshot at full resolution](docs/images/screenshots/winix-copy-file-logs.jpg)

- **Read actual outcomes:** completions, skips, errors and cancellations are recorded from native events. Pending work does not masquerade as a completed result.
- **Retain retry history:** earlier results remain available when a later attempt occurs. Folder creation or merging is identified separately from copied contents.
- **Browse comfortably:** resize or reorder columns, use full-value tooltips and navigate a single-line history.
- **Copy and export:** use **Ctrl+C** for selected records or **Ctrl+S** to export the committed history as text.
- **Manage retention:** choose the log directory and automatic cleanup period, or keep logs indefinitely.

Logs remain on disk after the progress window closes. Durable event delivery can retry retained logging events after a storage fault; incomplete or unconfirmed recording is shown explicitly.

Detailed per-file results require a compatible native logging component. Other KDE job publishers retain their reported progress and clearly identified operation-level logs. See [file logs](docs/file-logs.md) and [logging recovery](docs/log-recovery.md).

Resuming an interrupted transfer after a reboot or crash, and file-content hash verification, are planned for [version 0.2.0](TODO-v0.2.0.md).

## Integration with KDE Plasma

Enable Winix Copy to present supported KDE job progress in its own window. The integration uses the installed Plasma notification applet and keeps ordinary notifications intact. Compatible applications include KDE file managers and other programs that publish native KDE jobs; arbitrary terminal commands and applications with their own progress systems are outside this integration.

If the viewer becomes unavailable, the integration restores native Plasma progress while the underlying operations continue. Turning Winix Copy off also returns progress to Plasma.

Winix Explorer offers an integrated **Winix Copy** settings page when installed. Winix Copy also provides its own standalone window and command controls.

## Appearance and preferences

Choose the coordinated **Dark** appearance or follow your desktop with **System** colors. Open windows and logs respond to appearance changes. Use the Winix-style caption or the desktop's native title bar.

Preferences cover automatic closing, logging, log location and retention. The defaults enable logging, close successful operations automatically and remove expired logs after **14 days**. Retention can be expressed in days, hours or minutes; running operations keep their existing log destination.

See [window behavior and controls](docs/window-and-controls.md) for closing, resizing, settings and command details.

## Download and install

**[Download 0.1.0 Beta](https://github.com/Winix-Project/winix-copy/releases/tag/v0.1.0-beta)** · [Browse all releases](https://github.com/Winix-Project/winix-copy/releases)

Choose the package for your distribution below. The same files are listed under **Assets** on the release page.

| Target | Package | Architecture |
| --- | --- | --- |
| Debian 13 and compatible Ubuntu KDE 25.04 or newer systems | [**DEB**](https://github.com/Winix-Project/winix-copy/releases/download/v0.1.0-beta/winix-copy_0.1.0.beta_amd64.deb) | amd64 |
| Compatible Fedora KDE 41 or newer systems | [**RPM**](https://github.com/Winix-Project/winix-copy/releases/download/v0.1.0-beta/winix-copy-0.1.0-0.1.beta.x86_64.rpm) | x86_64 |

The package includes the viewer, logging helpers, Plasma integration and prebuilt native logging components. Supported native-library families are supplied through Winix package updates.

Read the [Debian/Ubuntu guide](docs/deb-packaging.md) or [Fedora guide](docs/rpm-packaging.md) for requirements and installation. The [validation guide](docs/testing.md) records the current Beta package checks and historical results. This is a KDE Plasma integration; GNOME and other desktop environments have no supported integration claim.

### Debian and Ubuntu — DEB

These terminal commands require `curl` and save the installer in your current directory. APT resolves the package's system dependencies.

```sh
curl -fLO https://github.com/Winix-Project/winix-copy/releases/download/v0.1.0-beta/winix-copy_0.1.0.beta_amd64.deb
sudo apt install ./winix-copy_0.1.0.beta_amd64.deb
```

### Fedora — RPM

Download the RPM and install it with DNF so its system dependencies are resolved:

```sh
curl -fLO https://github.com/Winix-Project/winix-copy/releases/download/v0.1.0-beta/winix-copy-0.1.0-0.1.beta.x86_64.rpm
sudo dnf install ./winix-copy-0.1.0-0.1.beta.x86_64.rpm
```

If you downloaded through your browser, open a terminal in the folder containing the package and run the matching install command above.

### Install and enable

After installing the package, open **Winix Copy** and choose **Enable**, or run:

```sh
winix-copy --enable
```

The first enable needs a Plasma session refresh, normally signing out and back in. Once the forwarding component is loaded, enable and disable work live.

```sh
winix-copy            # Open the progress window
winix-copy --status   # Inspect the integration state
winix-copy --disable  # Return progress to Plasma
```

For a package installation, the public executable is `/usr/bin/winix-copy`. An older user-local installation can take precedence in the shell; the package guides explain installation paths and removal.

## Build and contribute

Install the documented development dependencies, then build from the repository root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel 2
```

See [building](docs/building.md) for source installation and native capture components, and [testing](docs/testing.md) for the appropriate isolated checks.

```sh
python3 -B tools/check-public-source.py
python3 -B -m unittest discover -s tests -p 'test_publication.py' -v
```

Read [CONTRIBUTING](CONTRIBUTING.md), [security reporting](SECURITY.md), [the changelog](CHANGELOG.md) and the [repository content policy](docs/repository-content.md). Use synthetic examples and redact private paths before sharing logs or screenshots.

## Credits and license

**Founder and developer: JokanderX · Contact: [abrt2551@gmail.com](mailto:abrt2551@gmail.com)**

**License: GPL-3.0-or-later.** Original KDE and other third-party notices are preserved. The bundled Winix color runtime retains its GPL-2.0-or-later notices; Selawik fonts use the SIL Open Font License. See the [license map](docs/licensing.md) and [LICENSE](LICENSE).

[Winix Project](https://github.com/Winix-Project) · [Development log](docs/development-log.md) · [Roadmap](TODO-v0.2.0.md)
