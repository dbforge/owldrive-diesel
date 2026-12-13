#!/bin/bash
# The head unit's snprintf stops at the first non-ASCII byte of a format string (car 2026-12-13: "\326ltemperatur %d"
# showed only the O-umlaut). Latin-1 text must go through a %s argument. This check fails on any printf-family
# format literal in src/ that holds an octal escape \200..\377.
cd "$(dirname "$0")/.." || exit 1
python3 - <<'PY'
import re, glob, sys
bad = 0
for p in sorted(glob.glob('src/*.c') + glob.glob('src/*.cpp') + glob.glob('src/*.h')):
    s = open(p, encoding='latin-1').read()
    for m in re.finditer(r'\b(?:v?s?n?printf|fprintf)\s*\(', s):
        i = j = m.end(); d = 1
        while d and j < len(s):
            d += {'(': 1, ')': -1}.get(s[j], 0); j += 1
        args = s[i:j]
        lits = re.finditer(r'"((?:[^"\\]|\\.)*)"', args)
        # the first string literal of the call is the format; later literals are %s arguments and may hold Latin-1
        first = next(lits, None)
        if first and (re.search(r'\\[23][0-7]{2}', first.group(1)) or re.search(r'[\x80-\xff]', first.group(1))):
            print('FAIL %s:%d non-ASCII in printf format: "%s"' % (p, s.count('\n', 0, m.start()) + 1, first.group(1)[:60]))
            bad = 1
print('printf formats ASCII only: %s' % ('FAILED' if bad else 'ok'))
sys.exit(bad)
PY
