"""Offline C++ renderer driver with PCM16 WAV I/O and reproducible JSON scenarios."""
import argparse
from array import array
import copy
import hashlib
import itertools
import json
import math
from pathlib import Path
import random
import subprocess
import sys
import tempfile
import wave

HERE = Path(__file__).resolve().parent
PRESETS = {p["name"]: p for p in json.loads((HERE / "web/presets.json").read_text(encoding="utf-8"))}
MAX_FRAMES = 2_880_000


def sha(data):
    return hashlib.sha256(data).hexdigest()


def write_wav(path, pcm, rate, channels):
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as out:
        out.setparams((channels, 2, rate, 0, "NONE", "not compressed"))
        out.writeframes(pcm)


def source(path):
    with wave.open(str(path), "rb") as f:
        n = f.getnframes()
        if (not 1 <= n <= MAX_FRAMES or f.getsampwidth() != 2 or f.getnchannels() not in (1, 2)
                or not 8000 <= f.getframerate() <= 96000):
            raise ValueError("Use um WAV PCM16 mono/estéreo, 8–96 kHz, até 2.880.000 frames")
        pcm = f.readframes(n)
        if len(pcm) != n * 2 * f.getnchannels():
            raise ValueError("WAV truncado")
        return pcm, f.getframerate(), f.getnchannels()


def synthetic(path, kind, rate=48000):
    rng = random.Random(194)
    channels = 2 if kind == "stereo" else 1
    pcm = array("h")
    smooth = 0
    for index in range(rate * 2):
        t = index / rate
        phase = math.tau * 261.625565 * t
        smooth += .12 * (rng.uniform(-1, 1) - smooth)
        if kind == "sine":
            l = .86 * math.sin(phase)
        elif kind == "seam":
            l = .83 * (2 * index / (rate * 2 - 1) - 1)
        elif kind == "coherent":
            l = .98
        elif kind == "impulse":
            l = .99 if index % 503 == 0 else 0
        elif kind == "noise":
            l = smooth
        elif kind == "percussion":
            l = (.65 * math.sin(phase / 4) + .3 * smooth) * math.exp(-30 * (t % .18))
        else:
            l = .53 * math.sin(phase) + .2 * math.sin(2.003 * phase) + .13 * math.sin(5 * phase) * math.sin(4 * t)
        pcm.append(int(32767 * l))
        if channels == 2:
            pcm.append(int(32767 * (.5 * math.sin(phase + 2 * math.sin(t)) + .27 * math.sin(3 * phase))))
    write_wav(path, pcm.tobytes(), rate, channels)


def scenario(config, rate, length):
    base = PRESETS[config["preset"]]["parameters"] if config.get("preset") else {}
    params = {**base, **config.get("parameters", {})}
    commands = [(0, "seed", (config.get("seed", 73),))]
    for key, value in params.items():
        if str(int(key)) != str(key) or not 0 <= int(key) <= 24 or not math.isfinite(value):
            raise ValueError(f"Parâmetro inválido {key}")
        commands.append((0, "param", (key, value)))
    if "region" in config:
        begin, end = config["region"]
        if not (isinstance(begin, int) and isinstance(end, int) and 0 <= begin <= end <= 1000):
            raise ValueError("Região deve conter dois inteiros de 0 a 1000")
        commands.append((0, "region", (begin * (length - 1) // 1000, 1 + end * (length - 1) // 1000)))
    events = config.get("events")
    if events is None:
        notes = config.get("notes", [60])
        events = [[0, "on", i, 0, pitch, 110] for i, pitch in enumerate(notes)]
        events += [[config["seconds"] * .75, "off", i] for i in range(len(notes))]
    sizes = {"param": 2, "on": 4, "off": 1, "bend": 2, "bend_channel": 2, "sustain": 2, "region": 2, "panic": 0, "state": 0}
    for seconds, action, *args in events:
        if action not in sizes or len(args) != sizes[action] or not 0 <= seconds <= config["seconds"]:
            raise ValueError(f"Evento inválido {action}")
        if not all(isinstance(arg, (int, float)) and math.isfinite(arg) for arg in args):
            raise ValueError(f"Argumentos inválidos em {action}")
        if action != "param" and not all(isinstance(arg, int) for arg in args):
            raise ValueError(f"Argumentos inteiros exigidos em {action}")
        commands.append((round(seconds * rate), action, args))
    return "".join(" ".join(map(str, (frame, action, *args))) + "\n"
                   for frame, action, args in sorted(commands, key=lambda command: command[0]))


def render(exe, source_path, out, config):
    rate, pool, emitters, root = (config.get(key, default) for key, default in
                                  (("rate", 48000), ("pool", 16), ("emitters", 4), ("root", 60)))
    seconds = config.get("seconds", 4)
    config = {**config, "seconds": seconds}
    if not 0 < seconds <= 180 or not 8000 <= rate <= 192000:
        raise ValueError("Duração até 180 s e taxa de saída de 8–192 kHz")
    pcm, source_rate, channels = source(source_path)
    commands = scenario(config, rate, len(pcm) // (channels * 2))
    with tempfile.TemporaryDirectory(prefix="p4my-g3-") as directory:
        raw, script, output = [Path(directory) / name for name in ("in.pcm", "events.txt", "out.f32")]
        raw.write_bytes(pcm)
        script.write_text(commands, encoding="ascii")
        command = [exe, raw, output, script, rate, source_rate, channels, root, pool, emitters, round(seconds * rate)]
        result = subprocess.run([str(arg) for arg in command], check=True, capture_output=True, text=True)
        rendered = array("f")
        rendered.frombytes(output.read_bytes())
    if sys.byteorder != "little":
        raise RuntimeError("A interface de PCM binário exige host little endian")
    audio = array("h", (int(max(-32768, min(32767, value * 32768))) for value in rendered)).tobytes()
    write_wav(out, audio, rate, 2)
    result = json.loads(result.stdout)
    fields = ("frames", "fired", "ended", "dropped", "clipped", "saturated", "rejected_notes", "active",
              "peak_active", "emitters", "peak", "power", "compensation", "scan_frame", "pool", "freeze")
    checkpoints = result.pop("checkpoints")
    result["metrics"] = dict(zip(fields, checkpoints[-1]))
    if len(checkpoints[-1]) > 16 + checkpoints[-1][7] * 7 + checkpoints[-1][9] * 8:
        labels = ("dropped_capacity", "dropped_fairness", "grain_frames", "guard_frames", "eligible",
                  "first_grain_max_frames", "first_contribution_max_frames", "peak_guard",
                  "minimum_guard", "estimated_energy", "observed_energy", "requested_density", "allocation")
        def telemetry(state):
            base = 16 + state[7] * 7
            end = base + 15 * state[9]
            voices = ("identity", "slot", "midi", "channel", "stage", "held", "envelope", "bend",
                      "grains", "fired", "grain_frames", "age_frames", "first_grain_frames",
                      "first_contribution_frames", "audible")
            return {**dict(zip(fields, state)), **dict(zip(labels, state[end:])),
                    "voices": [dict(zip(voices, state[i:i+15])) for i in range(base, end, 15)]}
        result["metrics"] = telemetry(checkpoints[-1])
        result["checkpoints"] = [telemetry(state) for state in checkpoints[:-1]]
    return {"source": source_path.name, "source_pcm_sha256": sha(pcm), "output": out.name, "pcm_sha256": sha(audio),
            "source_rate": source_rate, "channels": channels, "rate": rate, "pool": pool, "emitters": emitters,
            "config": config, "scenario": commands.splitlines(),
            "wav_sha256": sha(out.read_bytes()), "scenario_sha256": sha(commands.encode("ascii")), **result}


def fixture_cases():
    for name, preset in PRESETS.items():
        yield name.lower().replace(" ", "-"), "percussion" if name == "Fragmented Percussion" else "stereo", {
            "preset": name, "pool": preset["pool"], "notes": [60, 64, 67, 71], "seconds": 4
        }
    for name, source_name, controls in [
        ("isolated", "sine", {"1": 45, "2": .5, "16": 0}),
        ("triangle", "sine", {"11": 1}),
        ("trapezoid", "sine", {"11": 2}),
        ("scan-low", "stereo", {"4": -12, "6": .9}),
        ("scan-high", "stereo", {"4": 12, "6": .9}),
        ("freeze", "choir", {"20": 1, "1": 125}),
        ("drone", "choir", {"1": 275, "12": 600}),
        ("reverse", "percussion", {"9": 1}),
        ("jitter", "percussion", {"8": 1, "16": 2}),
        ("spray", "stereo", {"3": 1}),
        ("low-density", "sine", {"2": 2}),
        ("high-density", "sine", {"2": 80}),
        ("linear", "stereo", {"15": 0}),
        ("hermite", "stereo", {"15": 1}),
        ("fixed", "coherent", {"19": 0, "2": 75, "1": 250}),
        ("estimated", "coherent", {"19": 1, "2": 75, "1": 250}),
        ("measured", "coherent", {"19": 2, "2": 75, "1": 250}),
        ("saturated", "noise", {"2": 80, "1": 500, "16": 0}),
        ("impulse", "impulse", {"2": 40, "1": 250}),
    ]:
        chord = name in ("fixed", "estimated", "measured", "saturated")
        yield name, source_name, {"parameters": controls, "seed": 73, "seconds": 3, "pool": 8 if name == "saturated" else 16,
                                   "notes": [60, 64, 67, 71] if chord else [60], "emitters": 4 if chord else 1}


def batch(exe, directory, benchmark):
    directory.mkdir(parents=True, exist_ok=True)
    manifest = []
    kinds = ("sine", "coherent", "impulse", "noise", "percussion", "choir", "stereo")
    for kind in kinds:
        synthetic(directory / f"source-{kind}.wav", kind)
    if benchmark:
        # Each pool supports the same six scenarios, including an eight-note stress case.
        workloads = [(1, 0, 0, 10, 35, "sine"), (4, 0, 0, 65, 180, "stereo"),
                     (4, 1, 0, 65, 180, "stereo"), (4, 0, 1, 65, 180, "stereo"),
                     (4, 0, 2, 65, 180, "stereo"), (8, 1, 2, 80, 400, "stereo")]
        with tempfile.TemporaryDirectory(prefix="p4my-g3-bench-") as temp:
            for pool, (voices, cubic, window, density, size, kind) in itertools.product((8, 16, 32, 64), workloads):
                config = {"pool": pool, "emitters": voices, "seconds": 5,
                          "notes": [60 + i * 2 for i in range(voices)], "parameters":
                          {"1": size, "2": density, "11": window, "15": cubic}}
                name = f"{pool}-{voices}-{cubic}-{window}.wav"
                manifest.append(render(exe, directory / f"source-{kind}.wav", Path(temp) / name, config))
        for item in manifest:
            item["case"] = item.pop("output").removesuffix(".wav")
    else:
        for name, kind, config in fixture_cases():
            manifest.append(render(exe, directory / f"source-{kind}.wav", directory / f"{name}.wav", config))
        from comparisons import fixtures
        manifest.extend(fixtures(exe, directory))
    (directory / ("benchmark.json" if benchmark else "manifest.json")).write_text(
        json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", type=Path, required=True)
    sub = parser.add_subparsers(dest="mode", required=True)
    single = sub.add_parser("render")
    single.add_argument("input", type=Path)
    single.add_argument("output", type=Path)
    single.add_argument("--config", type=Path)
    single.add_argument("--preset", choices=PRESETS)
    for mode in ("fixtures", "benchmark"):
        sub.add_parser(mode).add_argument("directory", type=Path)
    args = parser.parse_args()
    try:
        if args.mode == "render":
            config = json.loads(args.config.read_text(encoding="utf-8-sig")) if args.config else {}
            if args.preset:
                config["preset"] = args.preset
            result = render(args.engine.resolve(), args.input, args.output, config)
            args.output.with_suffix(".json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
            print(json.dumps(result["metrics"]))
        else:
            batch(args.engine.resolve(), args.directory, args.mode == "benchmark")
    except (ValueError, OSError, TypeError, KeyError, wave.Error, subprocess.CalledProcessError) as error:
        parser.exit(2, f"{error}\n{getattr(error, 'stderr', '') or ''}")


if __name__ == "__main__":
    main()
