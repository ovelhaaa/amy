"""Matched musical fixtures and offline qualification for G3.1."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
import itertools
import json
from pathlib import Path
import tempfile

from lab import render, synthetic


def note(at, identity, pitch, channel=0):
    return [at, "on", identity, channel, pitch, 110]


def fixture_cases():
    base = {"1": 500, "2": 80, "10": 0, "16": 0, "19": 3, "6": 0}
    chord = [note(0, 1, 60), note(.48, 2, 64, 1), note(.73, 3, 67, 2), note(.98, 4, 71, 3)]
    release = [[1.38, "off", 4], [1.6, "off", 3], [1.82, "off", 2]]
    for name, kind, events in [
        ("Drone monofônico", "choir", [chord[0]]),
        ("Entrada progressiva", "stereo", chord),
        ("Retorno à monofonia", "stereo", chord + release),
        ("Grãos longos", "choir", chord[:2] + [[.68, "off", 2], note(.72, 5, 64, 1)]),
        ("Sustain", "stereo", chord[:2] + [[.55, "sustain", 1, 1], [.65, "off", 2],
          [.7, "bend_channel", 1, 4096], chord[2], chord[3], [1.4, "sustain", 1, 0]]),
        ("Estresse", "noise", chord + [[1.01, "param", 2, 5], [1.02, "param", 1, 20],
          [1.08, "param", 2, 80], [1.1, "param", 1, 300], [1.24, "panic"],
          note(1.25, 1, 60), [1.26, "off", 4]])
    ]:
        yield name, kind, base, events, 22, ("Quota fixa", "Adaptativo", "Com reserva")

    yield "Energia correlacionada", "coherent", base, chord, 19, ("Fixa", "Estimada", "Medida", "Dinâmica")
    yield "Freeze e Position", "stereo", {**base, "1": 180, "2": 35, "6": .4}, [
        chord[0], [.25, "param", 20, 1], [.5, "param", 0, .8], [1.1, "param", 0, .2],
        [1.6, "param", 20, 0]
    ], 23, ("Position editável", "Freeze rígido")
    yield "Pitch sob sustain", "choir", {**base, "2": 5, "18": 4}, [
        chord[0], [.2, "sustain", 0, 1], [.25, "off", 1], [.31, "bend_channel", 0, 8191],
        [.64, "bend_channel", 0, -8192], [1.5, "sustain", 0, 0]
    ], 24, ("Latch", "Contínuo")
    yield "Junção descontínua", "seam", {**base, "0": .975, "3": 0, "1": 160, "2": 6, "15": 1}, [
        chord[0], [.9, "param", 9, 1], [1.1, "param", 0, .02]
    ], 17, {0: "Wrap", 4: "Smooth Wrap"}
    yield "Janelas percussivas", "percussion", {**base, "1": 80, "2": 11}, [
        chord[0]
    ], 11, ("Hann", "Triangular", "Trapezoidal", "Pluck")
    yield "Interpolação", "stereo", {**base, "4": 19, "1": 65, "2": 30}, chord, 15, ("Linear", "Hermite")


def fixtures(exe, directory):
    synthetic(directory / "source-seam.wav", "seam")
    for variant, controls in (("G3 (modo legado)", {"19": 2, "22": 0, "23": 1}), ("G3.1", {"19": 3, "22": 2})):
        config = {"seconds": 2.5, "seed": 73, "pool": 16, "emitters": 4,
                  "parameters": {"1": 500, "2": 80, "10": 0, "16": 0, "6": 0, **controls},
                  "events": [note(0, 1, 60), note(.48, 2, 64, 1), note(.73, 3, 67, 2), note(.98, 4, 71, 3)]}
        label = "g3-legacy" if controls["22"] == 0 else "g31"
        item = render(exe, directory / "source-stereo.wav", directory / f"ab-{label}.wav", config)
        yield {**item, "pair": "G3 / G3.1", "variant": variant, "algorithm": label}
    for i, (name, source, params, events, param, variants) in enumerate(fixture_cases()):
        entries = variants.items() if isinstance(variants, dict) else enumerate(variants)
        for j, variant in entries:
            control = {**params, str(param): j}
            event_log = events + [[t, "state"] for t in (.24, .481, .75, .999, 1.4, 1.84, 2.4)]
            config = {"seconds": 2.5, "seed": 73, "pool": 16, "emitters": 4,
                      "parameters": control, "events": event_log}
            item = render(exe, directory / f"source-{source}.wav", directory / f"ab-{i:02}-{j}.wav", config)
            yield {**item, "pair": name, "variant": variant, "algorithm": "G3.1"}


def paired(exe, baseline, directory):
    sources = ("sine", "stereo", "noise")
    with tempfile.TemporaryDirectory() as temporary:
        temp = Path(temporary)
        for kind in sources:
            synthetic(temp / f"{kind}.wav", kind)
        rows = []
        for pool, voices, work in itertools.product((8, 16, 32, 64), (1, 2, 4, 8), range(3)):
            kind, cubic, energy, density, size = [
                ("sine", 0, 0, 8, 20), ("stereo", 1, 2, 65, 300), ("noise", 0, 2, 80, 500)
            ][work]
            config = {"pool": pool, "emitters": 1 if voices == 1 else 4 if voices <= 4 else 8,
                      "notes": [60 + i * 2 for i in range(voices)], "seconds": 1.6, "seed": 73,
                      "parameters": {"1": size, "2": density, "15": cubic, "19": energy}}
            src = temp / f"{kind}.wav"
            old = render(baseline, src, temp / "a.wav", config)
            new = render(exe, src, temp / "b.wav", config)
            dynamic_config = {**config, "parameters": {**config["parameters"], "19": 3}}
            dynamic = render(exe, src, temp / "c.wav", dynamic_config)
            legacy_config = {**config, "parameters": {**config["parameters"], "22": 0, "23": 1}}
            legacy = render(exe, src, temp / "legacy.wav", legacy_config)
            if old["pcm_sha256"] != legacy["pcm_sha256"]:
                raise RuntimeError("O PCM legado divergiu da baseline auditada")
            rows.append({"voices": voices, "pool": pool, "source": kind, "g3": old,
                         "g31_legacy_energy": new, "g31_dynamics": dynamic, "legacy_pcm_matches": True})
        (directory / "paired-benchmark.json").write_text(json.dumps(rows, indent=2) + "\n", encoding="utf-8")


def matrix(exe, directory, jobs):
    sources = ("sine", "coherent", "noise", "stereo", "percussion")
    with tempfile.TemporaryDirectory() as temporary:
        temp = Path(temporary)
        for kind in sources:
            synthetic(temp / f"{kind}.wav", kind)

        def run(case):
            index, (size, density, notes, pool, window, kind) = case
            item = render(exe, temp / f"{kind}.wav", temp / f"{index}.wav",
                          {"pool": pool, "emitters": 4, "notes": [60, 64, 67, 71][:notes], "seconds": 1.8,
                           "parameters": {"1": size, "2": density, "11": window, "19": 3,
                                          "16": 0, "10": 0, "6": 0}})
            (temp / f"{index}.wav").unlink()
            m, b = item["metrics"], item["benchmark"]
            return dict(size_ms=size, density_hz=density, notes=notes, pool=pool, window=window, source=kind,
                        peak=m["peak"], rms=b["stereo_rms"], crest=b["crest_factor"], sustain_min=b["sustain_rms_min"],
                        sustain_max=b["sustain_rms_max"], clips=m["clipped"], compensation=m["compensation"],
                        minimum_guard=m["minimum_guard"], guard_frames=m["guard_frames"],
                        active_average=b["active_average"], capacity_drops=m["dropped_capacity"],
                        fairness_drops=m["dropped_fairness"])

        cases = itertools.product((20, 80, 150, 300, 500), (5, 15, 30, 60, 80), (1, 4), (8, 16, 32),
                                  (0, 1, 2), sources)
        with ThreadPoolExecutor(max_workers=jobs) as workers, (directory / "level-matrix.csv").open(
                "w", newline="", encoding="utf-8") as f:
            rows = iter(workers.map(run, enumerate(cases)))
            first = next(rows)
            writer = csv.DictWriter(f, fieldnames=first)
            writer.writeheader()
            writer.writerow(first)
            writer.writerows(rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--matrix", action="store_true")
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    args.directory.mkdir(parents=True, exist_ok=True)
    if args.baseline:
        paired(args.exe.resolve(), args.baseline.resolve(), args.directory)
    if args.matrix:
        matrix(args.exe.resolve(), args.directory, args.jobs)
