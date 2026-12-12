#!/usr/bin/env python3
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: GPL-3.0-or-later
"""Name the samples of a Pi kernel built with OKAPIA_PROFILE.

usage: pi-profile.py <serial log> <kernel8.elf> [--block N | --test NAME] [--top N] [--blocks]
       pi-profile.py <serial log> --list

The board sends a report on the serial port each time a Macintosh stops
(src/hosts/circle/profile_circle.h):

  OKAPIA-PROFILE BEGIN <why> hz=... seconds=... samples=... masked=... ...
  P cycles=... inst=... brmiss=...  core 0's performance counters over the report
  S <address> <count>       a sampled address and its samples
  M <perf map line>         a translated block a sample fell in, or "# flush"
  OKAPIA-PROFILE END

This takes the last report in the log (--block N for another, 1 the first),
names each address from the ELF of the kernel that ran (the same build, or the
names are wrong) or from the PowerPC translator's perf map (patch 0061), and
prints where the time went: by function or translated block, and the
translated blocks gathered by the guest routine they belong to (--blocks
lists the blocks themselves).
"""
import argparse
import bisect
import collections
import os
import re
import shutil
import subprocess
import sys


def read_reports(path):
    reports, current = [], None
    with open(path, 'rb') as f:
        for raw in f:
            line = raw.decode('latin-1').strip('\r\n')    # Circle's serial port sends "\n\r"
            if 'OKAPIA-PROFILE BEGIN' in line:
                head = line[line.index('OKAPIA-PROFILE BEGIN') + len('OKAPIA-PROFILE BEGIN'):].split()
                current = {'why': head[0] if head else '?', 'fields': dict(
                    kv.split('=', 1) for kv in head[1:] if '=' in kv), 'samples': [], 'map': [], 'pairs': [], 'pmu': {},
                           'complete': False}
                reports.append(current)
            elif current is not None and line.startswith('OKAPIA-PROFILE END'):
                current['complete'] = True
                current = None
            elif current is not None and line.startswith('S '):
                parts = line.split()
                if len(parts) == 3:
                    current['samples'].append((int(parts[1], 16), int(parts[2])))
            elif current is not None and line.startswith('L '):
                parts = line.split()
                if len(parts) == 4:
                    current['pairs'].append((int(parts[1], 16), int(parts[2], 16), int(parts[3])))
            elif current is not None and line.startswith('P '):
                current['pmu'] = dict((kv.split('=', 1)[0], int(kv.split('=', 1)[1]))
                                      for kv in line.split()[1:] if '=' in kv)
            elif current is not None and line.startswith('M '):
                current['map'].append(line[2:])
    return reports


def tool(name):
    for candidate in ('aarch64-none-elf-' + name, 'llvm-' + name, name):
        if shutil.which(candidate):
            return candidate
    sys.exit('pi-profile: no %s (. scripts/env.sh puts the ARM toolchain on the PATH)' % name)


def kernel_symbols(elf):
    out = subprocess.run([tool('nm'), '-n', '--defined-only', elf], capture_output=True, text=True,
                         check=True).stdout
    addrs, names = [], []
    for line in out.splitlines():
        parts = line.split(None, 2)
        if len(parts) == 3 and parts[1] in 'tTwW':
            addrs.append(int(parts[0], 16))
            names.append(parts[2])
    end = max(addrs) + 0x1000 if addrs else 0
    for line in out.splitlines():
        parts = line.split(None, 2)
        if len(parts) == 3 and parts[2] in ('_etext', 'etext', '__etext'):
            end = int(parts[0], 16)
    # The PowerPC half's names are renamed ppc__<mangled> (src/kernel/Makefile),
    # which c++filt does not take: demangle the rest and say which half
    plain = [n[5:] if n.startswith('ppc__') else n for n in names]
    demangled = subprocess.run([tool('c++filt')], input='\n'.join(plain), capture_output=True, text=True,
                               check=True).stdout.splitlines()
    if len(demangled) == len(names):
        names = [('[ppc] ' if n.startswith('ppc__') else '') + d for n, d in zip(names, demangled)]
    return addrs, names, end


def perf_map(lines):
    """The blocks, how many flushes there were, and the lines written more than once."""
    blocks, flushes, repeats = [], 0, []
    for line in lines:
        if '\t#' in line:                # written that many times by the translator
            line, _, n = line.partition('\t#')
            repeats.append((int(n) if n.isdigit() else 1, line))
        if line.startswith('#'):
            if 'flush' in line:
                flushes += 1
            continue
        parts = line.split(None, 2)
        if len(parts) == 3:
            blocks.append((int(parts[0], 16), int(parts[1], 16), parts[2], flushes))
    blocks.sort()
    return blocks, flushes, sorted(repeats, reverse=True)


def routine_of(block_name):
    # ppc_<guest PC>_<instructions>_<routine> (patch 0061)
    m = re.match(r'ppc_[0-9a-f]+_\d+_(.*)$', block_name)
    if not m:
        return block_name
    return re.sub(r'\+[0-9a-fx]+$', '', m.group(1)) or '?'


def pmu_line(p):
    """The counters as rates: instructions per cycle, then events per thousand instructions."""
    if not p.get('cycles') or not p.get('inst'):
        return 'no counters'
    k = p['inst'] / 1000.0
    out = 'IPC %.2f' % (p['inst'] / p['cycles'])
    for name, label in (('brmiss', 'mispredicts'), ('l1irefill', 'L1I refills'), ('l1drefill', 'L1D refills'),
                        ('l2refill', 'L2 refills')):
        if name in p:
            out += ', %s %.2f' % (label, p[name] / k)
    if p.get('br'):
        out += ' /kinst; %.1f %% of branches mispredicted' % (100.0 * p.get('brmiss', 0) / p['br'])
    if 'rdcalls' in p:
        out += '; card: %d reads (%d sectors, %d ms), %d writes (%d sectors, %d ms)' % (
            p['rdcalls'], p['rdsectors'], p['rdms'], p['wrcalls'], p['wrsectors'], p['wrms'])
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('log')
    ap.add_argument('elf', nargs='?')
    ap.add_argument('--block', type=int, default=0, help='which report, 1 the first (default: the last)')
    ap.add_argument('--test', help='the last report named after this OkapiaBench test (ProfileMark)')
    ap.add_argument('--list', action='store_true', help='one line per report: name, time, counters')
    ap.add_argument('--top', type=int, default=40)
    ap.add_argument('--blocks', action='store_true', help='list translated blocks, not only routines')
    args = ap.parse_args()

    reports = read_reports(args.log)
    if not reports:
        sys.exit('pi-profile: no OKAPIA-PROFILE report in %s' % args.log)
    if args.list:
        for i, r in enumerate(reports, 1):
            print('%3d %-40s %8s s  %s' % (i, r['why'][:40], r['fields'].get('seconds', '?'), pmu_line(r['pmu'])))
        return
    if args.elf is None:
        sys.exit('pi-profile: the kernel8.elf that ran is needed to name the samples')
    if args.test:
        named = [r for r in reports if r['why'] == args.test or r['why'].startswith(args.test + '_')]
        if not named:
            sys.exit('pi-profile: no report named after %s' % args.test)
        report = named[-1]
    else:
        report = reports[args.block - 1] if args.block else reports[-1]
    f = report['fields']
    total = sum(c for _, c in report['samples'])
    print('report %d of %d (%s): %s s at %s Hz, %s samples, %s with IRQs masked, %s dropped, %s late%s'
          % (reports.index(report) + 1, len(reports), report['why'], f.get('seconds', '?'), f.get('hz', '?'),
             f.get('samples', total), f.get('masked', '?'), f.get('dropped', '?'), f.get('late', '?'),
             '' if report['complete'] else ' — INCOMPLETE, the log stops inside it'))
    if report['pmu']:
        print('core 0: ' + pmu_line(report['pmu']))
    if not total:
        return

    addrs, names, kernel_end = kernel_symbols(args.elf)
    blocks, flushes, repeats = perf_map(report['map'])
    starts = [b[0] for b in blocks]
    if flushes:
        print('the translator flushed %d time(s): a block is named from the last map that held its address' % flushes)

    by_name = collections.Counter()
    by_area = collections.Counter()
    by_routine = collections.Counter()
    for pc, count in report['samples']:
        i = bisect.bisect_right(starts, pc) - 1
        # the last generation that covers pc: walk back over blocks starting at or before it
        hit = None
        while i >= 0 and pc - starts[i] < 0x10000:
            start, size, name, gen = blocks[i]
            if start <= pc < start + size and (hit is None or gen > hit[3]):
                hit = blocks[i]
            i -= 1
        if hit is not None:
            if hit[2] == 'thunks':
                by_name['[jit] thunks'] += count
                by_area['translator thunks'] += count
            else:
                by_name['[jit] ' + hit[2]] += count
                by_area['translated PowerPC'] += count
                by_routine[routine_of(hit[2])] += count
            continue
        k = bisect.bisect_right(addrs, pc) - 1
        if k >= 0 and pc < kernel_end:
            name = names[k]
            by_name[name] += count
            by_area['kernel: PowerPC half' if name.startswith('[ppc] ') else 'kernel: shared and 68k half'] += count
        else:
            by_name['? %x' % (pc & ~0xffff)] += count
            by_area['outside the kernel and the map'] += count

    def pct(n):
        return '%5.1f%%' % (100.0 * n / total)

    print('\nby area')
    for name, n in by_area.most_common():
        print('  %s %7d  %s' % (pct(n), n, name))
    shown = collections.Counter({k: v for k, v in by_name.items() if args.blocks or not k.startswith('[jit] ppc_')})
    print('\ntop %d functions%s' % (args.top, ' and blocks' if args.blocks else ' (translated blocks: below, by routine)'))
    for name, n in shown.most_common(args.top):
        print('  %s %7d  %s' % (pct(n), n, name))
    by_caller = callers(report, addrs, names)
    if by_caller:
        print('\ncallers of the string functions (samples inside them, by caller)')
        for (callee, caller), n in by_caller.most_common(args.top):
            print('  %s %7d  %-8s <- %s' % (pct(n), n, callee, caller))
    if repeats:
        lines, distinct = f.get('maplines'), f.get('mapdistinct')
        print('\nblocks translated again and again%s' % (
            ' (%s map lines written, %s distinct)' % (lines, distinct) if lines else ''))
        for times, line in repeats[:15]:
            print('  %8d x  %s' % (times, line))
    if by_routine:
        print('\ntop %d guest routines, translated code' % args.top)
        for name, n in by_routine.most_common(args.top):
            print('  %s %7d  %s' % (pct(n), n, name))


def callers(report, addrs, names):
    """Who called the string functions the samples fell in (the L lines)."""
    def name_of(pc):
        k = bisect.bisect_right(addrs, pc) - 1
        return names[k] if k >= 0 else '?'
    by = collections.Counter()
    for pc, lr, count in report['pairs']:
        callee = name_of(pc)
        if callee in ('memcmp', 'memcpy', 'memmove', 'memset'):
            by[(callee, name_of(lr))] += count
    return by


if __name__ == '__main__':
    main()
