import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, writeFileSync, unlinkSync, rmdirSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { grid, readMap, combined } from './check-ai.mjs';

test('Расчёт сетки и крайних индексов', () => {
  assert.deepEqual(grid(2000, 2000, 0.7), { nx: 2858, nz: 2858, maxXZ: 8168163, ok: true });
  assert.equal(grid(4000, 2000, 0.7).ok, false);
  assert.equal(grid(4095, 2047, 1).ok, false); // 2^23 - 1 reserved
  assert.equal(grid(4094, 2047, 1).ok, true);
  assert.throws(() => grid(100, 100, 0));
});

test('Чтение XRAI 10, сдвиги, границы, несовместимые форматы', () => {
  const dir = mkdtempSync(join(tmpdir(), 'axr-ai-'));
  const path = join(dir, 'level.ai');
  const b = Buffer.alloc(56 + 23);
  b.writeUInt32LE(10, 0);
  b.writeUInt32LE(1, 4);
  [1, 20, -500, -10, -200, 500, 10, 200].forEach((v, i) => b.writeFloatLE(v, 8 + i * 4));
  try {
    writeFileSync(path, b);
    const a = readMap(path, 0, 0), other = readMap(path, 1100, -50);
    assert.deepEqual(combined([a, other]), { width: 2100, depth: 450, step: 1, count: 2 });
    assert.throws(() => combined([a, { ...other, step: 2 }]), /шагом/);
    writeFileSync(path, b.subarray(0, 56));
    assert.throws(() => readMap(path, 0, 0), /узлов/);
    b.writeUInt32LE(9, 0);
    writeFileSync(path, b);
    assert.throws(() => readMap(path, 0, 0), /XRAI/);
  } finally {
    unlinkSync(path);
    rmdirSync(dir);
  }
});
