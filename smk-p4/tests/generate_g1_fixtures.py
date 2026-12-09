import math
import random
import struct
import sys
import wave
from pathlib import Path

out = Path(sys.argv[1])
reference_only = len(sys.argv) > 2 and sys.argv[2] == '--reference-only'
out.mkdir(exist_ok=True, parents=True)
for name, channels in (("reference-c4", 1), ("reference-stereo", 2)):
    rate = 22050
    count = rate // 2
    pcm = []
    for index in range(count):
        phase = index / rate
        envelope = min(1, index / 200, (count - index - 1) / 200)
        if channels == 1:
            pcm.append(round(19000 * envelope * math.sin(math.tau * 261.625565 * phase)))
        else:
            pcm.extend((
                round(18000 * envelope * math.sin(math.tau * 293.665 * phase)),
                round(9000 * envelope * math.sin(math.tau * 440 * phase)),
            ))
    with wave.open(str(out / f"{name}.wav"), "wb") as f:
        f.setparams((channels, 2, rate, count, "NONE", "not compressed"))
        f.writeframes(struct.pack(f"<{len(pcm)}h", *pcm))

if reference_only:
    sys.exit(0)

rng = random.Random(20261207)
frames = 1024
values = {
    "impulse": (48000, 1, [0] * 128 + [30000] + [0] * (frames - 129)),
    "sine": (44100, 1, [int(20000 * math.sin(math.tau * 440 * i / 44100)) for i in range(frames)]),
    "ramp": (22050, 1, [i * 32 - 16000 for i in range(frames)]),
    "noise": (48000, 1, [rng.randrange(-24000, 24000) for _ in range(frames)]),
    "percussion": (48000, 1, [int(26000 * math.sin(i * 0.21) * math.exp(-i / 130)) for i in range(frames)]),
    "stereo": (44100, 2, [v for _ in range(frames) for v in (12000, -6000)]),
}
for name, (rate, channels, pcm) in values.items():
    with wave.open(str(out / f"{name}.wav"), "wb") as f:
        f.setparams((channels, 2, rate, frames, "NONE", "not compressed"))
        f.writeframes(struct.pack(f"<{len(pcm)}h", *pcm))

ramp = (out / "ramp.wav").read_bytes()
chunks = ramp[36:] + b"JUNK\x01\0\0\0a\0" + ramp[12:36]
odd = b"RIFF" + struct.pack("<I", len(chunks) + 4) + b"WAVE" + chunks
(out / "odd-order.wav").write_bytes(odd)
(out / "truncated.wav").write_bytes(ramp[:-1])
(out / "wrong-align.wav").write_bytes(ramp[:32] + b"\x03" + ramp[33:])
(out / "wrong-format.wav").write_bytes(ramp[:20] + b"\x03" + ramp[21:])
(out / "empty.wav").write_bytes(ramp[:4] + struct.pack("<I", 36) + ramp[8:40] + bytes(4))
(out / "bad-size.wav").write_bytes(ramp[:40] + b"\xff\xff\xff\xff" + ramp[44:])
