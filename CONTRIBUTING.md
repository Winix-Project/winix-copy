# Contributing

Start with [building](docs/building.md), [testing](docs/testing.md) and the [architecture](docs/architecture.md). Keep KDE and the originating application responsible for transfer semantics, conflict dialogs and authorization.

1. Make a focused change and preserve original copyright and SPDX notices.
2. Keep progress presentation, detailed native capture and durable log delivery distinct. Do not infer file success from progress, card disappearance or process lifetime.
3. Verify the affected behavior with the existing isolated tests. Add a regression when it covers a meaningful failure or behavior boundary.
4. Update maintained documentation and the English [development log](docs/development-log.md), using date and 24-hour time in Africa/Tunis. Record reasons, affected files/functions, reproducible checks, results, skips and limits.
5. Run the public-source check and review the actual proposed files. Use synthetic data and remove private identifiers from examples.

```sh
python3 -B tools/check-public-source.py
python3 -B -m unittest discover -s tests -p 'test_publication.py' -v
```

The [repository policy](docs/repository-content.md) excludes builds, packages, QA environments, raw logs, personal profiles and credentials. Screenshots require visual/privacy review and a matching approved digest before publication.

Native logging components in binary packages are built by the maintainer in their corresponding SDKs. Do not restore runtime compilation, weaken family/hash/load checks or label an operation-level fallback as complete per-file capture. Preserve source inputs and notices; see [prebuilt capture](docs/prebuilt-capture-20261127.md).

Changes involving file logs or inventory can affect performance. Use the [required real-data matrix](docs/speed-benchmarks.md) for throughput claims; correctness fixtures do not replace those measurements.
