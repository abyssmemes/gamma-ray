// CoP, Advanced X-Ray 823d7af7. Reads only hdrNODES from unpacked level.ai files.
import { openSync, readSync, closeSync, fstatSync } from 'node:fs';
import { pathToFileURL } from 'node:url';

const limit = (1 << 23) - 1;
const f = Math.fround;
const usage = [
  'node check-ai.mjs --box 2000 2000 0.7',
  'node check-ai.mjs --map zaton/level.ai 0 0 --map jupiter/level.ai 2000 0',
  'После --box укажите размеры по X и Z и шаг сетки в метрах.',
  'После каждого --map укажите путь и сдвиги по X и Z в метрах.'
].join('\n');

export function grid(width, depth, step) {
  if (![width, depth, step].every(v => Number.isFinite(f(v)) && f(v) > 0))
    throw Error('Размеры и шаг сетки должны быть положительными числами.');
  // level_graph.cpp:37-40 and level_graph_inline.h:102-108, float32 math.
  const cells = extent => f(f(extent) / f(step));
  const dimension = v => Math.floor(f(f(cells(v) + f(0.001)) + 1.5));
  const last = v => Math.floor(f(cells(v) + 0.5));
  const nx = dimension(width), nz = dimension(depth);
  const maxXZ = last(width) * nz + last(depth);
  if (!Number.isSafeInteger(maxXZ)) throw Error('Слишком большой диапазон координат.');
  return { nx, nz, maxXZ, ok: maxXZ < limit && nx * nz <= limit };
}

export function readMap(path, dx, dz) {
  if (![dx, dz].every(Number.isFinite)) throw Error('Нужны два числовых сдвига.');
  const fd = openSync(path, 'r');
  try {
    const h = Buffer.alloc(56);
    if (readSync(fd, h, 0, h.length, 0) !== h.length) throw Error('Неполный заголовок ' + path);
    const version = h.readUInt32LE(0), count = h.readUInt32LE(4);
    if (version !== 10) throw Error(path + ' имеет версию ' + version + ', нужна XRAI 10.');
    // NodeCompressed = 12 + 2 + 2 + 2 + 5 bytes, pack(1).
    if (!count || fstatSync(fd).size < 56 + count * 23) throw Error('Нет полных данных узлов в ' + path);
    const step = h.readFloatLE(8);
    const x0 = h.readFloatLE(16) + dx, z0 = h.readFloatLE(24) + dz;
    const x1 = h.readFloatLE(28) + dx, z1 = h.readFloatLE(36) + dz;
    grid(x1 - x0, z1 - z0, step);
    return { path, x0, z0, x1, z1, step, count };
  } finally { closeSync(fd); }
}

export function combined(maps) {
  if (!maps.length || maps.some(m => m.step !== maps[0].step))
    throw Error('Для общей оценки нужны карты с одинаковым шагом.');
  const span = (lo, hi) => Math.max(...maps.map(m => m[hi])) - Math.min(...maps.map(m => m[lo]));
  const width = span('x0', 'x1'), depth = span('z0', 'z1');
  const count = maps.reduce((sum, m) => sum + m.count, 0);
  return { width, depth, step: maps[0].step, count };
}

function main(args) {
  if (args[0] === '--help') return console.log(usage);
  let data;
  if (args.length === 4 && args[0] === '--box') {
    const [, width, depth, step] = args.map(Number);
    data = { width, depth, step };
  } else {
    if (!args.length || args.length % 4) throw Error(usage);
    const maps = [];
    for (let i = 0; i < args.length; i += 4) {
      if (args[i] !== '--map') throw Error(usage);
      const map = readMap(args[i + 1], Number(args[i + 2]), Number(args[i + 3]));
      maps.push(map);
      console.log(map.path, 'X', [map.x0, map.x1], 'Z', [map.z0, map.z1], 'узлов', map.count);
    }
    data = combined(maps);
  }
  const { width, depth, step, count } = data;
  const { nx, nz, maxXZ, ok } = grid(width, depth, step);
  console.log('Границы X × Z', width.toFixed(2), '×', depth.toFixed(2), 'м, шаг', +step.toPrecision(7), 'м');
  console.log('Сетка', nx, '×', nz, 'ячеек. Индекс дальнего угла', maxXZ, '(требуется <', limit + ').');
  if (count) console.log('Сумма узлов до пересборки', count, '(ориентир до', limit + ').');
  const fits = ok && (!count || count <= limit);
  console.log(fits ? 'Оценка укладывается в 23 бита.' : 'Есть риск выхода за 23 бита.');
  if (!fits) process.exitCode = 1;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  try { main(process.argv.slice(2)); }
  catch (error) { console.error(error.message); process.exitCode = 2; }
}
