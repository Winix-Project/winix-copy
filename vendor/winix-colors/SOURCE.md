# Winix shared color runtime

Imported from the Winix Explorer source on 2026-11-26. `source-manifest.json`
records the original repository-relative files and their SHA-256 values.
Per-file GPL-2.0-or-later notices are preserved; see `COPYING`.

This is the same Dark/System runtime, palette and token map used by Explorer.
Copy compiles it statically on every build. It needs the normal Qt Widgets,
KConfig Core and KColorScheme libraries, and no Explorer executable or SDK
installation. The shared `winixexplorer-appearancerc` configuration key remains
`[Appearance] Mode=Dark|System`, with Dark as the default.

For updates, import the six manifest-listed files together from the maintained
Explorer source and refresh their digests. Review changes to runtime behavior,
settings and palette tokens, then run Copy's color, UI and native-operation
checks in a clean environment. Keep this component private to Copy's build;
do not install its development headers or a second system color SDK.
