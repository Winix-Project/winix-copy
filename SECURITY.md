# Security reporting

Winix Copy 0.1.0 Beta is experimental. No stable-release support period has been established. Read the [security model](docs/security.md) for trust boundaries, native capture and logging limitations.

Use the repository's private vulnerability-reporting channel when enabled. Otherwise contact **JokanderX at [abrt2551@gmail.com](mailto:abrt2551@gmail.com)** with the affected version and a brief description before exchanging sensitive material. Do not put credentials, personal file histories or exploit details in public issues.

Include the exact source revision or package hash, component, distribution/library versions, reproduction steps and a minimal non-sensitive fixture. Logs can contain filenames, paths and operation history; review them before sharing.

KDE and the originating application perform the file operations. Reader/writer separation is crash isolation; those helpers retain the user's filesystem permissions. Prebuilt private native components receive security fixes through Winix package updates. Distribution updates maintain the system libraries.

Dated audits and package tests describe the exact recorded artifacts. They do not establish that later changes or every desktop/library combination have been audited.
