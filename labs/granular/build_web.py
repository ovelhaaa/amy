"""Build a self-contained static laboratory with Emscripten 4.0.22."""
import argparse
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
