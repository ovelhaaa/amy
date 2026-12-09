"""Reproduce and fingerprint the audited G3 baseline outside the active worktree."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

COMMIT = "60fecd6dbeff4591265efab968044161053a4db8"


def run(repo, output, compiler, ninja):
    def command(*args, **kwargs):
        return subprocess.run([str(arg) for arg in args], cwd=repo, check=True, **kwargs)

    commit = command("git", "rev-parse", "HEAD", capture_output=True, text=True).stdout.strip()
    changes = command("git", "status", "--porcelain", "--untracked-files=no", capture_output=True, text=True)
    if commit != COMMIT or changes.stdout:
        raise ValueError("Use o commit G3 auditado com arquivos rastreados intactos.")
    output.mkdir(parents=True, exist_ok=True)
    generator = ["-G", "Ninja"] if ninja else []
    cmd = ["cmake", "-S", "labs/granular"]
    native = output / "native"
    command(*cmd, "-B", native, "-DCMAKE_BUILD_TYPE=Release", f"-DCMAKE_CXX_COMPILER={compiler}", *generator)
    command("cmake", "--build", native, "-j", "2")
    command("ctest", "--test-dir", native, "--output-on-failure")
    executable = native / ("grain_native.exe" if os.name == "nt" else "grain_native")
    for kind in ("fixtures", "benchmark"):
        command(sys.executable, "labs/granular/lab.py", "--engine", executable, kind, output / kind)
    command(sys.executable, "labs/granular/build_web.py", output / "web", "--fixtures", output / "fixtures")
    command("node", "labs/granular/equivalence.mjs", executable, output / "web/grain.wasm", output / "equivalence.json")
    (output / "presets.json").write_bytes((repo / "labs/granular/web/presets.json").read_bytes())
    if sys.platform.startswith("linux"):
        sanitized = output / "sanitized"
        with (output / "sanitizers.log").open("w", encoding="utf-8") as log:
            args = {"stdout": log, "stderr": subprocess.STDOUT}
            command(*cmd, "-B", sanitized, "-DCMAKE_CXX_COMPILER=clang++", "-DG3_SANITIZE=ON", **args)
            command("cmake", "--build", sanitized, "-j", "2", **args)
            command("ctest", "--test-dir", sanitized, "--output-on-failure", **args)
        sanitizer = "PASS Linux ASan/UBSan"
    else:
        sanitizer = "BLOCKED Linux ASan/UBSan requires a Linux runner"
        (output / "sanitizers.log").write_text(sanitizer + "\n", encoding="utf-8")
    artifacts = [*sorted((output / "fixtures").iterdir()), output / "benchmark/benchmark.json",
                 output / "web/grain.wasm", output / "equivalence.json", output / "presets.json",
                 output / "sanitizers.log", executable]
    evidence = {"commit": commit, "sanitizers": sanitizer, "platform": sys.platform,
                "compiler": command(compiler, "--version", capture_output=True, text=True).stdout.splitlines()[0],
                "sha256": {p.relative_to(output).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                           for p in artifacts}}
    (output / "provenance.json").write_text(json.dumps(evidence, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repo", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--compiler", default="g++")
    parser.add_argument("--ninja", action="store_true")
    args = parser.parse_args()
    run(args.repo.resolve(), args.output.resolve(), args.compiler, args.ninja)
