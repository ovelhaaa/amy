"""E2.5A reproducible Juno filter stability qualification harness.

Runs gain-tap measurements (via P4MY_GAIN_DIAGNOSTICS=ON p4my_offline) and raw
PCM waveform/spectral/continuity/settling/CPU measurements across the capture
replay, sweeps, abrupt steps, chords, sustain/steal, resonance, envelopes,
velocities, and control patches.
"""

import argparse
import concurrent.futures
import json
import math
import pathlib
import subprocess
import tempfile
import time

import numpy as np

RATE = 48000
BLOCK = 256
MS_PER_BLOCK = BLOCK * 1000.0 / RATE
CHORD8 = (48, 52, 55, 59, 60, 64, 67, 72)
REPLAY_PATH = pathlib.Path(__file__).resolve().parent / "test" / "gain-juno96.events"


def write_events(path: pathlib.Path, blocks: int, rows):
    path.write_text(
        f"{blocks}\n" + "\n".join(" ".join(map(str, row)) for row in rows) + "\n",
        encoding="ascii",
    )


def run_gain(exe: str, blocks: int, rows):
    with tempfile.TemporaryDirectory(prefix="flt-gain-") as directory:
        path = pathlib.Path(directory, "case.events")
        write_events(path, blocks, rows)
        res = subprocess.run(
            [exe, "gain", str(path)],
            check=False,
            capture_output=True,
            text=True,
            timeout=120,
        )
    if res.returncode != 0:
        raise RuntimeError(f"gain failed ({res.returncode}): {res.stderr}\nrows={rows[:10]}")
    return json.loads(res.stdout)


def run_pcm(exe: str, blocks: int, rows):
    with tempfile.TemporaryDirectory(prefix="flt-pcm-") as directory:
        ev_path = pathlib.Path(directory, "case.events")
        pcm_path = pathlib.Path(directory, "case.s16le")
        write_events(ev_path, blocks, rows)
        t0 = time.perf_counter()
        subprocess.run(
            [exe, "render", str(ev_path), str(pcm_path)],
            check=True,
            capture_output=True,
            text=True,
            timeout=120,
        )
        elapsed_s = time.perf_counter() - t0
        raw = pcm_path.read_bytes()
    samples = np.frombuffer(raw, dtype="<i2").astype(np.float64) / 32768.0
    stereo = samples.reshape(-1, 2)
    return stereo, elapsed_s


def pcm_metrics(stereo: np.ndarray, boundary_block: int | None = None, steady_blocks=None):
    mono = stereo[:, 0]
    n_blocks = len(mono) // BLOCK
    blocks = mono[: n_blocks * BLOCK].reshape(n_blocks, BLOCK)
    block_rms = np.sqrt(np.mean(blocks * blocks, axis=1))
    overall_rms = float(np.sqrt(np.mean(mono * mono)))
    peak = float(np.max(np.abs(mono)))
    diffs = np.abs(np.diff(mono))
    max_step = float(np.max(diffs)) if len(diffs) else 0.0

    boundary_step = None
    transient_ms = None
    settling_ms = None
    if boundary_block is not None and 0 < boundary_block < n_blocks - 4:
        b0 = max(0, boundary_block * BLOCK - 1)
        b1 = min(len(mono) - 1, (boundary_block + 4) * BLOCK)
        boundary_step = float(np.max(np.abs(np.diff(mono[b0 : b1 + 1]))))
        tail_start = min(n_blocks - 1, max(boundary_block + 16, n_blocks - 24))
        tail_end = max(tail_start + 1, n_blocks - 4)
        steady_rms = float(np.mean(block_rms[tail_start:tail_end]))
        thresh = max(steady_rms * 2.0, 1e-4)
        above = np.where(block_rms[boundary_block:] > thresh)[0]
        transient_ms = float((int(above[-1]) + 1) * MS_PER_BLOCK) if len(above) else 0.0
        if steady_rms > 1e-5:
            outside = np.where(np.abs(block_rms[boundary_block:tail_end] - steady_rms) > 0.05 * steady_rms)[0]
            settling_ms = float((int(outside[-1]) + 1) * MS_PER_BLOCK) if len(outside) else 0.0
        else:
            settling_ms = 0.0

    if steady_blocks is None:
        s0, s1 = max(0, n_blocks // 2), max(1, n_blocks - 4)
    else:
        s0, s1 = steady_blocks
    seg = mono[s0 * BLOCK : s1 * BLOCK]
    spec = None
    if len(seg) >= 2048:
        w = np.hanning(len(seg))
        mag = np.abs(np.fft.rfft(seg * w)) / (np.sum(w) / 2.0)
        freqs = np.fft.rfftfreq(len(seg), 1.0 / RATE)
        peak_idx = int(np.argmax(mag[1:])) + 1
        spec = {
            "peakHz": float(freqs[peak_idx]),
            "peakDb": float(20.0 * math.log10(max(mag[peak_idx], 1e-12))),
            "mag": mag,
            "freqs": freqs,
        }

    return {
        "peakFs": peak,
        "rmsFs": overall_rms,
        "maxStep": max_step,
        "boundaryMaxStep": boundary_step,
        "transientMs": transient_ms,
        "settlingMs": settling_ms,
        "spec": spec,
        "mono": mono,
    }


def build_cases():
    cases = []

    def add(name, blocks, rows, boundary=None, steady=None, pcm=True):
        cases.append({
            "name": name,
            "blocks": blocks,
            "rows": rows,
            "boundary": boundary,
            "steady": steady,
            "pcm": pcm,
        })

    # 1. Slow sweep 200 -> 16000 -> 200 Hz (~1.5s = 280 blocks)
    slow_rows = [(0, "load", 0), (8, "on", 0, 60, 96)]
    for i in range(140):
        t = i / 139.0
        f = 200.0 * ((16000.0 / 200.0) ** t)
        slow_rows.append((8 + i, "edit", 0, round(f, 3)))
    for i in range(140):
        t = i / 139.0
        f = 16000.0 * ((200.0 / 16000.0) ** t)
        slow_rows.append((148 + i, "edit", 0, round(f, 3)))
    slow_rows.append((290, "off", 0, 60))
    add("sweep-slow-200-16k-200", 340, slow_rows, boundary=None, steady=(120, 170))

    # 2. Fast sweep 18000 -> 100 Hz over ~40 ms (8 blocks)
    fast_rows = [(0, "load", 0), (4, "edit", 0, 18000), (8, "on", 0, 60, 96)]
    for i in range(8):
        t = i / 7.0
        f = 18000.0 * ((100.0 / 18000.0) ** t)
        fast_rows.append((24 + i, "edit", 0, round(f, 3)))
    fast_rows.append((80, "off", 0, 60))
    add("sweep-fast-18k-100-40ms", 120, fast_rows, boundary=24, steady=(50, 76))

    # 3. Abrupt cutoff automation (sustained & retrigger)
    add(
        "abrupt-sustained-18k-to-100",
        120,
        [(0, "load", 0), (4, "edit", 0, 18000), (8, "on", 0, 60, 96), (24, "edit", 0, 100), (96, "off", 0, 60)],
        boundary=24,
        steady=(50, 90),
    )
    add(
        "abrupt-sustained-100-to-18k",
        120,
        [(0, "load", 0), (4, "edit", 0, 100), (8, "on", 0, 60, 96), (24, "edit", 0, 18000), (96, "off", 0, 60)],
        boundary=24,
        steady=(50, 90),
    )
    add(
        "abrupt-sustained-1800-to-600",
        120,
        [(0, "load", 0), (4, "edit", 0, 1800), (8, "on", 0, 60, 96), (24, "edit", 0, 600), (96, "off", 0, 60)],
        boundary=24,
        steady=(50, 90),
    )
    add(
        "abrupt-retrigger-1800-to-600-dt4",
        96,
        [
            (0, "load", 0),
            (4, "edit", 0, 1800),
            (10, "on", 0, 60, 96),
            (14, "off", 0, 60),
            (14, "on", 0, 60, 96),
            (14, "edit", 0, 600),
            (64, "off", 0, 60),
        ],
        boundary=14,
        steady=(36, 60),
    )
    add(
        "abrupt-retrigger-1800-to-600-dt6",
        96,
        [
            (0, "load", 0),
            (4, "edit", 0, 1800),
            (10, "on", 0, 60, 96),
            (16, "off", 0, 60),
            (16, "on", 0, 60, 96),
            (16, "edit", 0, 600),
            (64, "off", 0, 60),
        ],
        boundary=16,
        steady=(38, 60),
    )
    add(
        "abrupt-retrigger-stay-1800-dt6",
        96,
        [
            (0, "load", 0),
            (4, "edit", 0, 1800),
            (10, "on", 0, 60, 96),
            (16, "off", 0, 60),
            (16, "on", 0, 60, 96),
            (64, "off", 0, 60),
        ],
        boundary=16,
        steady=(38, 60),
    )
    add(
        "cold-note-on-factory-juno0",
        96,
        [(0, "load", 0), (8, "on", 0, 60, 96), (60, "off", 0, 60)],
        boundary=8,
        steady=(24, 56),
    )

    # 4. Isolated notes & 8-voice chord at velocities 48, 96, 127
    for vel in (48, 96, 127):
        add(
            f"chord8-juno0-retrigger-v{vel}",
            120,
            [(0, "load", 0), (4, "edit", 0, 1800), (8, "on", 0, 60, vel)]
            + [(12, "off", 0, 60)]
            + [(12, "on", 0, n, vel) for n in CHORD8]
            + [(12, "edit", 0, 600), (26, "edit", 0, 1000), (40, "edit", 0, 1400), (54, "edit", 0, 1800), (72, "allOff", 0)],
            boundary=12,
            steady=(56, 70),
        )
        add(
            f"iso-note60-juno0-v{vel}",
            96,
            [(0, "load", 0), (8, "on", 0, 60, vel), (60, "off", 0, 60)],
            boundary=None,
            steady=(20, 56),
            pcm=(vel == 96),
        )

    for note in (48, 60, 72):
        add(
            f"iso-note{note}-juno0-v96",
            96,
            [(0, "load", 0), (8, "on", 0, note, 96), (60, "off", 0, note)],
            boundary=None,
            steady=(20, 56),
            pcm=True,
        )

    # 5. Sustain + retrigger + voice stealing (10 notes on 8 voices)
    steal_rows = [(0, "load", 0), (4, "edit", 0, 1800), (6, "sustain", 0, 1)]
    steal_rows += [(8, "on", 0, n, 127) for n in CHORD8]
    steal_rows += [(16, "on", 0, 76, 127), (16, "on", 0, 79, 127), (16, "edit", 0, 400)]
    steal_rows += [(40, "edit", 0, 2000), (64, "sustain", 0, 0), (64, "allOff", 0)]
    add("sustain-steal-juno0-v127", 120, steal_rows, boundary=16, steady=(46, 62))

    # 6. Resonance sweep (0.51, 0.93, 1.5, 2.0) — both sustained and abrupt drop
    for res in (0.51, 0.93, 1.5, 2.0):
        add(
            f"resonance-steady-{res}",
            120,
            [(0, "load", 0), (4, "edit", 1, res), (4, "edit", 0, 1000), (8, "on", 0, 48, 96), (96, "off", 0, 48)],
            boundary=None,
            steady=(30, 90),
        )
        add(
            f"resonance-abrupt-{res}",
            120,
            [(0, "load", 0), (4, "edit", 1, res), (4, "edit", 0, 18000), (8, "on", 0, 48, 96),
             (24, "edit", 0, 300), (96, "off", 0, 48)],
            boundary=24,
            steady=(50, 90),
        )

    # 7. Affected Juno patches (#0, #18, #27) and control patches (Juno #4, #7, #33, #36, #74; FM #128, #135, #141, #205)
    for pid in (0, 18, 27, 4, 7, 33, 36, 74):
        add(
            f"patch-juno-{pid}-edit-v96",
            120,
            [(0, "load", pid), (4, "edit", 0, 1800), (8, "on", 0, 60, 96),
             (12, "off", 0, 60)]
            + [(12, "on", 0, n, 96) for n in CHORD8]
            + [(12, "edit", 0, 600), (40, "edit", 0, 1400), (72, "allOff", 0)],
            boundary=12,
            steady=(48, 70),
        )
        add(
            f"patch-juno-{pid}-stock-v127",
            96,
            [(0, "load", pid)] + [(8, "on", 0, n, 127) for n in CHORD8] + [(64, "allOff", 0)],
            boundary=None,
            steady=(24, 60),
            pcm=False,
        )

    for pid in (128, 135, 141, 205):
        add(
            f"control-fm-{pid}-v127",
            120,
            [(0, "load", pid)] + [(8, "on", 0, n, 127) for n in CHORD8] + [(72, "allOff", 0)],
            boundary=None,
            steady=(24, 68),
            pcm=True,
        )

    return cases


def replay_variants(path: pathlib.Path):
    lines = path.read_text(encoding="ascii").splitlines()
    blocks = int(lines[0])
    rows = [line.split() for line in lines[1:] if line.strip()]
    return blocks, {
        "captured": rows,
        "delay-off": [row[:-1] + ["0"] if row[1] == "echo" else row for row in rows],
        "factory-cutoff": [row for row in rows if row[1:3] != ["edit", "0"]],
        "no-bend": [row for row in rows if row[1] != "bend"],
        "no-sustain": [row for row in rows if row[1] != "sustain"],
    }


def eval_build(exe: str, compare_pcm: dict | None = None, jobs: int = 4):
    blocks, variants = replay_variants(REPLAY_PATH)
    replay_res = {}
    replay_pcm = {}
    for name, rows in variants.items():
        g = run_gain(exe, blocks, rows)
        entry = {
            "runtimeRails": g["runtimeRails"],
            "oom": g["oom"],
            "postFilterPeak": g["stages"]["postFilter"][0]["peak"],
            "preFilterPeak": g["stages"]["preFilter"][0]["peak"],
            "prePcm16Peak": g["stages"]["prePcm16"][0]["peak"],
            "soft": g["stages"]["prePcm16"][0]["soft"],
            "hard": g["stages"]["prePcm16"][0]["hard"],
            "hardEvents": g["stages"]["prePcm16"][0]["hardEvents"],
            "longestHardFrames": g["stages"]["prePcm16"][0]["longestHardFrames"],
            "masterPeak": g["stages"]["p4myMasterOut"][0]["peak"],
            "masterRms": g["stages"]["p4myMasterOut"][0]["rms"],
        }
        if name == "captured":
            stereo, _ = run_pcm(exe, blocks, rows)
            pm = pcm_metrics(stereo)
            entry["pcmMaxStep"] = pm["maxStep"]
            entry["pcmRmsFs"] = pm["rmsFs"]
            replay_pcm[name] = pm
        replay_res[name] = entry

    cases = build_cases()
    case_res = {}
    pcm_cache = {}

    def work(case):
        g = run_gain(exe, case["blocks"], case["rows"])
        entry = {
            "runtimeRails": g["runtimeRails"],
            "oom": g["oom"],
            "postFilterPeak": g["stages"]["postFilter"][0]["peak"],
            "preFilterPeak": g["stages"]["preFilter"][0]["peak"],
            "prePcm16Peak": g["stages"]["prePcm16"][0]["peak"],
            "soft": g["stages"]["prePcm16"][0]["soft"],
            "hard": g["stages"]["prePcm16"][0]["hard"],
            "hardEvents": g["stages"]["prePcm16"][0]["hardEvents"],
            "longestHardFrames": g["stages"]["prePcm16"][0]["longestHardFrames"],
            "masterPeak": g["stages"]["p4myMasterOut"][0]["peak"],
            "masterRms": g["stages"]["p4myMasterOut"][0]["rms"],
        }
        pm = None
        if case["pcm"]:
            stereo, _ = run_pcm(exe, case["blocks"], case["rows"])
            pm = pcm_metrics(stereo, boundary_block=case["boundary"], steady_blocks=case["steady"])
            entry["pcmPeakFs"] = pm["peakFs"]
            entry["pcmRmsFs"] = pm["rmsFs"]
            entry["maxStep"] = pm["maxStep"]
            entry["boundaryMaxStep"] = pm["boundaryMaxStep"]
            entry["transientMs"] = pm["transientMs"]
            entry["settlingMs"] = pm["settlingMs"]
            if pm["spec"]:
                entry["specPeakHz"] = pm["spec"]["peakHz"]
                entry["specPeakDb"] = pm["spec"]["peakDb"]
        return case["name"], entry, pm

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        for name, entry, pm in pool.map(work, cases):
            case_res[name] = entry
            if pm is not None:
                pcm_cache[name] = pm

    # Spectral & PCM diff against baseline if provided
    if compare_pcm is not None:
        for name, pm in pcm_cache.items():
            base = compare_pcm.get(name)
            if not base:
                continue
            n = min(len(pm["mono"]), len(base["mono"]))
            diff = pm["mono"][:n] - base["mono"][:n]
            case_res[name]["vsBaselinePeakLsb"] = float(np.max(np.abs(diff)) * 32768.0)
            case_res[name]["vsBaselineRmsLsb"] = float(np.sqrt(np.mean(diff * diff)) * 32768.0)
            if pm["spec"] and base["spec"]:
                m_cur = pm["spec"]["mag"]
                m_base = base["spec"]["mag"]
                mask = m_base > np.max(m_base) * 1e-3
                if np.any(mask):
                    db_diff = np.abs(20.0 * np.log10(np.maximum(m_cur[mask], 1e-12) / np.maximum(m_base[mask], 1e-12)))
                    case_res[name]["specMeanDbDiff"] = float(np.mean(db_diff))
                    case_res[name]["specMaxDbDiff"] = float(np.max(db_diff))

    # CPU benchmark: 2000 blocks of Juno #0 8-voice chord with continuous cutoff automation
    cpu_blocks = 2000
    cpu_rows = [(0, "load", 0)] + [(2, "on", 0, n, 96) for n in CHORD8]
    for b in range(4, 1990, 2):
        f = 300.0 + 3000.0 * (0.5 + 0.5 * math.sin(b * 0.08))
        cpu_rows.append((b, "edit", 0, round(f, 2)))
    cpu_rows.append((1995, "allOff", 0))
    cpu_times = []
    for _ in range(3):
        _, dt = run_pcm(exe, cpu_blocks, cpu_rows)
        cpu_times.append(dt * 1e6 / cpu_blocks)
    cpu_us_per_block = float(sorted(cpu_times)[1])

    summary = {
        "replayCapturedRails": replay_res["captured"]["runtimeRails"],
        "replayCapturedPostFilter": replay_res["captured"]["postFilterPeak"],
        "replayCapturedPrePcm16": replay_res["captured"]["prePcm16Peak"],
        "replayCapturedHard": replay_res["captured"]["hard"],
        "casesWithRails": sum(1 for v in case_res.values() if v["runtimeRails"] > 0),
        "casesWithHardClip": sum(1 for v in case_res.values() if v["hard"] > 0),
        "worstPostFilterPeak": max(v["postFilterPeak"] for v in case_res.values()),
        "worstPrePcm16Peak": max(v["prePcm16Peak"] for v in case_res.values()),
        "cpuMedianUsPerBlock": cpu_us_per_block,
        "cpuRunsUsPerBlock": cpu_times,
    }
    return {"summary": summary, "replay": replay_res, "cases": case_res}, pcm_cache


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("engine", type=pathlib.Path)
    cli.add_argument("output", type=pathlib.Path)
    cli.add_argument("--baseline", type=pathlib.Path, help="Optional baseline p4my_offline for spectral/LSB diffs")
    cli.add_argument("--jobs", type=int, default=4)
    args = cli.parse_args()

    base_pcm = None
    out = {}
    if args.baseline:
        print(f"Evaluating baseline: {args.baseline}", flush=True)
        base_data, base_pcm = eval_build(str(args.baseline.resolve()), None, args.jobs)
        out["baseline"] = base_data
        print("  baseline summary:", json.dumps(base_data["summary"]), flush=True)

    print(f"Evaluating candidate: {args.engine}", flush=True)
    cand_data, _ = eval_build(str(args.engine.resolve()), base_pcm, args.jobs)
    out["candidate"] = cand_data
    print("  candidate summary:", json.dumps(cand_data["summary"]), flush=True)

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(out, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
