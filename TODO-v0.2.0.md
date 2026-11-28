# Winix Copy — TODO v0.2.0

Recorded: 2026-11-20 11:45, Africa/Tunis (24-hour time).

- [ ] Resume interrupted copy operations after a reboot, power loss or source-application crash.
- [ ] Add algorithm-independent content hashing and verification, including interrupted verification recovery.

Status: planned; interrupted-transfer resumption and content verification are not implemented. Retrying retained log-delivery events is already supported and is a separate feature.

## Goal and existing foundation

Keep the complete per-operation database, including Pending entries that are
hidden only from the log panel. Use this inventory as the basis for recovering
unfinished work. Current schema 8 retains the schema-7 separation of inventory, attempts and immutable result sequences, adds durable delivery receipts, and records a persistent operation identity, initial native plan/options and source metadata observations. The plan remains a foundation: recovery must validate its completeness and backend support before using it; no replay or recovery action is implemented.

## High-level implementation proposal

1. Persist a recoverable operation plan: operation identity, source/destination
   mapping, directory structure, item types, source size/modification time and
   required copy options. Record whether an operation completed, was deliberately
   cancelled, or ended unexpectedly. Start with local copy operations.
2. Detect abandoned operations on the next launch/login using the writer lease
   and durable operation state. A closed viewer or a paused job with a live writer
   must not create a recovery job. Propose a recovery action; decide unattended
   automatic-start behavior separately.
3. Reconcile the plan with the filesystem before scheduling work. Recheck source
   availability and changes, destination conflicts and files recorded as
   Completed before deciding to skip them. Unavailable disks must remain pending
   recovery rather than being treated as successful copies.
4. Recover the unfinished items of an interrupted operation, including Pending
   and items left Running, Waiting, Paused or Unconfirmed. Reconcile Not processed
   items with the operation's termination reason. Do not automatically retry
   intentionally skipped files or deliberately cancelled operations.
5. Submit the remaining work through native KIO jobs, preserving paths and normal
   conflict handling. The first proposed version resumes at file boundaries:
   restart an interrupted partial file after resolving its destination conflict.
   Continuing from a byte offset is a separate capability requiring backend
   support and validation of the existing prefix.
6. Link recovery attempts to the original operation and retain the original
   evidence and stable item identities. Prevent concurrent recovery attempts for
   the same work, and persist new outcomes so another interruption is recoverable.

## Validation before release

- [ ] Crash during a file and between files; recover the remaining work correctly.
- [ ] Handle an interrupted/incomplete inventory without silently omitting files.
- [ ] Handle changed/missing sources, unavailable disks and destination conflicts.
- [ ] Recheck completed destinations and partial files before skipping/replacing.
- [ ] Preserve explicit cancellation/skipping and avoid duplicate live jobs.
- [ ] Survive a second interruption while retaining all attempts and item records.

Move, delete and trash recovery, remote credentials/protocols and byte-level
partial-file continuation need separate design before inclusion.

## Verification design constraints

Keep native execution state separate from verification outcomes. Associate every
digest with its algorithm, byte scope, provenance and immutable file observation.
Support source-versus-saved-baseline, destination-versus-source-baseline and
source/destination comparison without presenting a lone computed hash as verified.
Never reuse an observation's digest for changed content by path alone. Source
stream hashing is optional backend capability; it must not silently replace KIO's
optimized paths. Start with whole-file verification and file-boundary recovery.
Byte continuation requires validated partial contents and backend support; a
suffix digest does not verify the full file. Recovery of verification work should
not recopy files whose matching destination is already established.
