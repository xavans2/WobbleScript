#!/usr/bin/env python3
"""Capture one child process's elapsed wall time and peak RSS on macOS."""
import json, os, resource, subprocess, sys, time
start = time.perf_counter()
p = subprocess.run(sys.argv[1:], text=True, capture_output=True)
elapsed = time.perf_counter() - start
sys.stdout.write(p.stdout)
sys.stderr.write(p.stderr)
rss = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
if sys.platform != "darwin":
    rss *= 1024
sys.stderr.write("@@BENCH@@" + json.dumps({"seconds": elapsed, "peak_rss_bytes": rss}) + "\n")
raise SystemExit(p.returncode)
