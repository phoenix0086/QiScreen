"""Check the real QiScreen log of a fresh connection. Pipe the app's hilog into stdin."""
import argparse
import re
import sys

parser = argparse.ArgumentParser()
parser.add_argument('--path', choices=['cold', 'warm'], required=True)
args = parser.parse_args()
lines = sys.stdin.read().splitlines()
starts = [i for i, line in enumerate(lines) if 'Receiver ready:' in line]
if not starts:
    sys.exit('No receiver start in capture')
session = lines[starts[-1]:]
cold = args.path == 'cold'
formats = [(i, line) for i, line in enumerate(session) if 'Video format ' in line]
if not formats:
    sys.exit('No negotiated format')
previous = -1
for j, (i, line) in enumerate(formats):
    if f'prepared={0 if cold else 1};' not in line:
        sys.exit('Unexpected decoder path')
    if sum('video decoder started' in l for l in session[previous+1:i]) != 1:
        sys.exit('Expected one decoder start before the format acknowledgement')
    end = formats[j+1][0] if j+1 < len(formats) else len(session)
    segment = session[i:end]
    if not any('First video frame rendered' in l for l in segment):
        sys.exit('No first video frame')
    shown = [int(v) for l in segment for v in re.findall(r' shown=(\d+)',l)]
    if not shown or max(shown) < 2:
        sys.exit('No video progress')
    previous = i
print(f'PASS {len(formats)} {args.path} starts with first frame and video progress')
