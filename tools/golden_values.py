# How far the renders are from the golden files: reads the output of the tests run with -s, prints the worst difference in every test.
import re, sys
name, worst, prev = None, {}, ''
for l in open(sys.argv[1], encoding='utf-8', errors='replace'):
    l = l.rstrip()
    if re.fullmatch(r'-{20,}', prev) and l.strip() and not re.match(r'[-=.]', l) and '.cpp' not in l: name = l.strip()
    m = re.match(r'\s+(-?[\d.]+)(?:e[-+]\d+)? <=? (-\d+)', l)   # an expansion such as "-153.2 < -120.0"
    if m and name: worst.setdefault((name, m[2]), []).append(float(m[1]))
    prev = l
for (n, lim), v in worst.items(): print('%-90s worst %8.1f dB of %4d (limit %s)' % (n[:90], max(v), len(v), lim))
sys.exit(not worst)
