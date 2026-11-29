/* Test-only records for the offline viewer's actual normalisation and energy math. */
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const source = fs.readFileSync(path.join(__dirname, '../ui/soundscape.js'), 'utf8');
const context = vm.createContext({});
// Load the real pure functions without executing the browser lifecycle handlers.
vm.runInContext(source.split('// UI lifecycle:')[0], context);
const record = {
  cell_row: 10, cell_column: 20, end_unix: 1000, duration_sec: 10,
  levels_db: {A: 40, C: 40, Z: 40, latitude: 12.345678}, bands_db: Array(31).fill(40),
  device: 'test_device', session: 'a'.repeat(32), sequence: 1,
  calibration_status: 'profile_applied', latitude: 12.345678, token: 'test-only-sensitive'
};
context.fixture = record;
const cleaned = vm.runInContext('normalise(fixture)', context);
assert(!('latitude' in cleaned));
assert(!('token' in cleaned));
assert.deepEqual(Object.keys(cleaned.levels_db), ['A', 'C', 'Z']);
for (const mutation of [{cell_row: true}, {duration_sec: NaN}, {bands_db: []},
  {device: '<script>'}, {calibration_status: 'unknown'}, {levels_db: {A: 1e300, C: 50, Z: 50}}]) {
  context.fixture = {...record, ...mutation};
  assert.equal(vm.runInContext('normalise(fixture)', context), null);
}
context.input = [cleaned, {...cleaned, duration_sec: 30, levels_db: {A: 60, C: 60, Z: 60}, bands_db: Array(31).fill(60)}];
const cells = vm.runInContext('aggregate(input)', context);
assert.equal(cells.length, 1);
assert.equal(cells[0].count, 2);
const expected = 10 * Math.log10((10 * 10 ** 4 + 30 * 10 ** 6) / 40);
assert(Math.abs(cells[0].levels.A - expected) < 1e-10);
assert(Math.abs(cells[0].bands[0] - expected) < 1e-10);
assert.equal(cells[0].applied, 2);
context.cell = {row: 10, column: 20};
assert.equal(vm.runInContext('centre(cell).latitude', context), .021);
assert.equal(vm.runInContext('centre(cell).longitude', context), .041);
class Element {
  constructor() { this.attributes = {}; this.children = []; this.value = ''; }
  setAttribute(key, value) { this.attributes[key] = value; }
  toggleAttribute(key, force) { if (force) this.attributes[key] = ''; else delete this.attributes[key]; }
  append(child) { this.children.push(child); }
  replaceChildren() { this.children = []; }
  querySelector(selector) { return this[selector] ||= new Element(); }
}
const elements = {map: new Element(), empty: new Element(), metric: new Element()};
elements.map.attributes.hidden = '';
elements.metric.value = 'A';
context.document = {getElementById: id => elements[id], createElementNS: () => new Element()};
vm.runInContext('cells = aggregate(input); draw()', context);
assert(!('hidden' in elements.map.attributes), 'Loaded SVG cells must become visible');
assert.equal(elements.map.children.filter(n => n.attributes.role === 'button').length, 1);
vm.runInContext('cells = []; draw()', context);
assert('hidden' in elements.map.attributes, 'Empty maps must return to the empty state');
context.large = Array.from({length: 2001}, (_, i) => ({row: i, column: i}));
vm.runInContext('cells = large; draw()', context);
assert('hidden' in elements.map.attributes, 'Large cell sets require filters before drawing');
assert(elements.empty.querySelector('p').textContent.includes('2,000'));
console.log('Viewer regression checks passed: privacy, malformed input, energy averaging, coarse centres.');
