// Copyright (C) 2026 Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later
const chartOptions = {
  'pi-jit': {
    title: 'PI 4 / CPU SPEED-UP', units: 'Relative to each System’s interpreter · longer is faster', step: 3, suffix: '×',
  },
  'pi-display': {
    title: 'PI 4 / QUICKDRAW', units: 'Speed-up over single-core rendering · longer is faster', step: 0.4, suffix: '×',
  },
  'pi-boot': {
    title: 'PI 4 / MAC OS 9.2.2', units: 'Seconds · shorter is faster', step: 10,
    comparison: 'time', summaryLabel: 'BOOT TO IDLE', summaryUnit: ' s',
  },
  'm4-68k': {
    title: 'APPLE M4 / 68K TRANSLATOR', units: 'Seconds · shorter is faster', step: 10,
    comparison: 'time', summaryLabel: 'TOTAL MEASURED TIME', summaryUnit: ' s',
  },
  'm3-ppc': {
    title: 'APPLE M3 / POWERPC TRANSLATOR', units: 'Speed-up over each System’s interpreter · longer is faster', step: 4, suffix: '×',
  },
  'ppc-systems': {
    title: 'APPLE M3 / POWERPC SYSTEMS', units: 'Time relative to Mac OS 8.6 · shorter is faster', step: 0.4,
  },
  'ppc-workloads': {
    title: 'APPLE M3 / APPLICATION WORKLOADS', units: 'Speed-up over each System’s interpreter · longer is faster', step: 3, suffix: '×',
  },
  'pi-quadra': {
    title: 'PI 4 / QUADRA 650 BASELINE', units: 'Speedometer score relative to the Quadra 650 · longer is faster', step: 2,
    comparison: 'score',
  },
  'pi-cpu': {
    title: 'PI 4 / 68K TRANSLATOR', units: 'Speedometer score · longer is faster', step: 10,
    comparison: 'score', highlightFirst: true,
  },
  'pi-fpu': {
    title: 'PI 4 / FLOATING POINT', units: 'Speedometer score · longer is faster', step: 2,
    comparison: 'score', summaryLabel: 'COMPUTED AVERAGE',
  },
  'm4-fpu': {
    title: 'APPLE M4 / FLOATING POINT', units: 'Guest ticks · shorter is faster', step: 10,
    comparison: 'time', summaryLabel: 'TOTAL · FIVE TESTS', summaryUnit: ' ticks',
  },
};

// The published Markdown tables carry the data for both the plots and raw numbers.
const sourceChart = /^<!-- benchmark-chart:([\w-]+) -->\s*\n((?:\|[^\n]+(?:\n|$))+)/gm;

export function benchmarkCharts(source) {
  const charts = new Map();
  for (const [, id, markdownTable] of source.matchAll(sourceChart)) {
    const options = chartOptions[id];
    if (!options || charts.has(id)) throw new Error('Invalid benchmark chart ID: ' + id);
    const [header, , ...body] = markdownTable.trim().split('\n')
      .map(line => line.trim().slice(1, -1).split('|').map(cell => cell.trim()));
    const rows = body.map(([name, beforeLabel, afterLabel]) => {
      const before = Number(beforeLabel);
      const after = Number(afterLabel);
      if (!name || !Number.isFinite(before) || !Number.isFinite(after) || before <= 0 || after <= 0) {
        throw new Error('Invalid benchmark row: ' + name);
      }
      return { name, before, after, beforeLabel, afterLabel };
    });
    const summary = options.summaryLabel ? rows.pop() : null;
    if (!rows.length) throw new Error('Missing benchmark rows: ' + id);
    const max = Math.max(...rows.flatMap(row => [row.before, row.after]));
    const steps = Math.ceil(max / options.step);
    charts.set(id, { ...options, rows, summary, steps, ceiling: steps * options.step, labels: header.slice(1, 3) });
  }
  return charts;
}
