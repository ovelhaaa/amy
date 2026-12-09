import struct
import sys
import wave
from pathlib import Path

folder = Path(sys.argv[1])
assert (folder / "REC_0001.WAV").read_bytes() == b"existing recording"
assert (folder / "REC_0002.TMP").read_bytes() == b"interrupted export"
for index in (3, 4):
    path = folder / f"REC_{index:04d}.WAV"
    data = path.read_bytes()
    assert data[:4] == b"RIFF" and data[8:12] == b"WAVE"
    assert struct.unpack_from("<I", data, 4)[0] == len(data) - 8
    assert data[12:16] == b"fmt " and data[36:40] == b"data"
    assert struct.unpack_from("<IHHIIHH", data, 16) == (16, 1, 1, 48000, 96000, 2, 16)
    assert struct.unpack_from("<I", data, 40)[0] == 128
    with wave.open(str(path)) as audio:
        assert audio.getparams()[:4] == (1, 2, 48000, 64)
        assert audio.getnframes() / audio.getframerate() == 64 / 48000
        assert audio.readframes(65) == struct.pack("<hh", -32768, 32767) * 32
print("PASS: independent RIFF/WAVE decoding and bit-exact early-stop PCM")
