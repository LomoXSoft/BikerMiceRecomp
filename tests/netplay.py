#!/usr/bin/env python3
"""Plays a two-player race online over a lossy, slow line and offline with the same
input. All three final machine states must be identical.   netplay.py NETTEST ROM PORT"""
import subprocess
import sys

exe, rom, port = sys.argv[1:4]
FRAMES, LOSS, LATENCY = '3600', '10', '15'
runs = [subprocess.Popen([exe, rom, role, port, FRAMES, LOSS, LATENCY], stdout=subprocess.PIPE, text=True) for role in ('offline', 'host', 'join')]
results = [p.communicate(timeout=300)[0].strip() for p in runs]
print(results)
if any(p.returncode for p in runs) or len(set(results)) != 1 or not results[0]:
    sys.exit('online and offline sessions differ')
