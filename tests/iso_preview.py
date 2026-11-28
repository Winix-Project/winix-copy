#!/usr/bin/python3
"""Opt-in live copy validation using a user-selected source; never moves the source."""
from kde_commands import QDBUS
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

p=argparse.ArgumentParser(description=__doc__)
p.add_argument("source",type=Path)
args=p.parse_args()
source=args.source.resolve(strict=True)
project=Path(__file__).resolve().parent.parent
stamp=datetime.now(ZoneInfo("Africa/Tunis")).strftime("%Y%m%d-%H%M%S")
output=project/"qa/redesign"/stamp;output.mkdir(parents=True)

def call(method,*args):
    return subprocess.check_output([QDBUS,"org.winix.Copy","/WinixCopy","org.winix.Copy1."+method,*map(str,args)],text=True,stderr=subprocess.DEVNULL,timeout=4).strip()
def status():return json.loads(call("Status"))
def digest(path):
    h=hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda:f.read(4*1024*1024),b""):h.update(chunk)
    return h.hexdigest()
def wait_for(predicate,timeout=8):
    deadline=time.monotonic()+timeout
    while time.monotonic()<deadline:
        result=predicate()
        if result:return result
        time.sleep(.05)
    raise AssertionError("Timed out waiting for native operation state")

initial=status()
if not initial["enabled"] or initial["jobs"]:raise SystemExit("WinixCopy must be enabled and idle; no existing operation was changed.")
before=source.stat()
if not source.is_file():raise SystemExit("Source must be an ordinary file")
if shutil.disk_usage(project/"qa").free<before.st_size+512*1024*1024:raise SystemExit("Not enough space for a temporary copy")
print("Hashing the original source (read-only)…",flush=True)
original_hash=digest(source)
report={"source":str(source),"size":before.st_size,"original_sha256":original_hash,"screenshots":[]}
temporary=tempfile.TemporaryDirectory(prefix="winixcopy-iso-",dir=project/"qa")
root=Path(temporary.name)
destination=root/"WinixCopy Test"/source.name;destination.parent.mkdir()
process=None
try:
    with (output/"native-copy.log").open("w") as log:
        process=subprocess.Popen(["kioclient","--interactive","copy",source.as_uri(),destination.as_uri()],stdout=log,stderr=log)
        captured=set();paused=False;deadline=time.monotonic()+180
        def current_job():
            return next((j for j in status()["jobs"] if source.name in j.get("value1","") and "WinixCopy Test" in j.get("value2","")),None)
        while process.poll() is None and time.monotonic()<deadline:
            data=status();job=next((j for j in data["jobs"] if source.name in j.get("value1","") and "WinixCopy Test" in j.get("value2","")),None)
            if job:
                percent=job.get("percentage",0)
                for threshold in [15,35,58,80,92]:
                    if percent>=threshold and threshold not in captured and job["state"]=="running":
                        name=f"copy-{percent:02d}-percent.png";call("SaveScreenshot",str(output/name));captured.add(threshold)
                        report["screenshots"].append({"file":name,"state":job,"window":{k:data.get(k) for k in ["width","height","devicePixelRatio"]}})
                        print(f"Captured native copy at {percent}% ({data.get('width')}×{data.get('height')} logical pixels)",flush=True)
                if percent>=35 and not paused and job["state"]=="running" and job["suspendable"]:
                    call("Control",job["token"],"pause")
                    stopped=wait_for(lambda:(j if (j:=current_job()) and j["state"]=="paused" else None))
                    call("SaveScreenshot",str(output/"copy-paused.png"));report["pause_verified"]=True
                    report["screenshots"].append({"file":"copy-paused.png","state":stopped})
                    time.sleep(.35);call("Control",job["token"],"resume");paused=True
            time.sleep(.04)
        if process.poll() is None:raise AssertionError("Native copy exceeded the test time limit")
        assert process.returncode==0,"KIO reported a copy failure"
        assert report["screenshots"],"Copy finished too fast for live capture; no screenshot was fabricated"
    print("Verifying the copied ISO…",flush=True)
    copied_hash=digest(destination);assert copied_hash==original_hash
    report["copy_sha256"]=copied_hash;report["copy_verified"]=True
    after=source.stat()
    assert (before.st_ino,before.st_size,before.st_mtime_ns)==(after.st_ino,after.st_size,after.st_mtime_ns)
    report["source_metadata_unchanged"]=True
    print("Original metadata unchanged; copied SHA-256 matches.",flush=True)
finally:
    if process and process.poll() is None:
        process.terminate()
        try:process.wait(timeout=5)
        except subprocess.TimeoutExpired:process.kill();process.wait()
    temporary.cleanup()
    report["temporary_copies_deleted"]=not root.exists()
    (output/"report.json").write_text(json.dumps(report,ensure_ascii=False,indent=2)+"\n")
    print("Temporary test copies deleted. Report: "+str(output/"report.json"),flush=True)
