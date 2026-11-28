#!/usr/bin/python3
"""Record actual WinixCopy widget frames during an explicitly requested native copy."""
import argparse
from datetime import datetime
from zoneinfo import ZoneInfo
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

import dbus
import gi
gi.require_version('Gst', '1.0')
gi.require_version('GdkPixbuf', '2.0')
from gi.repository import Gst, GdkPixbuf

p = argparse.ArgumentParser()
p.add_argument('source', type=Path)
p.add_argument('destination', type=Path)
p.add_argument('video', type=Path)
p.add_argument('report', type=Path)
a = p.parse_args()
source = a.source.resolve(strict=True)
destination = a.destination.absolute()
if destination.exists() or a.video.exists():
    raise SystemExit('Refusing to overwrite an existing destination or video')
viewer = dbus.Interface(dbus.SessionBus().get_object('org.winix.Copy', '/WinixCopy'), 'org.winix.Copy1')
initial = json.loads(viewer.Status())
if not initial['enabled'] or initial['jobs']:
    raise SystemExit('WinixCopy must be enabled and idle')
before = source.stat()
if shutil.disk_usage(destination.parent).free < before.st_size + 512 * 1024**2:
    raise SystemExit('Insufficient free space')
Gst.init(None)
pipeline = Gst.parse_launch('appsrc name=frames format=time is-live=true block=true caps="video/x-raw,format=RGBA,width=900,height=572,framerate=30/1" ! videoconvert ! video/x-raw,format=I420 ! x264enc tune=zerolatency speed-preset=veryfast bitrate=2000 key-int-max=60 ! mp4mux ! filesink name=output')
pipeline.get_by_name('output').set_property('location', str(a.video))
appsrc = pipeline.get_by_name('frames')
pipeline.set_state(Gst.State.PLAYING)
report = {'started_local': datetime.now(ZoneInfo('Africa/Tunis')).isoformat(), 'source': str(source), 'destination': str(destination), 'video': str(a.video), 'capture': 'Actual WinixCopy QWidget frames via its existing SaveScreenshot API, timestamped at capture time; native KIO copy; no simulated progress', 'nominal_fps': 30, 'samples': []}
producer = None
frames = 0
start = None
finished = None
last_sample = -1
try:
    with tempfile.TemporaryDirectory(prefix='winixcopy-window-frames-') as temp:
        png = Path(temp) / 'frame.png'
        with a.report.with_suffix('.kio.log').open('w') as log:
            producer = subprocess.Popen(['kioclient', '--interactive', 'copy', source.as_uri(), destination.as_uri()], stdout=log, stderr=log)
            deadline = time.monotonic() + 180
            next_frame = time.monotonic()
            while time.monotonic() < deadline:
                now = time.monotonic()
                if producer.poll() is not None:
                    if producer.returncode != 0:
                        raise RuntimeError('Native copy failed')
                    if finished is None:
                        finished = now
                    if now - finished > 1:
                        break
                snapshot = json.loads(viewer.Status())
                job = next((j for j in snapshot['jobs'] if source.name in j.get('value1', '')), None)
                if job and snapshot['height'] > 200:
                    if start is None:
                        start = now
                        print('Recording native copy window', flush=True)
                    if not viewer.SaveScreenshot(str(png)):
                        raise RuntimeError('Window capture failed')
                    captured = time.monotonic()
                    # Wayland can change the widget's DPR as its first window is
                    # mapped. Normalize frames before encoding so this cannot
                    # renegotiate a running PNG decoder/encoder.
                    pixbuf = GdkPixbuf.Pixbuf.new_from_file(str(png)).scale_simple(900, 572, GdkPixbuf.InterpType.BILINEAR)
                    if not pixbuf.get_has_alpha():
                        pixbuf = pixbuf.add_alpha(False, 0, 0, 0)
                    payload = pixbuf.get_pixels()
                    buffer = Gst.Buffer.new_allocate(None, len(payload), None)
                    buffer.fill(0, payload)
                    buffer.pts = int((captured - start) * Gst.SECOND)
                    buffer.duration = Gst.SECOND // 30
                    if appsrc.emit('push-buffer', buffer) != Gst.FlowReturn.OK:
                        raise RuntimeError('Video encoder rejected a frame')
                    frames += 1
                    if captured - start - last_sample >= .2:
                        report['samples'].append({'t': round(captured - start, 4), 'job': job})
                        last_sample = captured - start
                error = pipeline.get_bus().pop_filtered(Gst.MessageType.ERROR)
                if error:
                    raise RuntimeError(str(error.parse_error()))
                next_frame += 1 / 30
                time.sleep(max(0, next_frame - time.monotonic()))
            else:
                raise RuntimeError('Native copy exceeded 180 seconds')
    if not frames:
        raise RuntimeError('No native operation frames were captured')
    report.update(frames=frames, video_seconds=round(time.monotonic() - start, 3), copy_returncode=producer.returncode)
finally:
    appsrc.emit('end-of-stream')
    end = pipeline.get_bus().timed_pop_filtered(10 * Gst.SECOND, Gst.MessageType.EOS | Gst.MessageType.ERROR)
    pipeline.set_state(Gst.State.NULL)
    if producer is not None and producer.poll() is None:
        producer.terminate()
        producer.wait(timeout=5)
    a.report.write_text(json.dumps(report, indent=2) + '\n')
if end is None or end.type == Gst.MessageType.ERROR:
    raise RuntimeError('Video finalization failed')
print(f'Video saved: {a.video}; {frames} actual frames', flush=True)
def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(4 * 1024**2), b''):
            h.update(block)
    return h.hexdigest()
report['source_sha256'] = digest(source)
report['destination_sha256'] = digest(destination)
report['copy_verified'] = report['source_sha256'] == report['destination_sha256']
after = source.stat()
report['source_unchanged'] = (before.st_ino, before.st_size, before.st_mtime_ns) == (after.st_ino, after.st_size, after.st_mtime_ns)
report['destination_metadata'] = {'inode': destination.stat().st_ino, 'size': destination.stat().st_size, 'mtime_ns': destination.stat().st_mtime_ns}
a.report.write_text(json.dumps(report, indent=2) + '\n')
assert report['copy_verified'] and report['source_unchanged']
print('Copied ISO SHA-256 matches; source unchanged.', flush=True)
