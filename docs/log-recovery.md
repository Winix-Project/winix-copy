# Recoverable log delivery

KDE/KIO remains the operation engine. This change recovers delivery of **observed
log events**, not interrupted copies and not file-content verification. Those
operation features remain V2 work.

## Data flow and identity

1. KIO produces inventory, attempt and actual outcome events. The bounded
   publisher queue still has an 8,192-event / approximately 8 MiB admission bound.
2. A local publisher thread serializes batches of at most 1,024 events. Each
   immutable batch has its original event tickets/timestamps and a SHA-256
   integrity checksum. Atomic rename, file sync and directory sync precede SQL
   delivery. The consumer also syncs the journal directory before SQL, covering
   visibility of a rename before the producer completes its own directory sync.
   This checksum protects the journal, not the user's copied files.
3. One recovery service per state directory starts an isolated SQL worker per
   pending operation. Only these workers open writable SQLite connections.
4. Schema 8 stores a receipt for each operation-local event ticket, its payload
   hash, dependency identity, outcome flag and applied/deferred state. The receipt
   and its inventory/attempt/result changes commit in the **same transaction**.
   Replaying a committed ticket does not run its effects again. Different payloads
   using the same ticket are rejected with the originals retained.
5. A result receives its public `results.seq` only when it is successfully
   inserted. Internal item IDs and delivery tickets remain separate. Retried
   outcomes can receive a later public number while retaining their original
   timestamp; successful existing rows are never renumbered or rewritten.
6. Originals remain until all submitted events, including native Finish, are
   confirmed and SQL close succeeds. A publisher that disappears without Finish
   leaves an explicitly incomplete native-operation record.

The default journal is `$XDG_STATE_HOME/winixcopy/log-recovery`, falling back to
`~/.local/state/winixcopy/log-recovery`. It is independent of the configured log
directory. Winix Explorer's `WINIXEXPLORER_DESKTOP_STATE_HOME` selects the same
shared desktop state outside its isolated profile, as with the log settings.
`WINIXCOPY_LOG_RECOVERY_DIRECTORY` provides an absolute-path override for
isolated tests. Directory/file permissions are 0700/0600. Reader/writer/cleanup
leases remain separate; retention skips logs with retained recovery originals.

## Publisher lifetime and cleanup

The publisher acquires its exclusive `publisher.lease` **before** publishing
`manifest.json`. A recovery-service scan therefore never sees an initialized
operation without the producer's protection. The same lease stays held until
all original batches and `closed.json`, including its directory sync, are durable.
A visible seal alone is not permission to delete the journal.

The SQL worker acquires and holds that existing publisher lease through its final
scan and removal. It does not create a missing publisher lease, which also avoids
interfering with a legacy publisher still initializing. If another final batch
appeared since its previous scan, it delivers that batch before checking receipts.
Only the complete, stable journal can pass the existing committed-ticket/result
checks. Batch and seal writes require the original manifest and never recreate a
removed operation directory. A missing/unsafe journal produces an explicit local
recording failure instead of an unidentifiable replacement journal.

`tests/log_lifecycle.py` uses a test-only preload gate to pause before the publisher
lock, after the seal rename but before its directory sync, and between a worker's
batch scan and its publisher-lock acquisition. It checks all results, item/attempt
counts, contiguous unique public sequence numbers and event receipts, complete
metadata, integrity, and automatic journal removal. Twelve simultaneous publishers
share one recovery root. A separately deleted generated journal must report a local
failure without being recreated. Both premature-cleanup schedules fail against the
pre-fix binaries. No real transfer payload is needed for these scheduling tests.

## Errors and continuation

| Failure | Response |
| --- | --- |
| Invalid structured event, SQL constraint or oversized SQL value | Roll back the whole event to its savepoint, clear rolled-back attempt cache state, retain the raw original and record the error. Continue independent item identities. |
| Later events for that same item | Retain them in order until its earlier event succeeds. Never fabricate the second attempt ahead of a missing first result. |
| Deferred containing rename/subtree/Finish/plan | Respect global dependencies; completion cannot pass earlier holes. |
| BUSY/LOCKED, full volume, read-only volume, permissions, I/O errors | Roll back the batch, retain originals and retry with 2/4/8/16/30-second backoff, capped at 30 seconds. No tight retry loop. |
| Worker exit, mapping crash or commit with lost acknowledgement | Restart and replay stable tickets. The committed receipt resolves ambiguous acknowledgement without duplicate results. |
| Frozen SQL worker | Detect absent actual progress after 60 seconds and kill/restart it. A lease prevents another writer while a killed process still owns kernel I/O resources. |
| Missing helper | Continue local journaling. A new viewer/publisher startup or recovery-service startup can drain retained operations when the helper is available. |
| Missing or different target volume | Retain locally and wait for the original volume identity; never create a replacement log on the bare mountpoint. |
| Corrupt target database or corrupt journal checksum | Retain evidence and display the error. Do not overwrite corruption or discard unknown events. Retry can continue after the underlying generated test data/storage is repaired. |
| Lost runtime cache / application restart | Reconstruct totals from durable batches and confirmations from database receipts. Runtime cache is not proof of a commit. |
| Local journal also cannot store data or its queue fills | Explicit failure: further events cannot be guaranteed. Already durable originals remain. Do not label unpersisted RAM as safely retained. |

Record errors retry during the operation as well as after publisher exit.
Global SQL failures never turn into thousands of individually discarded events.
Savepoint release alone is not a durability acknowledgement: only the outer
transaction commit confirms the event and receipt. See SQLite's primary
[error-code reference](https://www.sqlite.org/rescode.html) and
[savepoint semantics](https://www.sqlite.org/lang_savepoint.html).

KIO preflight waits for local journal persistence, with a two-second bound;
it does not wait for target SQL. At native completion, a sealed local journal
hands delivery to the service; healthy SQL gets a two-second grace. Local writer
completion waits at most five seconds, and object destruction gives a further
two-second grace before leaving shared worker state alive. The 60-second SQL
watchdog therefore does not impose a 60-second wait on normal native completion.
The explicit testing/diagnostic `flush()` still requests SQL confirmation and
has a 60-second bound. Strict `WINIXCOPY_LOG_STOP_ON_FAILURE=1` still requests native
cancellation on an observed logging failure; a known startup error cancels before
native I/O. It cannot undo already copied files. Default mode continues KIO.

## What the user sees

The existing log view still contains only actual committed result rows. A status
line shows the number of observed outcome events awaiting confirmed storage,
not SQL statement count, retries or pending inventory. Lost acknowledgement
means **unconfirmed**, not definitely absent from the database and not a failed
file copy. The line says whether originals are retained and retrying; local
journal failure has a different warning. Recovery clears stale D-Bus warnings,
including panels attached to an external model with no new database revision.

Each process owns its own runtime status file. Reconstruction and publishing do
not overwrite each other's counters; readers select the newest ticket prefix.
Runtime status normally lives under `$XDG_RUNTIME_DIR/winixcopy-log-recovery` and
does not issue periodic durable writes to the target volume.

## Validation and limits

`tests/log_recovery.py` exercises 55 rejected results, independent continuation,
dependent attempts, BUSY after publisher exit, EIO/ENOSPC/EROFS injection, a WAL
commit followed by lost acknowledgement, publisher crash, lost runtime cache,
damaged journal checksums, a missing middle batch and a corrupt generated database. Corruption fixtures
are repaired explicitly by the test; the product does not claim to repair disks.

`--filesystem` additionally uses a **private user/mount namespace**: a 4 MiB tmpfs
is actually filled, a read-only bind mount is tested, and another filesystem
masks the destination. `--watchdog` freezes a worker with SIGSTOP, verifies that
the publisher finishes first, then checks recovery after the actual 60-second
watchdog. All writes target generated fixtures. No physical USB was formatted,
mounted, ejected or modified.

`tests/log_isolation.py` now uses 64 small real files per native case: logging
enabled/disabled, SQL crash, damaged SHM, missing helper with default/strict
policy, an atomic move with a truthful single subtree result, and an isolated
profile with shared desktop state. Result/reader,
lease, retention and targeted UI regressions provide the other checks. Receipts
are under `qa/log-recovery-20261121-143402/`. No mandatory large-copy speed matrix
was rerun and no new speed comparison is claimed.

The queue is asynchronous: events still only in RAM when the publisher/OS dies
have not been acknowledged as durable. Finite disk capacity, actual destruction
of both target and local originals, broken filesystem sync guarantees and
permanent hardware loss cannot be solved by retries. Durable journaling and
receipt indexes add local I/O and storage; this is an explicit reliability cost,
not a claim of zero overhead. A complete new performance benchmark requires the
user's standing five-workload matrix and is outside this fault-test request.
