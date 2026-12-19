// Node 22.6+ (use --experimental-strip-types on versions before 22.18).
import assert from 'node:assert/strict';
import { committedName, nameValidationHint } from '../entry/src/main/ets/ReceiverName.ts';

for (const initial of ['栖屏555', '栖屏', 'Office', '😀', '   ', '\t', '　', '']) {
  let current = initial;
  do {
    assert.doesNotThrow(() => nameValidationHint(current));
    if (current.trim() === '') {
      assert.equal(nameValidationHint(current), '');
      assert.equal(committedName(current), '栖屏');
    }
    if (!current) break;
    current = current.slice(0, -1);
  } while (true);
}

assert.equal(committedName('  栖屏555  '), '栖屏555');
assert.equal(committedName('x'.repeat(19) + '😀'), 'x'.repeat(19));
assert.equal(committedName('A'.repeat(22)), 'A'.repeat(20));
for (const invalid of ['a.b', 'a\nb', 'a\0b', 'a\x7fb']) assert.match(nameValidationHint(invalid), /控制字符/);
assert.equal(nameValidationHint('屏'.repeat(16) + 'ab'), '');
assert.match(nameValidationHint('屏'.repeat(17)), /50/);

// Compare the production byte budget with the runtime's UTF-8 byte length.
let cases = 0;
for (let c = 0; c <= 20; ++c) {
  for (let d = 0; d <= 20 - c; ++d) {
    for (let e = 0; e <= 20 - c - d; ++e) {
      const value = '屏'.repeat(c) + 'ö'.repeat(d) + '🖥'.repeat(e) + 'a'.repeat(20 - c - d - e);
      assert.equal(nameValidationHint(value) === '', Buffer.byteLength(value,'utf8') <= 50);
      cases++;
    }
  }
}
console.log('PASS deletion, blank default, name preservation, DNS restrictions and ' + cases + ' UTF-8 cases');
