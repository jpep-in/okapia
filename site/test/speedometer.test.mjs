// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { speedometer } from '../src/lib/speedometer.mjs';
import { benchmarkCharts } from '../src/lib/benchmark-charts.mjs';

const read = path => readFileSync(new URL('../../docs/' + path, import.meta.url), 'utf8');
const source = read('contributing/benchmarks.md');
const systems = speedometer(source);
const charts = benchmarkCharts(read('using/benchmarks.md'));

test('homepage CPU comparisons retain their reference and timing limits', () => {
  for (const [i, reference, mac, pi] of [[0,'Quadra 650',251.2,28.1],[2,'iMac G3',20.4,2.9]]) {
    assert.equal(systems[i].reference,reference);
    const rows = systems[i].rows.filter(r => r.jit && !r.peer);
    assert.deepEqual(rows.map(r => [r.host,r.scores[0],r.limited]),[['mac',mac,true],['pi',pi,false]]);
  }
});

test('Pi JIT chart compares the same System and raw CPU ratings', () => {
  const chart = charts.get('pi-jit');
  systems.forEach(({version,rows}, i) => {
    const pi = rows.filter(r => r.host === 'pi');
    assert.ok(chart.rows[i].name.startsWith(version));
    assert.equal(chart.rows[i].after,Number((pi.find(r => r.jit).cpu / pi.find(r => !r.jit).cpu).toFixed(1)));
  });
});

test('keep missing comparisons and partial disk results visible', () => {
  const peers = systems[3].rows.filter(r => r.peer);
  assert.deepEqual(peers.map(r => [r.label,r.disk]),[['Blue, interpreter','2/3'],['Blue, JIT','1/3']]);
  assert.throws(() => speedometer(source.replace('×251.2','invalid')), /Invalid Speedometer/);
});
