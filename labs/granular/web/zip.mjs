// Stored ZIP entries. WAV data is already PCM16 and this runs outside the worklet.
const table = Uint32Array.from({length: 256}, (_, value) => {
  for (let i = 0; i < 8; ++i) value = (value >>> 1) ^ ((value & 1) ? 0xedb88320 : 0);
  return value;
});

export async function zipFiles(files) {
  const bytes = [], directory = [];
  const encoder = new TextEncoder();
  let offset = 0, size = 0;
  for (const [filename, blob] of Object.entries(files)) {
    const name = encoder.encode(filename), data = new Uint8Array(await blob.arrayBuffer());
    let crc = 0xffffffff;
    for (const byte of data) crc = (crc >>> 8) ^ table[(crc ^ byte) & 255];
    crc ^= 0xffffffff;
    const local = new DataView(new ArrayBuffer(30));
    local.setUint32(0, 0x04034b50, true);
    local.setUint16(4, 20, true);
    local.setUint16(6, 0x800, true);
    local.setUint16(12, 33, true);
    local.setUint32(14, crc, true);
    local.setUint32(18, data.length, true);
    local.setUint32(22, data.length, true);
    local.setUint16(26, name.length, true);
    bytes.push(local.buffer, name, data);
    const entry = new DataView(new ArrayBuffer(46));
    entry.setUint32(0, 0x02014b50, true);
    entry.setUint16(4, 20, true);
    new Uint8Array(entry.buffer, 6, 26).set(new Uint8Array(local.buffer, 4, 26));
    entry.setUint32(42, offset, true);
    directory.push(entry.buffer, name);
    offset += local.byteLength + name.length + data.length;
    size += entry.byteLength + name.length;
  }
  const end = new DataView(new ArrayBuffer(22));
  end.setUint32(0, 0x06054b50, true);
  end.setUint16(8, directory.length / 2, true);
  end.setUint16(10, directory.length / 2, true);
  end.setUint32(12, size, true);
  end.setUint32(16, offset, true);
  return new Blob([...bytes, ...directory, end.buffer], {type: "application/zip"});
}
