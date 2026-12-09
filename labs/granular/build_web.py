"""Build a self-contained static laboratory with Emscripten 4.0.22."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
CORE = HERE.parents[1] / "smk-p4/components/audio_capture"


def build(output, compiler, fixtures=None):
    output.mkdir(parents=True, exist_ok=True)
    command = [compiler, "-std=c++17", "-O3", "-ffp-contract=off", "-fno-exceptions",
               "-fno-rtti", "--no-entry", "-sSTANDALONE_WASM=1",
               "-sINITIAL_MEMORY=33554432", "-sALLOW_MEMORY_GROWTH=0",
               "-I", str(CORE), str(HERE / "wasm.cpp"), str(CORE / "granular_engine.cpp"),
               "-o", str(output / "grain.wasm")]
    subprocess.run(command, check=True)
    commit = subprocess.run(["git", "rev-parse", "HEAD"], cwd=HERE, capture_output=True, text=True)
    compiler_version = subprocess.check_output([compiler, "--version"], text=True).splitlines()[0]
    relevant = [*sorted((HERE / "web").glob("*")), HERE / "wasm.cpp", HERE / "control.h",
                *sorted(CORE.glob("granular_engine.*"))]
    digest = hashlib.sha256()
    for path in relevant:
        if path.is_file():
            digest.update(path.name.encode("utf-8") + b"\0" + path.read_bytes())
    (output / "build.json").write_text(json.dumps({
        "target": "WASM", "dsp": "G3.1", "commit": commit.stdout.strip() or None,
        "compiler": compiler_version, "sourceSha256": digest.hexdigest(),
        "wasmSha256": hashlib.sha256((output / "grain.wasm").read_bytes()).hexdigest()
    }, indent=2) + "\n", encoding="utf-8")
    for path in (HERE / "web").iterdir():
        if path.is_file():
            shutil.copy2(path, output / path.name)
    if fixtures:
        target = output / "fixtures"
        target.mkdir(exist_ok=True)
        shutil.copy2(fixtures / "manifest.json", target)
        for path in fixtures.glob("*.wav"):
            shutil.copy2(path, target / path.name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--compiler", default=os.environ.get("EMXX", "em++.bat" if os.name == "nt" else "em++"))
    parser.add_argument("--fixtures", type=Path, help="Include the generated WAVs and manifest in the static lab")
    args = parser.parse_args()
    build(args.output.resolve(), args.compiler, args.fixtures)
