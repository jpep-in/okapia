#!/usr/bin/env python3
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
"""Speedometer 4.02 results: the reference machines and the bench's reports.

  report.py refs <Machine Records>
      The records Speedometer ships in its "Machine Records" file (MacBinary,
      as hcopy -m leaves it, or a bare resource fork), decoded, one CSV line
      each. The layout of a 'McRc' record was found by matching the iMac's
      against Speedometer's own comparison window, and checked: the averages
      recomputed from the raw times equal the ones Speedometer stored, on every
      record.

  report.py csv <results dir>...
      Every report, one CSV line each: card, environment, round, System, ratings.

  report.py table <Machine Records> <results dir>...
      The text reports bench.sh collected (<env>-<round>.txt), per card: the
      median of the rounds for each environment, then the reference machines,
      as Markdown tables.

A record holds raw measurements, not ratings: the Benchmark Mix and FPU tests
as a total time in microseconds and an iteration count, rated against the
baseline times every record carries (a Quadra 605 for the Benchmark Mix and the
Performance Rating tests, a Quadra 650 for the FPU tests); KWhetstones and
Dhrystones as rates; the averages and the Performance Rating as doubles.
"""
import os
import re
import statistics
import struct
import sys

# --- Machine Records -------------------------------------------------------

def resource_fork(path):
    d = open(path, 'rb').read()
    if len(d) > 128 and d[0] == 0 and 0 < d[1] < 64:          # MacBinary
        dlen, rlen = struct.unpack('>II', d[83:91])
        off = 128 + ((dlen + 127) // 128) * 128
        return d[off:off + rlen]
    return d

def resources(r, want):
    doff, moff, _, ml = struct.unpack('>IIII', r[:16])
    m = r[moff:moff + ml]
    tlo, nlo = struct.unpack('>HH', m[24:28])
    tl = m[tlo:]
    for i in range(struct.unpack('>H', tl[:2])[0] + 1):
        t, cnt, ref = struct.unpack('>4sHH', tl[2 + 8*i:10 + 8*i])
        if t != want:
            continue
        for j in range(cnt + 1):
            e = tl[ref + 12*j:ref + 12*j + 12]
            rid, noff = struct.unpack('>hH', e[:4])
            ao = struct.unpack('>I', e[4:8])[0] & 0xffffff
            name = ''
            if noff != 0xffff:
                p = nlo + noff
                name = m[p + 1:p + 1 + m[p]].decode('mac_roman')
            size = struct.unpack('>I', r[doff + ao:doff + ao + 4])[0]
            yield rid, name, r[doff + ao + 4:doff + ao + 4 + size]

BENCH = ['Towers', 'QuickSort', 'BubbleSort', 'Queens', 'Puzzle', 'Permute', 'IntMatrix', 'Sieve']
COLOR = ['BW', '2bit', '4bit', '8bit', '16bit']

def decode(d):
    pstr = lambda o: d[o + 1:o + 1 + d[o]].decode('mac_roman').strip()
    dbl = lambda o: struct.unpack('>d', d[o:o + 8])[0]
    u32 = lambda o: struct.unpack('>I', d[o:o + 4])[0]
    s16 = lambda o: struct.unpack('>h', d[o:o + 2])[0]
    base = [dbl(0x582 + 8*i) for i in range(20)] + [dbl(0x622)]
    rate = lambda b, t, n: b / (t / n) if t and n else 0.0
    r = {'system': pstr(0xd2)}
    r['CPU'] = rate(base[12], u32(0x512), s16(0x52a))
    r['Graf'] = rate(base[8], u32(0x502), s16(0x526))
    r['Disk'] = rate(base[10], u32(0x50a), s16(0x528))
    r['Math'] = rate(base[11], u32(0x50e), s16(0x52c))
    r['PR'] = dbl(0x516)
    r['KWhet'] = dbl(0x4ba) / dbl(0x572)
    r['Dhry'] = dbl(0x4c2) / dbl(0x57a)
    for i, k in enumerate(BENCH):
        r[k] = rate(base[i], u32(0x4ca + 4*i), s16(0x4f2 + 2*i))
    r['BenchAve'] = dbl(0x4ea)
    r['FPU_FFT'] = rate(base[18], u32(0x556), s16(0x56e))
    r['FPU_KWhet'] = dbl(0x55e) / base[20]
    r['FPU_Matrix'] = rate(base[19], u32(0x55a), s16(0x570))
    r['FPUAve'] = dbl(0x566)
    for i, k in enumerate(COLOR):
        r[k] = rate(base[13 + i], u32(0x530 + 4*i), s16(0x54c + 2*i))
    r['ColorAve'] = dbl(0x544)
    # the check: what Speedometer averaged, from the raw times
    mix = (r['KWhet'] + r['Dhry'] + sum(r[k] for k in BENCH)) / 10
    fpu = (r['FPU_FFT'] + r['FPU_KWhet'] + r['FPU_Matrix']) / 3
    assert abs(mix - r['BenchAve']) <= 0.005 * max(1, r['BenchAve']), (mix, r['BenchAve'])
    assert abs(fpu - r['FPUAve']) <= 0.005 * max(1, r['FPUAve']), (fpu, r['FPUAve'])
    return r

def references(path):
    return {name: decode(d) for _, name, d in resources(resource_fork(path), b'McRc')}

# --- Text reports ----------------------------------------------------------

# The lines of a Save Text Report and the keys they become; with two numbers on
# the line (an absolute rate and its rating) the rating is the last one
REPORT_KEYS = [
    ('CPU', 'CPU'), ('Graphics', 'Graf'), ('Disk', 'Disk'), ('Math', 'Math'),
    ('Performance Rating', 'PR'), ('KWhetstones', 'KWhet'), ('Dhrystones', 'Dhry'),
    ('Towers', 'Towers'), ('QuickSort', 'QuickSort'), ('Bubble Sort', 'BubbleSort'),
    ('Queens', 'Queens'), ('Puzzle', 'Puzzle'), ('Permutations', 'Permute'),
    ('Integer Matrix Multiply', 'IntMatrix'), ('Sieve', 'Sieve'), ('Benchmark Average', 'BenchAve'),
    ('FPU Fast Fourier', 'FPU_FFT'), ('FPU KWhetstones', 'FPU_KWhet'),
    ('FPU F.P. Matrix Mult.', 'FPU_Matrix'), ('FPU Test Average', 'FPUAve'),
    ('Black & White', 'BW'), ('4 Colors', '2bit'), ('16 Colors', '4bit'), ('256 Colors', '8bit'),
    ('32,767 Colors', '16bit'), ('Color Test Average', 'ColorAve'),
]

def parse_report(path):
    """One Save Text Report file: {key: rating}, and its System version."""
    r = {}
    system = ''
    for line in open(path, encoding='mac_roman', errors='replace').read().replace('\r', '\n').splitlines():
        if ':' not in line:
            continue
        label, rest = line.split(':', 1)
        label = label.strip()
        if label == 'System Version':
            system = rest.strip()
        if label == 'Computer' and 'Power' in rest:
            r['_ppc'] = 1
        for name, key in REPORT_KEYS:
            if label == name:
                nums = re.findall(r'-?\d+\.\d+', rest)
                if nums:
                    r[key] = float(nums[1] if len(nums) > 1 and key in ('KWhet', 'Dhry', 'FPU_KWhet') else nums[0])
    return r, system

def collect(dirs):
    """{card: {env: [report dict, ...]}} from bench.sh's result directories"""
    out = {}
    for d in dirs:
        card = re.sub(r'^\d{8}-\d{6}-', '', os.path.basename(os.path.normpath(d)))
        for f in sorted(os.listdir(d)):
            m = re.match(r'(.+)-(\d+)\.txt$', f)
            if m:
                rep, system = parse_report(os.path.join(d, f))
                if rep:
                    out.setdefault(card, {}).setdefault(m.group(1), []).append(rep)
    return out

SUMMARY = ['CPU', 'Graf', 'Disk', 'Math', 'PR', 'BenchAve', 'FPUAve', 'ColorAve']
ENV_NAMES = {      # in the tables' order
    'okapia-jit0': 'Okapia, interpreter', 'okapia-jit1': 'Okapia, translator',
    'pi-jit0': 'Okapia on a Pi 4, interpreter', 'pi-jit1': 'Okapia on a Pi 4, translator',
    'basilisk-up': 'Basilisk II upstream (interpreter)', 'sheepshaver-up': 'SheepShaver upstream (interpreter)',
    'blue-interp': 'Blue, interpreter', 'blue': 'Blue, JIT',
}

def fmt(v):
    return '%.2f' % v if v else '—'

# The tests rated as baseline time / measured time (the baselines, in
# microseconds, at the same place in every record); the time a rating stands
# for is baseline / rating
TIMED = [(k, i) for i, k in enumerate(BENCH)] + [(k, 13 + i) for i, k in enumerate(COLOR)] + \
        [('FPU_FFT', 18), ('FPU_Matrix', 19)]
FLOOR_MS = 5      # below this a test lasts a few ticks of Speedometer's clock: its rating is a floor

def baselines(path):
    _, _, d = next(resources(resource_fork(path), b'McRc'))
    return [struct.unpack('>d', d[0x582 + 8*i:0x58a + 8*i])[0] for i in range(20)]

def shortest_ms(rep, base):
    t = [base[i] / rep[k] / 1000 for k, i in TIMED if rep.get(k)]
    return min(t) if t else 0

def usable(r, k):
    """A rating Speedometer measured: a test it timed at 0 rates 0 (Disk under
    Blue's JIT, twice in three runs), and a Performance Rating that weighs a
    Disk of 0 in is not one either."""
    if not r.get(k):
        return False
    return k != 'PR' or bool(r.get('Disk'))

def med(reps, k):
    v = [r[k] for r in reps if usable(r, k)]
    return statistics.median(v) if v else 0

def cell(reps, k):
    n = sum(usable(r, k) for r in reps)
    if not n:
        return '—'
    return fmt(med(reps, k)) + ('' if n == len(reps) else ' (%d/%d)' % (n, len(reps)))

def table(refs_path, dirs, ref_names):
    refs = references(refs_path)
    base = baselines(refs_path)
    data = collect(dirs)
    for card, envs in data.items():
        ppc = any(r.get('_ppc') for reps in envs.values() for r in reps)
        primary = ref_names[-1] if ppc else ref_names[0]
        print('\n#### %s\n' % card)
        print('Ratings, median of the runs; bigger is faster. Benchmark Mix, Performance Rating and colour '
              'tests: Quadra 605 = 1; FPU: Quadra 650 = 1. Spread: (max − min) / median of the Benchmark '
              'Average. (n/m): only n of the m runs measured it. Shortest: the briefest test, in ms; ‡ under %d ms, a '
              'rating at the clock\'s floor.\n' % FLOOR_MS)
        print('| Environment | runs | ' + ' | '.join(SUMMARY) + ' | spread | shortest |')
        print('|---|---:|' + '---:|' * (len(SUMMARY) + 2))
        order = list(ENV_NAMES)
        envs = dict(sorted(envs.items(), key=lambda kv: order.index(kv[0]) if kv[0] in order else len(order)))
        for env, reps in envs.items():
            cells = [cell(reps, k) for k in SUMMARY]
            ba = [r.get('BenchAve', 0) for r in reps]
            mba = statistics.median(ba)
            spread = (max(ba) - min(ba)) / mba * 100 if mba else 0
            sh = min(shortest_ms(r, base) for r in reps)
            print('| %s | %d | ' % (ENV_NAMES.get(env, env), len(reps)) + ' | '.join(cells) +
                  ' | %.0f %% | %.1f%s |' % (spread, sh, ' ‡' if sh < FLOOR_MS else ''))
        for name in ref_names:
            r = refs[name]
            print('| *%s* (System %s) | — | ' % (name, r['system']) + ' | '.join(fmt(r[k]) for k in SUMMARY) +
                  ' | — | %.1f |' % shortest_ms(r, base))
        keys = ['CPU', 'Disk', 'BenchAve', 'FPUAve', 'ColorAve']
        pr = refs[primary]
        print('\nAgainst the %s (System %s): environment ÷ machine, bigger is faster.\n' % (primary, pr['system']))
        print('| Environment | ' + ' | '.join(keys) + ' |')
        print('|---|' + '---:|' * len(keys))
        for env, reps in envs.items():
            m = {k: med(reps, k) for k in keys}
            print('| %s | ' % ENV_NAMES.get(env, env) +
                  ' | '.join('×%.1f' % (m[k] / pr[k]) if pr[k] and m[k] else '—' for k in keys) + ' |')

def dump(dirs):
    keys = [k for _, k in REPORT_KEYS]
    print('card,env,round,system,' + ','.join(keys))
    for d in dirs:
        card = re.sub(r'^\d{8}-\d{6}-', '', os.path.basename(os.path.normpath(d)))
        for f in sorted(os.listdir(d)):
            m = re.match(r'(.+)-(\d+)\.txt$', f)
            if m:
                rep, system = parse_report(os.path.join(d, f))
                print('%s,%s,%s,%s,' % (card, m.group(1), m.group(2), system) +
                      ','.join('%.3f' % rep[k] if k in rep else '' for k in keys))

def main(argv):
    if len(argv) >= 2 and argv[0] == 'refs':
        refs = references(argv[1])
        keys = ['system', 'CPU', 'Graf', 'Disk', 'Math', 'PR', 'KWhet', 'Dhry'] + BENCH + \
               ['BenchAve', 'FPU_FFT', 'FPU_KWhet', 'FPU_Matrix', 'FPUAve'] + COLOR + ['ColorAve']
        print('name,' + ','.join(keys))
        for name, r in refs.items():
            print('"%s",' % name + ','.join(r[k] if isinstance(r[k], str) else '%.3f' % r[k] for k in keys))
        return 0
    if len(argv) >= 2 and argv[0] == 'csv':
        dump(argv[1:])
        return 0
    if len(argv) >= 3 and argv[0] == 'table':
        refs = [n for n in os.environ.get('REFS', 'Mac Quadra 650,Mac Quadra 840AV,iMac 8.5.1 3:2').split(',') if n]
        table(argv[1], argv[2:], refs)
        return 0
    print(__doc__)
    return 1

if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
