# Transfer presentation and estimates

Winix Copy receives native job snapshots every 200 ms. File transfer policy and the
reported byte counters remain owned by KIO. The viewer independently estimates
display speed and remaining time; it never changes a bandwidth limit.

## Startup availability

Before a rate is available, the speed header shows `Speed: Measuring…`.
Confirmed progress continues with its existing motion, but unmeasured speed is
not recorded as zero and does not contribute to the peak or curve history.
A real byte delta spanning at least 200 ms supplies one held presentation-only
startup reading. Repeated no-progress reports move this reading's independent
anchor forward, excluding observed preparation time. The first valid reading
seeds the numeric speed and curve together, once, without a false ramp from zero.
Earlier unobserved work is not backfilled with invented speed samples. The
rendered curve anchors its first measured point to the plot’s inner left border,
without changing that measurement or adding an observation to the history.
Later progress coordinates and the current endpoint retain their actual fractions.
With only one measurement, its displayed height extends to that endpoint. This
painting rule keeps the curve attached at every window width; startup availability,
regular speed/ETA calculation and motion are unchanged.

This reading does not enter the regular estimator's history, advance its clock,
or reset its byte/time anchors. The existing first full one-second rate then
replaces the held startup target through the normal speed follower. All regular
rate filtering, ETA warmup/windows, motion constants, peak normalization and
curve interpolation remain unchanged. Measured zero speed after initialization
continues to use normal smoothing, including stalls and recovery. The diagnostic
presentation adds `speedAvailable` to distinguish startup from measured zero.

## Measuring and handling unusual readings

`TransferMetrics` uses a supplied monotonic clock. Once at least one second has
elapsed, it divides the change in processed bytes by the actual interval. Repeated
snapshots do not become independent speed observations. Jobs without byte counters
can use the native speed for the graph, but cannot acquire a byte-based ETA.

Up to 30 seconds of recent raw rates establish a causal rolling median and median
absolute deviation (MAD). After five observations, a deviation greater than the
largest of `3 * 1.4826 * MAD`, 20% of the median, and 32 KiB/s is unusual. The
relative/absolute floor handles MAD=0 and very slow transfers. An unusual rate
initially has 15% influence on the historical center. If the deviation continues
in the same direction, its influence increases during seconds 3–7 to reach 100%.
Raw history is retained, so sustained changes cannot be permanently excluded.
This is an adaptation of robust outlier weighting, not a claim that a throughput
burst is an invalid measurement.

The graph target uses exponential smoothing with a 1.4 s time constant. The ETA
uses a duration-weighted five-second average of the accepted rates, followed by
an exponential estimate with an 8 s time constant. The ETA time constant becomes
3 s for a persistent outlier or when a recent rate differs from the estimate by
more than 25% for three seconds. The latter also handles an initial cache burst
wearing off gradually, even when the broad history has no statistical outlier.

## Motion, curve and speed number

While visible and running, the graph animates at a requested 16 ms frame interval.
A critically damped response follows the smoothed speed target. Its angular
rate varies smoothly from 1.6/s for small fluctuations to 2/s for substantial
changes (relative error 3%–20%). This quietens small oscillations in both the
number and the curve before those values enter history. Retargeting keeps
position continuous, cancels velocity away from the new target and bounds each step
between its previous value and target. It cannot invent a peak on reversal.
The numeric speed in the upper-left corner of the graph and the curve tip read
exactly the same displayed value in every frame, including startup, slowing down and recovery. There is no separate
2.5-second average/hold for the number and no horizontal guide. The expanded graph reserves a 20-pixel header for the Speed label,
inset eight pixels horizontally and two vertically. The grid, curve, fill and progress
boundary remain below that header. Paused jobs retain the history and show
Speed: Paused in the same position. There is no duplicate speed row below. No second progress bar is added to the expanded view.

The bottom border always means zero. The first horizontal grid line in the plot (Y=36 in
the 100-pixel graph, below its 20-pixel text header) represents the highest displayed speed recorded in this job.
Every observation uses the same linear scale: with a 150 MB/s peak, 100 MB/s is
two-thirds of the available height. If a 200 MB/s peak is subsequently recorded,
the entire history is rescaled together: 150 becomes 75% and 100 becomes 50%.
The peak cannot shrink during the job. Unseen target speeds do not affect it,
and there is no separately animated scale or arbitrary headroom multiplier.

History records every animation frame. Each of 512 progress bins retains its
first, minimum, maximum and last observations in chronological order, bounding
storage to 2,048 points while preserving the bin's extrema. Dense peaks and
valleys are not removed by distance-based painting or every-other-point
decimation. Shape-preserving cubic Hermite interpolation passes through retained
turning points exactly, has zero slope at extrema and stays between each pair of
endpoint heights. Equal-progress observations can form a vertical segment during
a stall without dividing by zero or inventing horizontal progress.
For painting, monotone runs are simplified with a 0.75-logical-pixel vertical
tolerance before interpolation. Every turning point and equal-progress segment
is mandatory; smoothing cannot weaken a peak/valley. This removes fine waviness
caused by byte reports arriving in batches without restoring the old 8-pixel
point-dropping rule.

Progress prefers byte precision when it agrees with the native percentage within
1.5 percentage points; otherwise the native percentage describes the current
phase. The edge follows confirmed progress with a critically damped 12/s
response, preserving horizontal velocity across batched reports instead of
restarting it on each update. A standalone step reaches roughly 95% in 0.40 s.
It never advances beyond the latest report, and revisions/pause/completion reset
its velocity immediately. The circular arc and its centered percentage, caption and collapsed text percentage
use this same animated fraction, with a callback in the same frame. Regression of an estimate
truncates future history immediately. Completion reaches the end immediately.
Pausing freezes motion and sampling. Hidden/minimized graphs do not run frame
animation. Stable targets stop their frame timer once motion and the label settle.

## Remaining time

The viewer shows `Estimating time…` until it has at least five active measured
seconds and three rate samples. It then divides the current remaining byte count
by its estimated speed. The text refreshes from the current snapshot whenever
data arrives and on the one-second estimator tick; there is no independent
2.5-second hold. Byte counters remain native. Detailed item completions come from the source log;
uncaptured native file counters may include the current file and do not prove its completion. ETA uses
its longer rate window deliberately, so it predicts completion rather than
claiming to be instantaneous speed. Estimates are rounded to seconds below 15 s,
five seconds below two minutes, and 15 seconds thereafter. Long estimates show
hours/minutes instead of false precision in seconds.

Pause time is excluded from rate windows. Five seconds without byte progress
shows `Waiting for progress…`, rather than counting down toward completion.
Remaining bytes reaching zero while the job still runs shows `Finishing…`.
Missing/unknown totals cannot produce an ETA. Counters moving backwards reset
the estimator, while revised totals use the current remaining amount.
Preparation before the first nonzero measured rate does not build transfer-rate
history. Percentage labels remain below 100 until the job reports completion.

## Duration

The expanded details place `Duration` directly below `Time remaining`, formatted
as `HH:MM:SS`. Hours continue past 24; only the displayed value is truncated to
whole seconds. `JobDuration` retains monotonic nanoseconds across reports and
state transitions, so frequent reports and short pauses cannot lose fractional
time. The existing display/metrics timer refreshes the label; its tick count is
never used to measure elapsed time.

Measurement starts at the first job snapshot observed by the current viewer.
All observed running time counts, including preparation, stalls and finishing.
Confirmed native `paused` state freezes the duration, and `running` resumes the
same accumulated value. A pause/resume request alone does not claim that KDE has
already changed state. Native completion, failure, cancellation or ended reporting
freezes the final duration permanently for that card. Repeated final snapshots,
retained completed cards, collapsing details and hiding the window cannot reset
or extend it. Concurrent cards maintain independent clocks.

No wall-clock timestamps, file counters, speed readings, logging setting or log
recovery events influence this duration. Plasma's current snapshot does not
provide a cumulative active-time counter or earlier pause history, so the viewer
cannot reconstruct activity before it first observed the operation or across a
viewer restart. State/report delivery latency (normally up to the 200 ms snapshot
interval) bounds the precision at transitions; this is an observed active duration,
not a claim of engine-level nanosecond accuracy.

## Verification

`winixcopy-metrics-tests` uses deterministic timestamps for brief high/low bursts,
persistent changes, an initial high-speed burst followed by slower storage,
different report cadences, duplicate reports, pauses, stalls and counter resets.
`winixcopy-motion-tests` compares the progress follower against the saved 0.12 s
response and the adaptive speed response against fixed 2/s motion. Deterministic
checks cover velocity ripple, presentation lag, small fluctuations without bias,
sustained rate changes, reversals, progress revisions and irregular frame times.

UI regressions cover per-frame speed/label identity, monotone retargeting,
peak normalization and history rescaling, preservation of narrow extrema and
per-bin min/max, shape-preserving interpolation, synchronized progress labels,
confirmed progress bounds, state colors, reference geometry and paused repaint suppression. Native
KIO/Plasma integration tests still check actual copying and control behavior.

These constants are initial presentation choices. Different file mixes and future
storage/network activity can still change the actual completion time.

## Reproducing a window recording

`tests/record_transfer.py` captures actual widget frames through the existing
Winix Copy screenshot API while system `kioclient` performs a real copy. It requires
an enabled, idle viewer and refuses to overwrite the video or destination. It
leaves the completed destination in place and verifies SHA-256 against the source.
Source inode, size and modification time must remain unchanged.

The optional recorder needs Python 3, dbus-python, PyGObject, GdkPixbuf and
GStreamer with the x264 encoder and MP4 muxer. These are test dependencies, not
additional viewer dependencies. It requests 30 fps and normalizes window frames
to 900 × 572 before encoding, including during initial Wayland scale changes.
The recording contains the widget itself rather than unrelated desktop windows.
No progress values are simulated. Capture timestamps and native snapshots are
saved in the report; a KIO log is saved alongside it.

```sh
mkdir -p qa
python3 tests/record_transfer.py /absolute/path/source.iso \
  '/absolute/path/destination/source.iso' \
  '/absolute/path/WinixCopy-recording.mp4' qa/recording.json
```

Independent copies may have different throughput due to cache and storage load;
the recordings are visual comparisons, not a transfer-speed benchmark.

References: [exponential smoothing (NIST)](https://www.itl.nist.gov/div898/handbook/pmc/section4/pmc431.htm),
[median/MAD outlier detection (SAS)](https://blogs.sas.com/content/iml/2021/06/01/hampel-filter-robust-outliers.html).
