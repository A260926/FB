import {LineStream} from '../src';
import QUnit from 'qunit';

QUnit.module('LineStream', {
  beforeEach() {
    this.lineStream = new LineStream();
  }
});
QUnit.test('empty inputs produce no tokens', function(assert) {
  let data = false;

  this.lineStream.on('data', function() {
    data = true;
  });
  this.lineStream.push('');
  assert.ok(!data, 'no tokens were produced');
});
QUnit.test('splits on newlines', function(assert) {
  const lines = [];

  this.lineStream.on('data', function(line) {
    lines.push(line);
  });
  this.lineStream.push('#EXTM3U\nmovie.ts\n');

  assert.strictEqual(2, lines.length, 'two lines are ready');
  assert.strictEqual('#EXTM3U', lines.shift(), 'the first line is the first token');
  assert.strictEqual('movie.ts', lines.shift(), 'the second line is the second token');
});
QUnit.test('empty lines become empty strings', function(assert) {
  const lines = [];

  this.lineStream.on('data', function(line) {
    lines.push(line);
  });
  this.lineStream.push('\n\n');

  assert.strictEqual(2, lines.length, 'two lines are ready');
  assert.strictEqual('', lines.shift(), 'the first line is empty');
  assert.strictEqual('', lines.shift(), 'the second line is empty');
});
QUnit.test('handles lines broken across appends', function(assert) {
  const lines = [];

  this.lineStream.on('data', function(line) {
    lines.push(line);
  });
  this.lineStream.push('#EXTM');
  assert.strictEqual(0, lines.length, 'no lines are ready');

  this.lineStream.push('3U\nmovie.ts\n');
  assert.strictEqual(2, lines.length, 'two lines are ready');
  assert.strictEqual('#EXTM3U', lines.shift(), 'the first line is the first token');
  assert.strictEqual('movie.ts', lines.shift(), 'the second line is the second token');
});
QUnit.test('stops sending events after deregistering', function(assert) {
  const temporaryLines = [];
  const temporary = function(line) {
    temporaryLines.push(line);
  };
  const permanentLines = [];
  const permanent = function(line) {
    permanentLines.push(line);
  };

  this.lineStream.on('data', temporary);
  this.lineStream.on('data', permanent);
  this.lineStream.push('line one\n');
  assert.strictEqual(
    temporaryLines.length,
    permanentLines.length,
    'both callbacks receive the event'
  );

  assert.ok(this.lineStream.off('data', temporary), 'a listener was removed');
  this.lineStream.push('line two\n');
  assert.strictEqual(1, temporaryLines.length, 'no new events are received');
  assert.strictEqual(2, permanentLines.length, 'new events are still received');
});

QUnit.test('ignores empty and non-string pushes', function(assert) {
  let count = 0;

  this.lineStream.on('data', function() {
    count++;
  });
  this.lineStream.push('');
  this.lineStream.push();
  this.lineStream.push(null);
  assert.strictEqual(0, count, 'no lines are delivered');

  this.lineStream.push('movie.ts\n');
  assert.strictEqual(1, count, 'real input is still delivered');
});

QUnit.test('keeps a trailing line buffered until its newline', function(assert) {
  const lines = [];

  this.lineStream.on('data', function(line) {
    lines.push(line);
  });
  this.lineStream.push('#EXTM3U\nmovie.ts');
  assert.deepEqual(lines, ['#EXTM3U'], 'only the terminated line is delivered');

  this.lineStream.push('?token=ab,cd\n');
  assert.deepEqual(lines, ['#EXTM3U', 'movie.ts?token=ab,cd'], 'the line is whole once its newline arrives');
});

QUnit.test('delivers each line in the push containing its newline', function(assert) {
  const lines = [];

  this.lineStream.on('data', function(line) {
    lines.push(line);
  });
  this.lineStream.push('a\nb');
  assert.deepEqual(lines, ['a'], 'b has no newline yet');
  this.lineStream.push('\nc');
  assert.deepEqual(lines, ['a', 'b'], 'b is delivered with the push carrying its newline');
  this.lineStream.push('\n');
  assert.deepEqual(lines, ['a', 'b', 'c'], 'c is delivered with the push carrying its newline');
});

QUnit.test('end() flushes a trailing line without a newline', function(assert) {
  const lines = [];

  this.lineStream.on('data', function(line) {
    lines.push(line);
  });
  this.lineStream.push('a\nb');
  this.lineStream.end();
  assert.deepEqual(lines, ['a', 'b'], 'the trailing line is flushed by end()');

  this.lineStream.end();
  assert.strictEqual(2, lines.length, 'end() is idempotent');
});

QUnit.test('end() is a no-op without buffered text', function(assert) {
  let count = 0;

  this.lineStream.on('data', function() {
    count++;
  });
  this.lineStream.end();
  this.lineStream.push('a\n');
  this.lineStream.end();
  assert.strictEqual(1, count, 'only the newline-terminated line fired');
});

QUnit.test('every cut point produces the same lines as one shot', function(assert) {
  const text = [
    '#EXTM3U',
    '#EXT-X-KEY:METHOD=AES-128,URI="k.bin",IV=0x0123456789ABCDEF0123456789ABCDEF',
    '#EXT-X-PART:DURATION=0.33,URI="seg0.part0.m4s",INDEPENDENT=YES',
    '#EXTINF:4.0,live',
    'seg0.m4s?token=ab,cd&exp=1765000000',
    ''
  ].join('\r\n');

  const oneShot = [];
  const oneShotStream = new LineStream();

  oneShotStream.on('data', (line) => oneShot.push(line));
  oneShotStream.push(text);

  for (let cut = 0; cut <= text.length; cut++) {
    const stream = new LineStream();
    const got = [];

    stream.on('data', (line) => got.push(line));
    stream.push(text.slice(0, cut));
    stream.push(text.slice(cut));
    assert.deepEqual(got, oneShot, `cut at ${cut} matches the one-shot lines`);
  }
});

QUnit.test('a cut between CR and LF does not split a line', function(assert) {
  const text = 'a.ts\r\nb.ts\r\n';
  const cr = text.indexOf('\r');
  const stream = new LineStream();
  const lines = [];

  stream.on('data', (line) => lines.push(line));
  stream.push(text.slice(0, cr + 1));
  assert.strictEqual(0, lines.length, 'a lone CR does not terminate the line');
  stream.push(text.slice(cr + 1));
  assert.deepEqual(lines, ['a.ts\r', 'b.ts\r'], 'the CR stays attached; only LF terminates a line');
});

QUnit.test('byte-by-byte input matches whole input', function(assert) {
  const text = '#EXTM3U\n#EXTINF:2,t\nmovie.ts\n';
  const oneShot = [];
  const oneShotStream = new LineStream();

  oneShotStream.on('data', (line) => oneShot.push(line));
  oneShotStream.push(text);

  const stream = new LineStream();
  const got = [];

  stream.on('data', (line) => got.push(line));
  text.split('').forEach((c) => stream.push(c));
  assert.deepEqual(got, oneShot, 'single-byte pushes reassemble the same lines');
});

