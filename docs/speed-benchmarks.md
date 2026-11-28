# Required real-data speed benchmarks

The user established this matrix on 2026-11-21 for **every Winix Copy speed benchmark**.
Run all four complete source copies below, with logging enabled and disabled,
and add at least one useful additional workload. A generated tiny-file test or a
subset of a required directory does not replace the full matrix.

| Case | Source | Destination |
| --- | --- | --- |
| 1 | `$STORAGE_ROOT/Disk D/vala` | A new sibling copy in `$STORAGE_ROOT/Disk D/` |
| 2 | `$STORAGE_ROOT/Disk D/vala` | `$TESTS_DIR/` |
| 3 | `$STORAGE_ROOT/Disk D/MyCloud/MyCloudHelper` | `$TESTS_DIR/` |
| 4 | `$ISO_SOURCE` | `$STORAGE_ROOT/` |
| 5+ | Additional representative real-data workload(s) | Choose for the investigation |

The default fifth case copies the complete `CV New Gen` directory within
`MyCloudHelper` to a new sibling of `vala` on the same filesystem. It adds a
many-file workload to the same-disk comparison without adding anything to the
original source tree.

## Reproduce

After building/installing the private KIO capture adapter:

```sh
python3 tools/benchmark-real-copies.py --storage-root /path/to/storage \
  --tests-dir /path/to/test-destinations --iso /path/to/HBCD_PE_x64.iso --plan
```

The aliases name the original required workloads and topology; choose their actual local paths. The owner-specific mapping is retained privately. Review the plan, then omit `--plan` only for an explicitly requested real-data benchmark. `--runner` can select an installed `winix-copy-run`; otherwise it resolves from PATH or the user-local bin directory.

The tool requires all sources to be available, verifies free space before every
copy, and uses unique destination names. It runs twenty sequential copies:
two per logging condition for each of five cases. Within a case the order is
off/on/on/off or on/off/off/on, alternating the first condition across cases.
Only positively identified test destinations are removed after verification;
the source trees and existing destinations are preserved. Receipts, source
observations/hashes and actual SQLite logs are retained under `qa/real-speed-*`.
A failed run records its stage in `progress.json` and stops for investigation.
Check any partial owned destination listed in `owned-destinations.json` before
removing it or retrying; do not remove a user's unrelated transfer or files.
The tool's `--resume --qa /absolute/path/to/receipt-directory` options, together with the same explicit workload paths, retain
completed runs and their original source fingerprints after such investigation.

## Measurement and interpretation

- Both conditions use the same installed KDE/KIO engine and adapter through
  `winix-copy-run`; only `WINIXCOPY_LOG_ENABLED` changes. A private D-Bus session and
  isolated application settings keep the tests separate from user operations.
  The comparison measures logging with the log panel closed and no visible
  progress window; it does not measure the cost of painting the live panel.
- Before each timed copy, `POSIX_FADV_DONTNEED` advises eviction of the selected
  source files' clean cached data. This is advisory, not proof of fully cold
  caches. There is no global cache drop or change to system I/O policies.
- Native time covers process startup through KIO client exit, including
  inventory, log writes/acknowledgements and native file copying. Completion is
  observed with a 50 ms polling interval. It is the application-facing time,
  not a claim that every byte has reached persistent storage.
- A separate interval fsyncs destination files, directories and the containing
  directory. Report both native time and elapsed time through that flush. No
  source fsync or global filesystem sync is used. Even fsync is not an
  independent test of a drive's power-loss guarantees.
- SHA-256 comparison and full entry/size checks take place outside both timed
  intervals for every destination. Source identity, size, mode, modification
  and change times must match the initial observations. Reading can update
  normal access times; these are excluded from the source-change check.
- Enabled runs must produce complete schema-8 logs with dense result numbers,
  the exact inventory/result counts, valid foreign keys and SQLite integrity.
  Disabled runs must produce no SQLite log. Hashing here is external QA; it
  does not enable the product's deferred V2 verification feature.
- Use the normal continue-on-log-failure policy. A completed copy with an
  incomplete log is reported explicitly and cannot establish the overhead of
  complete logging. A deliberately strict diagnostic copy that aborts on a
  log failure is a rejected attempt, never a fast successful copy. Preserve its
  error/partial-log receipts and exclude it from successful-copy timing.
- Retain individual runs as well as medians and ranges. Record child CPU time,
  peak process RSS and system CPU/load observations. `wait4` peak RSS is a
  process/descendant maximum, not simultaneous total physical memory of the
  entire process tree. It can include the inherited Python launcher before
  exec, so equal values cannot establish zero logger memory overhead. No claim
  of an idle, exclusive disk is made.

Two repetitions per condition and advisory cache handling provide a local
comparison, not a universal overhead bound. Background work, HDD seek patterns,
writeback and filesystem layout can materially affect a run. If a required
source/device is unavailable, report that case as blocked; a partial matrix
must not be presented as completion of the user's mandated speed benchmark.
