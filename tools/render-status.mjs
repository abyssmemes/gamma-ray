// Read-only status for the technology review. No demo, build or assets.
import { readFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';

const count = [12, 11, 7];
export function report(markdown) {
  const rows = new Map();
  let phase = -1;
  for (const line of markdown.split(/\r?\n/)) {
    if (line.startsWith('## ')) phase = Number(/^## P([012]) · /.exec(line)?.[1] ?? -1);
    if (phase < 0 || !/^\| \d\d \|/.test(line)) continue;
    const [, number, name, state, detail] = line.split('|').map(s => s.trim());
    const id = 'P' + phase + '-' + number;
    if (!name || !detail || !Number(number) || Number(number) > count[phase] || rows.has(id))
      throw Error('Ошибка строки ' + id);
    const status = state === 'Открыто' ? 'open' : state === 'Частично' ? 'partial' :
      /^Проверено в (Horizon|Horizon и SDK|галерее|R4)$/.test(state) ? 'tested' :
      state === 'Реализовано, нужна визуальная проверка' ? 'visual' : null;
    if (!status) throw Error('Неизвестный статус ' + id + ' «' + state + '»');
    rows.set(id, { id, name, status, detail });
  }
  const items = [...rows.values()];
  if (items.length !== count.reduce((a, b) => a + b)) throw Error('Неполный перечень P0–P2');
  const totals = { tested: 0, partial: 0, open: 0, visual: 0 };
  for (const row of items) totals[row.status]++;
  return { totals, items, implementationPending: totals.open + totals.partial };
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const data = report(readFileSync(new URL('../design/render-upgrade.md', import.meta.url), 'utf8'));
  if (process.argv.includes('--json')) console.log(JSON.stringify(data, null, 2));
  else {
    const { tested, open, partial, visual } = data.totals;
    console.log('Проверено на стендах ' + tested + ', частично ' + partial +
      ', открыто ' + open + ', ждут визуальной проверки ' + visual);
    for (const item of data.items)
      if (item.status === 'partial' || item.status === 'open')
        console.log(item.id, item.status === 'open' ? '○' : '◐', item.name);
    console.log(data.implementationPending ?
      'До сборки сцен остаются незавершённые технологии.' :
      'Перечень готов к независимой проверке кода и результатов тестов.');
  }
  if (process.argv.includes('--check') && data.implementationPending) process.exitCode = 2;
}
