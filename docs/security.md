# Security model and maintenance

Winix Copy is a per-user KDE progress viewer. KIO and the originating application
perform file operations and enforce permissions. The viewer does not run as root,
replace system libraries or implement a new transfer engine. Its bridge trusts the
owner of the session-bus bridge name; per-item binding additionally checks the
current JobView server identity and the caller's user ID. A process already running
as the same user is not treated as a separate security principal.

SQLite readers and writers run in separate helpers. This confines mapping faults,
process crashes and storage timeouts; it is **crash isolation, not an OS sandbox**.
The helpers retain their user's filesystem permissions. Logs should be generated
by trusted local publishers, not accepted as arbitrary downloaded databases.
Readers use read-only SQLite connections, query-only mode and a restricted
SELECT/schema-inspection protocol. Reader pages contain at most 128 rows and
normally at most 1 MiB of encoded rows; a single larger row can use the 32 MiB
protocol limit, with explicit errors beyond that limit. Lookahead is preserved
between chunks. The GUI caches at most four pages.

The producer checks event sizes before serialization and splits event batches to
fit the same 32 MiB frame limit. It admits at most 8,192 queued events, with an
8 MiB queue threshold; a single admitted event can exceed that threshold, up to
the frame limit. Queue saturation and oversized events are explicit recording
failures. Durable outboxes, receipts and retry behavior are described in
[log recovery](log-recovery.md); none of these guarantees that data only in RAM
survives termination.

Recovery directories and new databases use private permissions. Lock files must
be regular, owned by the current user and singly linked; recording probes use
nonblocking opens and never open the SQLite inode just to inspect its locks.
Retention skips unrecognized databases, symbolic links, active writers/readers,
protected cards and retained recovery journals. Text export refuses its source
DB and its WAL/SHM/journal/lease/access paths, including directory aliases, and
commits through QSaveFile. Export completion is delivered through a GUI-context
Qt connection, so closing the panel does not leave a worker using its address.
URLs recorded through the normal API remove passwords, query strings and
fragments. Native error text is retained as supplied by the publisher and is not
a general-purpose secret scrubber.

## System dependency status checked on 2026-11-22

The inspected host has Qt Base `6.8.2+dfsg-9+deb13u2` and SQLite
`3.46.1-7+deb13u1`. The Debian trackers list open issues for both source packages;
SQLite's published trixie version is `3.46.1-7+deb13u2`. This audit did not upgrade
host packages or claim that all upstream vulnerabilities are fixed:

- [Debian Qt Base security status](https://security-tracker.debian.org/tracker/source-package/qt6-base)
- [Debian SQLite security status](https://security-tracker.debian.org/tracker/source-package/sqlite3)

Reachability depends on the component and input: Winix Copy does not directly use
FTS/session-extension SQL or parse transfer payload XML, but this is not proof
that transitive KDE/Qt paths cannot reach an affected component. Keep supported
Debian security updates current and reassess before distributing a release.

The optional private capture libraries are built from the installed native
KIO/KJobWidgets source packages. APT repository checksums or RPM source-package
signatures authenticate the inputs; native distribution patches are applied
before the shared capture hooks. The common source floor is Qt 6.7.2 / KDE
Frameworks 6.7.0. There is no fixed Debian release or direct Qt private ABI import.
Build-derived manifests retain the exact source provenance of each prebuilt
pair. The launcher matches both upstream native-library families, checks the
installed file hashes and probes dynamic loading before activation. Packaging
revision changes within a supported family do not trigger compilation. A missing
or unloadable pair produces an explicit prebuilt-update diagnostic and native
application fallback; no compiler, source download or user cache generation is
used. This family check and loader probe are bounded compatibility checks;
actual transfer/log tests certify only the recorded system states. Updating
bundled capture code for native security fixes remains a maintainer responsibility.
The wrapper supports CMake's configured multiarch and `lib64` layouts. See
[prebuilt capture](prebuilt-capture-20261127.md).

Configuration snapshots use private temporary files, retain Qt INI encoding and
merge updates under the existing QSettings lock before atomic replacement. If
temporary snapshots cannot be created, reads retain ordinary QSettings access
to saved preferences; writes fail explicitly before replacing the configuration. The
bridge checks every update acknowledgement and restores native progress if the
viewer cannot present all jobs. Protocol 2 prevents suppression by an adapter
paired with an older viewer lacking this fallback.

The [audit report](audit-20261122.md) records actual checks and their limits.
Successful tests and sanitizers are evidence for the exercised paths, not a proof
that every possible memory, concurrency or dependency defect is absent.
