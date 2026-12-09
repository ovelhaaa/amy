export const maximumFrames = 2_880_000;

export function readWav(buffer, name) {
  const d = new DataView(buffer);
  const tag = i => String.fromCharCode(...new Uint8Array(buffer, i, 4));
  if (d.byteLength < 12 || tag(0) !== "RIFF" || tag(8) !== "WAVE") throw Error("WAV RIFF inválido.");
  let fmt, data;
  const end = d.getUint32(4, true) + 8;
  if (end > d.byteLength) throw Error("WAV truncado.");
  for (let i = 12; i + 8 <= end;) {
    const size = d.getUint32(i + 4, true), at = i + 8;
    if (at + size > end) throw Error("Chunk WAV truncado.");
    if (tag(i) === "fmt " && size >= 16) fmt = at;
    if (tag(i) === "data" && data === undefined) data = [at, size];
    i = at + size + (size & 1);
  }
  if (!fmt || !data) throw Error("Chunks fmt/data ausentes.");
  const channels = d.getUint16(fmt + 2, true), rate = d.getUint32(fmt + 4, true);
  const align = channels * 2, frames = data[1] / align;
  if (d.getUint16(fmt, true) !== 1 || d.getUint16(fmt + 14, true) !== 16 ||
      d.getUint16(fmt + 12, true) !== align || ![1, 2].includes(channels) ||
      rate < 8000 || rate > 96000 || !Number.isInteger(frames) || frames < 1 || frames > maximumFrames)
    throw Error("Use WAV PCM16 mono/estéreo, 8–96 kHz, até 2.880.000 frames.");
  const pcm = new Int16Array(frames * channels);
  for (let i = 0; i < pcm.length; ++i) pcm[i] = d.getInt16(data[0] + 2 * i, true);
  return {pcm, rate, channels, frames, name};
}

export function demoSample(kind, name) {
  const rate = 48000, frames = rate * 3, channels = kind === "harmonic" ? 2 : 1;
  const pcm = new Int16Array(frames * channels);
  let seed = 194, filtered = 0;
  for (let i = 0; i < frames; ++i) {
    const t = i / rate, a = 2 * Math.PI * 261.625565 * t;
    seed ^= seed << 13; seed ^= seed >>> 17; seed ^= seed << 5;
    filtered += .16 * ((seed >>> 0) / 2147483648 - 1 - filtered);
    let l;
    if (kind === "choir") l = .45 * Math.sin(a) + .20 * Math.sin(a * 2.001) +
      .13 * Math.sin(a * 3) * Math.sin(t * 3) + .1 * Math.sin(a * 5.002);
    else if (kind === "harmonic") {
      l = .55 * Math.sin(a) + .25 * Math.sin(2 * a);
      pcm[i * 2 + 1] = 32767 * (.45 * Math.sin(a + Math.sin(t * 3)) + .3 * Math.sin(3 * a));
    } else if (kind === "pulse") l = (.64 * Math.sin(a * .25) + .35 * filtered) * Math.exp(-18 * (t % .37));
    else l = filtered;
    pcm[i * channels] = 32767 * l;
  }
  return {pcm, rate, channels, frames, name};
}

export function encodeWav(samples, count, rate) {
  const bytes = new ArrayBuffer(44 + count * 2);
  const d = new DataView(bytes);
  const tag = (at, s) => [...s].forEach((c, i) => d.setUint8(at + i, c.charCodeAt()));
  tag(0, "RIFF"); d.setUint32(4, 36 + count * 2, true); tag(8, "WAVE");
  tag(12, "fmt "); d.setUint32(16, 16, true); d.setUint16(20, 1, true);
  d.setUint16(22, 2, true); d.setUint32(24, rate, true); d.setUint32(28, 4 * rate, true);
  d.setUint16(32, 4, true); d.setUint16(34, 16, true); tag(36, "data"); d.setUint32(40, count * 2, true);
  for (let i = 0; i < count; ++i)
    d.setInt16(44 + 2 * i, Math.trunc(Math.max(-32768, Math.min(32767, 32768 * samples[i]))), true);
  return new Blob([bytes], {type: "audio/wav"});
}
