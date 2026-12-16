"""Measure deterministic chords and the E2.3 mixed sequence with Native gain taps."""

import argparse
import concurrent.futures
import json
import math
import pathlib
import subprocess
import tempfile

NOTES = (48, 52, 55, 59, 60, 64, 67, 72)
VELOCITIES = (32, 48, 64, 80, 96, 112, 127)
POLYPHONY = (1, 2, 4, 8)
REPRESENTATIVE = (0, 4, 7, 33, 36, 74, 128, 135, 141, 142, 205)
DELAYS = {"delay-off": (120, .32, 0), "delay": (120, .32, .3),
          "high-feedback": (120, .88, .5)}


def events(patch, velocity, polyphony, scenario):
    if scenario == "e23-mixed":
        rows = []
        for cycle in range(32):
            start = cycle * 72
            if cycle % 8 == 0:
                patch = 0 if cycle % 16 == 0 else 128
                rows.append((start, "load", patch))
            rows.extend(((start + 1, "on", 0, 60, velocity), (start + 4, "off", 0, 60)))
            rows.extend((start + 4, "on", 0, note, velocity) for note in NOTES)
            rows.append((start + 4, "echo", 120 + cycle % 11, .32, .3))
            for step in range(4):
                block = start + 4 + 13 * step
                rows.append((block, "bend", 0, (step - 2) * 640))
                if patch == 128:
                    rows.extend(((block, "edit", 11, 1 + step * .25), (block, "edit", 5, 40 + step * 5)))
                else:
                    rows.append((block, "edit", 0, 600 + step * 400))
                if cycle % 8 == 3 and step == 1:
                    rows.extend(((block, "sustain", 0, 1), (block, "off", 0, 72)))
            rows.extend(((start + 56, "sustain", 0, 0), (start + 56, "allOff", 0)))
        return 32 * 72, rows

    chord = {1: (60,), 2: (48, 60), 4: (48, 55, 60, 67), 8: NOTES}[polyphony]
    rows = [(0, "load", patch)]
    if scenario == "bypass":
        rows.append((0, "bypass"))
    if scenario in DELAYS:
        rows.append((0, "echo", *DELAYS[scenario]))
    rows.extend((8, "on", 0, note, velocity) for note in chord)
    if scenario == "expressive":
        rows.extend(((24, "sustain", 0, 1), (25, "off", 0, chord[-1]),
                     (30, "on", 0, chord[-1], velocity), (36, "edit", 0 if patch < 128 else 11,
                                                          18000 if patch < 128 else 3.5),
                     (46, "on", 0, 75, velocity), (47, "on", 0, 76, velocity)))
    rows.extend(((128, "sustain", 0, 0), (129, "allOff", 0)))
    return 240, rows


def run(exe, case):
    patch, velocity, polyphony, scenario = case
    blocks, rows = events(*case)
    data = measure(exe, blocks, rows)
    data.update(patch=patch if scenario != "e23-mixed" else None,
                velocity=velocity, polyphony=polyphony, scenario=scenario, blocks=blocks)
    assert data["maxActive"] >= polyphony, data
    return data


def measure(exe, blocks, rows):
    with tempfile.TemporaryDirectory(prefix="gain-") as directory:
        path = pathlib.Path(directory, "case.txt")
        path.write_text(str(blocks) + "\n" + "\n".join(" ".join(map(str, row)) for row in rows), encoding="ascii")
        result = subprocess.run([exe, "gain", str(path)], check=True, capture_output=True, text=True, timeout=90)
    data = json.loads(result.stdout)
    for key in ("prePcm16", "amyPcm16", "p4myMasterOut"):
        for channel in data["stages"][key]:
            peak, rms, count = (channel[field] for field in ("peak", "rms", "samples"))
            channel["headroomDbfs"] = -20 * math.log10(peak) if peak else None
            channel["crestDb"] = 20 * math.log10(peak / rms) if rms else None
            channel["hardPercent"] = 100 * channel["hard"] / count
            channel["longestHardMs"] = channel["longestHardFrames"] / 48
    assert data["oom"] == 0, data
    return data


def replay(exe, path):
    lines = path.read_text(encoding="ascii").splitlines()
    blocks = int(lines[0])
    rows = [line.split() for line in lines[1:] if line.strip()]
    variants = {
        "captured": rows,
        "delay-off": [row[:-1] + ["0"] if row[1] == "echo" else row for row in rows],
        "factory-cutoff": [row for row in rows if row[1:3] != ["edit", "0"]],
        "no-bend": [row for row in rows if row[1] != "bend"],
        "no-sustain": [row for row in rows if row[1] != "sustain"],
    }
    return {name: measure(exe, blocks, sequence) for name, sequence in variants.items()}



def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("engine", type=pathlib.Path)
    cli.add_argument("output", type=pathlib.Path)
    mode = cli.add_mutually_exclusive_group()
    mode.add_argument("--catalog", action="store_true")
    mode.add_argument("--replay", type=pathlib.Path)
    cli.add_argument("--jobs", type=int, default=2)
    args = cli.parse_args()
    exe = str(args.engine.resolve())
    manifest = json.loads(subprocess.check_output([exe, "manifest"], text=True))
    build = {k: manifest[k] for k in ("revision", "sourceSha256", "romSha256")}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if args.replay:
        data = {"build": build, "replay": replay(exe, args.replay)}
        args.output.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
        print("AMY rails by replay variant:", {k: v["runtimeRails"] for k, v in data["replay"].items()})
        return
    admitted = {patch["id"] for patch in manifest["patches"]}
    assert set(REPRESENTATIVE) <= admitted
    cases = [(patch, velocity, polyphony, "default")
             for patch in REPRESENTATIVE for velocity in VELOCITIES for polyphony in POLYPHONY]
    cases += [(patch, velocity, 8, scenario) for patch in (0, 128) for velocity in VELOCITIES
              for scenario in ("bypass", *DELAYS, "expressive")]
    cases += [(0, velocity, 8, "e23-mixed") for velocity in (48, 96)]
    if args.catalog:
        cases += [(patch, 127, 8, "catalog") for patch in sorted(admitted)]
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        data = list(pool.map(lambda case: run(exe, case), cases))
    args.output.write_text(json.dumps({"build": build, "cases": data}, indent=2) + "\n", encoding="utf-8")
    print(f"{len(data)} gain cases, {sum(case['runtimeRails'] > 0 for case in data)} with AMY rail hits")


if __name__ == "__main__":
    main()
