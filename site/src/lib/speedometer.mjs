// Copyright (C) 2026  Jonathan Pepin
// SPDX-License-Identifier: GPL-3.0-or-later

// Use the published ratios. Dividing the rounded ratings again loses precision.
export const metrics = ['CPU', 'Disk', 'Benchmark Mix', 'FPU', 'Colour'];
const cells = line => line.split('|').slice(1,-1).map(s => s.trim());

export function speedometer(source) {
  const section = source.split('### Speedometer 4 against period machines,')[1]?.split('\n### Summary')[0];
  if (!section) throw Error('Missing Speedometer comparison');
  return ['7.5.5','8.1','8.6','9.2.2'].map((version, index) => {
    const part = section.split('\n#### ')[index + 1];
    const engine = index < 2 ? '68K' : 'PowerPC';
    const reference = index < 2 ? 'Quadra 650' : 'iMac G3';
    if (!part?.startsWith((index ? 'Mac OS ' : 'System ') + version + ', ' + engine.replace('K','k')) ||
        !part.includes(index < 2 ? 'Against the Mac Quadra 650' : 'Against the iMac')) throw Error('Unexpected record for ' + version);
    const [ratings, ratios] = part.split('\nAgainst the ');
    if (!ratios.includes('| Environment | CPU | Disk | BenchAve | FPUAve | ColorAve |')) throw Error('Unexpected metrics');
    const raw = ratings.split('\n').filter(line => line.startsWith('| ')).map(cells);
    const rows = ratios.split('\n').filter(line => line.includes('| ×')).map(line => {
      const [name, ...values] = cells(line);
      const record = raw.find(r => r[0] === name);
      const scores = values.map(value => Number(value.replace(/^×/,'')));
      if (record?.length !== 12 || scores.length !== metrics.length || !scores.every(n => n > 0 && Number.isFinite(n))) {
        throw Error('Invalid Speedometer row ' + name);
      }
      const host = name.includes('Pi 4') ? 'pi' : 'mac';
      const peer = !name.startsWith('Okapia');
      const jit = /translator|JIT/.test(name);
      const label = peer ? name.replace(' upstream','') : 'Okapia · ' + (jit ? 'JIT' : 'Interpreter');
      return { host, peer, jit, label, scores, cpu:Number(record[2]), limited:record.at(-1).includes('‡'),
        disk:record[4].match(/\((\d\/\d)\)/)?.[1] };
    });
    for (const host of ['mac','pi']) for (const jit of [false,true]) {
      if (rows.filter(r => !r.peer && r.host === host && r.jit === jit && r.cpu > 0).length !== 1) {
        throw Error('Missing or duplicate Okapia measurement for ' + version);
      }
    }
    return { version, engine, reference, rows };
  });
}
