# Repository contents and publication

This policy prepares the `Winix-Project/winix-copy` source for local owner review. No repository export, commit or upload is implied.

## Public source

| Material | Purpose |
| --- | --- |
| README, feature guide, changelog, contribution/security guidance and roadmap | Product entry points and contributor information |
| `src/`, `plasma/`, `integrations/`, `vendor/`, `cmake/` | Application, bridge, native capture changes and attributed shared runtime |
| `assets/` | AppStream/desktop/service templates, vector icon and checksum-pinned Selawik fonts |
| `tools/`, `tests/`, `debian/`, `packaging/` | Maintained build, verification and native packaging recipes |
| `docs/` | Maintained guidance, English development history and reviewed dated summaries |
| `.github/`, `.gitignore`, `.gitattributes` and `LICENSE` | CI/templates, file policy, contributor guidance and licensing |

The original notices remain with the code and fonts. Three founder-supplied product screenshots are reviewed under `docs/images/screenshots/`, with exact content digests. Future captures require their own visual/privacy review. The files preserve their original pixels and visible filenames/paths.

## Local-only material

- `AGENTS.md`, `AGENTS.override.md` and case variants at any depth: local agent instructions.
- `qa/`, `work/`, `build*/`, `install*/` and `dist/`.
- `docs/evidence/`, raw logs, captured desktop state, local databases, credentials and profiles.
- Generated DEB/RPM files, native SDKs, VM disks, installation images and compiler outputs.
- Generated Debian staging/control data and editor caches.
- The old `TRASH-speed-experiments.md` and any `README.old.md` editorial snapshot.

Ignoring these paths preserves the local files. It does not remove an already tracked path from Git. The independent source checker rejects accidentally tracked or force-added private material.

## Release bundles

Distribute the exact package, corresponding checked project/native source, build inputs, patches, notices, checksums and reviewed validation receipts together. Generated packages are release attachments, rather than source commits. Detailed private operation/QA logs stay local.

## Review and export

```sh
python3 -B tools/check-public-source.py
python3 -B -m unittest discover -s tests -p 'test_publication.py' -v
git ls-files --cached --others --exclude-standard
git ls-files -ci --exclude-standard
```

Review the last command's output before publication: already tracked files are not protected by ignore rules. The initial index also contains retired paths whose files have already been deleted; the checker/exporter inventories the current worktree. Preserve that development index and prepare the first public commit in a fresh checked copy.

When the owner explicitly requests local publication preparation, export to a new local directory with `tools/prepare-public-source.py`. It copies only a checked inventory, verifies the exported tree and can write a deterministic archive. It creates no commit or remote upload; `--git` optionally initializes an empty local repository. A separate local preparation can create reviewed initial commits and release attachments; remote creation and upload require a separate owner instruction.

Historical reports preserve the actual package names, versions, dates and hashes. Label obsolete designs as historical; do not rewrite binary evidence to look like a new public release.

Agent instruction files remain in local working directories after being removed from the public index. Ignore rules, export-ignore attributes and the independent name-based source guard prevent future publication, including accidentally force-added copies. This policy applies to current source and future exports; earlier commits, published release tags and existing release archives retain their historical contents.
