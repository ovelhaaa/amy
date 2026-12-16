"""Run independent Chromium sessions sequentially and summarize the latest matrix."""
import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import subprocess
import sys
from uuid import uuid4

from browser_test import write_report

HERE = Path(__file__).resolve().parent
PROFILES = ("performance", "balanced", "relaxed", "safe")


def main(args):
    run_id = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") + "-" + uuid4().hex[:8]
    run = args.output / "runs" / run_id
    path = run / "comparison.json"
    comparison = {"status": "running", "id": run_id, "profiles": {}}
    write_report(path, comparison)
    write_report(args.output / "current.json", {"id": run_id})
    for profile in args.profile or PROFILES:
        for kind, flags in (
            ("smoke", []),
            ("response", ["--response-cycles", str(args.response_cycles)] if args.response_cycles else None),
            ("load", ["--soak-only", "--soak", str(args.duration)] if args.duration else None),
        ):
            if flags is None:
                continue
            result_path = run / f"{profile}-{kind}.json"
            command = [sys.executable, str(HERE / "browser_test.py"), str(args.root), "--profile", profile,
                       "--scenario", args.scenario, "--family", args.family, "--pressure", str(args.pressure),
                       "--velocity", str(args.velocity), "--report", str(result_path), *flags]
            if args.contention:
                command.append("--contention")
            if args.reference and kind == "smoke":
                command.extend(["--reference", str(args.reference), "--reference-report", str(run / f"{profile}-pcm.json")])
            completed = subprocess.run(command, check=False)
            result = json.loads(result_path.read_text(encoding="utf-8")) if result_path.is_file() else {}
            live = result.get("live") or {}
            metrics = live.get("metrics") or {}
            comparison["profiles"].setdefault(profile, {})[kind] = {
                "status": "failed" if completed.returncode else result["status"], "report": result_path.name,
                "underruns": metrics.get("underruns"), "missingFrames": metrics.get("missingFrames"),
                "overruns": metrics.get("overruns"), "fifoFrames": (live.get("config") or {}).get("frames"),
                "audioSeconds": live.get("audioSeconds"), "response": (live.get("response") or {}).get("distribution"),
            }
            write_report(path, comparison)
    comparison["status"] = "passed" if all(entry["status"] == "passed"
                                           for profile in comparison["profiles"].values()
                                           for entry in profile.values()) else "failed"
    write_report(path, comparison)
    print(path, flush=True)
    return 0 if comparison["status"] == "passed" else 1


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("root", type=Path)
    cli.add_argument("output", type=Path)
    cli.add_argument("--profile", choices=PROFILES, action="append")
    cli.add_argument("--duration", type=int, default=0, help="Seconds of continuous playback per profile")
    cli.add_argument("--response-cycles", type=int, default=0, help="Use at least 35 cycles for qualification")
    cli.add_argument("--reference", type=Path)
    cli.add_argument("--scenario", choices=("basic", "edits", "pressure", "patch", "mixed"), default="mixed")
    cli.add_argument("--family", choices=("juno", "fm", "both"), default="both")
    cli.add_argument("--pressure", type=int, default=300)
    cli.add_argument("--velocity", type=int, choices=range(1, 128), default=56, metavar="1..127")
    cli.add_argument("--contention", action="store_true")
    raise SystemExit(main(cli.parse_args()))
