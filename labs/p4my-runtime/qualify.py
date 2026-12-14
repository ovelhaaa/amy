"""Run identical offline fixtures on the Native executable and the Node WASM runner."""
import argparse
import array
import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
RATE, BLOCK, CHANNELS = 48000, 256, 2


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def run(command, *arguments, capture=False):
    return subprocess.run([*command, *map(str, arguments)], check=True, text=True,
                          stdout=subprocess.PIPE if capture else None).stdout


def pcm(path, blocks):
    samples = array.array("h", path.read_bytes())
    if sys.byteorder != "little":
        samples.byteswap()
    assert len(samples) == blocks * BLOCK * CHANNELS, path
    return samples


def rms(samples):
    return math.sqrt(sum(x * x for x in samples) / len(samples))


def envelope(samples, gate):
    windows = [rms(samples[i:i + BLOCK]) for i in range(0, len(samples), BLOCK)]
    start, release = gate
    threshold = max(windows[start:release]) * 0.1
    if threshold == 0:
        return None
    attack = next(i - start for i in range(start, release) if windows[i] > threshold)
    last = max(i for i in range(start, len(windows)) if windows[i] > threshold)
    # Duration through the end of the last window above threshold after Note Off.
    return {"attackFrames": attack * BLOCK, "releaseFrames": max(0, last + 1 - release) * BLOCK,
            "releaseCensored": last == len(windows) - 1}


def compare_audio(native, wasm, gate):
    metrics = []
    for channel in range(CHANNELS):
        left, right = native[channel::2], wasm[channel::2]
        difference = [x - y for x, y in zip(left, right)]
        metrics.append({
            "nativePeak": max(map(abs, left)), "wasmPeak": max(map(abs, right)),
            "nativeRms": rms(left), "wasmRms": rms(right),
            "maxError": max(map(abs, difference)), "differenceRms": rms(difference),
            "differentSamples": sum(x != 0 for x in difference),
            "nativeEnvelope": envelope(left, gate), "wasmEnvelope": envelope(right, gate),
        })
    return metrics


def render(command, output, name, fixture, mute_control=False):
    root = output / name
    events = root.with_suffix(".events")
    audio = root.with_suffix(".s16le")
    trace = root.with_suffix(".jsonl")
    commands = [str(fixture["blocks"])]
    for block, op, *args in fixture["events"]:
        if mute_control and op == fixture["control"]:
            continue
        args = [*args, *([0] * (4 - len(args)))]
        commands.append(" ".join(map(str, (block, op, *args))))
    events.write_text("\n".join(commands) + "\n", encoding="ascii")
    run(command, "render", events, audio, trace)
    return pcm(audio, fixture["blocks"]), [json.loads(line) for line in trace.read_text().splitlines()]


def manifest(inventory, builds):
    profile, fx = inventory.pop("profile"), inventory.pop("fxDefaults")
    runtime = inventory.pop("runtime")
    keys = ("sampleRateHz", "blockFrames", "channels", "musicalVoices", "oscillatorsPerVoice",
            "admittedPatches", "romCompatibility")
    settings = ("chorusMode", "chorusDepth", "delayTimeMs", "delayFeedback", "delayMix", "reverbSize",
                "reverbMix", "masterTone", "eqLowDb", "eqMidDb", "eqHighDb", "bypassAll",
                "delayMode", "delayDivision")
    rom = hashlib.sha256((REPO / "src/patches.h").read_text().encode()).hexdigest()
    assert int(rom[:8], 16) == profile[-1], "factory ROM differs from preset compatibility"
    assert profile[:5] == [RATE, BLOCK, CHANNELS, 8, 8]
    assert profile[5] == len(inventory["patches"]) == 229
    assert runtime["maxOscillators"] == 64 and runtime["maxVoices"] == 8
    assert runtime["chorus"] == runtime["echo"] == runtime["reverb"] == 1
    commit = run(["git", "-C", REPO], "rev-parse", "HEAD", capture=True).strip()
    # Include actual source contents so local changes and untracked lab sources are identifiable.
    files = [p for root in (REPO / "src", REPO / "smk-p4/components/amy_runtime", HERE)
             for p in root.rglob("*") if p.is_file() and
             p.suffix in {".c", ".cpp", ".h", ".inc", ".cmake", ".py", ".json", ".txt"}]
    digest = hashlib.sha256()
    for path in sorted(files):
        digest.update(str(path.relative_to(REPO)).encode() + b"\0")
        digest.update(hashlib.sha256(path.read_bytes()).digest())
    toolchains = {name: (path.parent / "toolchain.txt").read_text().splitlines()
                  for name, path in builds.items()}
    return {
        "revision": commit, "sourceSha256": digest.hexdigest(), "romSha256": rom,
        "profile": dict(zip(keys, profile)), "fxDefaults": dict(zip(settings, fx)), **inventory,
        "runtime": {**runtime, "clock": "integer milliseconds from rendered frames"},
        "builds": {
            name: {
                "compiler": toolchains[name][:2],
                "compilerDriver": toolchains[name][5],
                "definitions": toolchains[name][2].split(";"),
                "dspOptions": toolchains[name][3].split(";"),
                "wasmLinkOptions": toolchains[name][4].split(";")
                                   if name == "wasm" else [],
                "binarySha256": hashlib.sha256((path.with_suffix(".wasm") if name == "wasm"
                                               else path).read_bytes()).hexdigest(),
            } for name, path in builds.items()
        },
    }


def qualify(native, wasm, output):
    output.mkdir(parents=True, exist_ok=True)
    builds = {"native": native.resolve(), "wasm": wasm.resolve()}
    commands = {"native": [builds["native"]], "wasm": ["node", builds["wasm"]]}
    inventories = [json.loads(run(command, "inventory", capture=True)) for command in commands.values()]
    assert inventories[0] == inventories[1], "compiled inventories differ"
    write_json(output / "manifest.json", manifest(inventories[0], builds))
    for target, command in commands.items():
        (output / target).mkdir(exist_ok=True)
        run(command, "lifecycle")

    codecs = {}
    for patch in (4, 135):
        records = {target: output / target / f"preset-{patch}.v2" for target in commands}
        for target, command in commands.items():
            run(command, "encode", patch, records[target])
        a, b = records.values()
        data = a.read_bytes()
        assert data == b.read_bytes(), f"V2 bytes differ for {patch}"
        for target, command in commands.items():
            peer = "wasm" if target == "native" else "native"
            run(command, "decode", patch, records[peer])
        codecs[patch] = {"mode": data[15], "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                         "crc": data[156:160][::-1].hex(), "crossDecode": True}

    scenarios = {}
    failures = []
    for name, fixture in json.loads((HERE / "fixtures.json").read_text()).items():
        rendered = {target: render(command, output / target, name, fixture)
                    for target, command in commands.items()}
        for target, (samples, trace) in rendered.items():
            assert len(trace) == fixture["blocks"], (target, name)
            for block, *expected in fixture["checkpoints"]:
                assert trace[block][:3] == expected, (target, name, block, trace[block], expected)
            if "edit" in fixture:
                block, field, value = fixture["edit"]
                assert trace[block][field] == value, (target, name, trace[block])
            if "control" in fixture:
                reference, _ = render(commands[target], output / target, name + "_reference", fixture, True)
                assert samples != reference, (target, name, "control had no audible effect")
                assert samples[:40 * BLOCK * CHANNELS] == reference[:40 * BLOCK * CHANNELS]
        (native_audio, native_trace), (wasm_audio, wasm_trace) = rendered.values()
        states_equal = all(a[:11] == b[:11] for a, b in zip(native_trace, wasm_trace))
        params_equal = all(
            x == y or (x is not None and y is not None and math.isclose(x, y, rel_tol=1e-6, abs_tol=1e-5))
            for a, b in zip(native_trace, wasm_trace) for x, y in zip(a[11:], b[11:]))
        metrics = compare_audio(native_audio, wasm_audio, fixture["gate"])
        scenarios[name] = {"discreteEqual": states_equal, "effectiveEquivalent": params_equal,
                           "channels": metrics}
        if not states_equal or not params_equal:
            failures.append(f"{name}: state differs")
        for row in metrics:
            if min(row["nativePeak"], row["wasmPeak"]) <= 100:
                failures.append(f"{name}: missing signal")
            if row["maxError"] > 0 or row["nativeEnvelope"] != row["wasmEnvelope"]:
                # Baseline produced zero differing samples on both channels in all fixtures.
                failures.append(f"{name}: PCM or envelope differs")
        print(name, [(m["maxError"], round(m["differenceRms"], 4)) for m in metrics], flush=True)
    write_json(output / "equivalence.json", {"presets": codecs, "scenarios": scenarios, "failures": failures})
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("native", type=Path)
    parser.add_argument("wasm_js", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    qualify(args.native, args.wasm_js, args.output)
