// Node backend: the same host, driven over stdin/stdout by the native player.
// Request:  u8 kind, i32 number, u32 lengthA, u32 lengthB, A, B (UTF-8)
// Response: i32 result, i32 chosen, u32 errorLength, u32 pixelLength, u32 soundCount,
//           error (UTF-8), pixels, sounds (float64)
import { readSync, writeSync } from 'node:fs';
import './host.js';

// stdout carries the protocol; game logging goes to stderr.
for (const name of ['log', 'info', 'debug', 'warn']) console[name] = console.error;

const W = 160,
  H = 144;
// JS version of the native __pl_draw blit (patched engine draw()).
globalThis.__pl_draw = (pixels, pattern, x, y, col1, col2) => {
  for (let row = 0; row < 8; row++) {
    const py = y + row;
    if (py < 0 || py >= H) continue;
    const bits = pattern[row];
    for (let bit = 0; bit < 8; bit++) {
      const px = x + bit;
      if (px < 0 || px >= W) continue;
      if (bits & (128 >> bit)) pixels[py * W + px] = col1;
      else if (col2 >= 0) pixels[py * W + px] = col2;
    }
  }
};

function read(length) {
  const buffer = Buffer.alloc(length);
  for (let offset = 0; offset < length; ) {
    let count;
    try {
      count = readSync(0, buffer, offset, length - offset, null);
    } catch (error) {
      if (error.code === 'EAGAIN') continue;
      throw error;
    }
    if (count === 0) process.exit(0);
    offset += count;
  }
  return buffer;
}

function write(buffer) {
  for (let offset = 0; offset < buffer.length; )
    offset += writeSync(1, buffer, offset, buffer.length - offset);
}

const playload = globalThis.playload;
const bytes = (view) => (view ? Buffer.from(view.buffer, view.byteOffset, view.byteLength) : Buffer.alloc(0));

for (;;) {
  const head = read(13);
  const kind = String.fromCharCode(head[0]),
    number = head.readInt32LE(1);
  const a = read(head.readUInt32LE(5)).toString(),
    b = read(head.readUInt32LE(9)).toString();
  let result,
    error = '';
  try {
    result = playload.request(kind, number, a, b);
  } catch (thrown) {
    result = -1;
    error = playload.errorText(thrown);
  }
  const message = Buffer.from(error),
    pixels = result < 0 ? Buffer.alloc(0) : bytes(playload.out),
    sounds = result < 0 ? Buffer.alloc(0) : bytes(playload.snd);
  playload.snd = null;
  const header = Buffer.alloc(20);
  header.writeInt32LE(result | 0, 0);
  header.writeInt32LE(playload.chosen | 0, 4);
  header.writeUInt32LE(message.length, 8);
  header.writeUInt32LE(pixels.length, 12);
  header.writeUInt32LE(sounds.length / 8, 16);
  write(Buffer.concat([header, message, pixels, sounds]));
}
