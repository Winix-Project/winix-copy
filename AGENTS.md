# Winix Copy repository guidance

Keep identity, English product paragraphs, public package/command and release channel consistent with `assets/org.winix.Copy.metainfo.xml`. Preserve private settings, log-storage and D-Bus identities and every original copyright/SPDX notice.

Update the English development log with every change, using date and 24-hour time in Africa/Tunis. Record the reason, affected files/functions, behavior, reproducible checks, observed results, skips and limits. Historical artifacts keep their original versions and hashes.

Before proposing public source, run `python3 -B tools/check-public-source.py` and relevant tests. Keep QA/build/package output, raw logs, profiles, credentials and historical evidence local. Screenshots require visual/privacy review and a matching digest. Export only the checked inventory after the owner's review; preparing files does not authorize publication.

KDE and originating applications own transfer semantics and conflict/authorization dialogs. Detailed capture, operation-level progress and durable log recovery are separate responsibilities. Retrying retained log events does not resume a file transfer or verify its contents.

Binary packages use maintainer-built native pairs; do not restore runtime compilation or weaken compatibility/hash/load checks. Source/library changes require matching rebuilt native components and final artifact validation.

Use isolated profiles for tests. Real-data throughput claims require the complete matrix in `docs/speed-benchmarks.md`, logging on/off and an additional workload. Do not run that benchmark for documentation-only changes. Do not stop unrelated operations or modify desktop defaults without authorization.

An explicit owner request to complete local publication preparation authorizes
checked local copies, initial local commits and curated release assets. Preserve
the original checkout/index. It does not authorize remote creation or upload.
