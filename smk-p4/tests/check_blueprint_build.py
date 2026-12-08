"""Audit actual Blueprint target/header/translation units, without touching hardware."""
import argparse
import json
import re
from pathlib import Path


def require(condition, message):
    if not condition:
        raise SystemExit("FAIL: " + message)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sound-editor", action="store_true")
    parser.add_argument("--sound-library", action="store_true")
    parser.add_argument("--unified-engine", action="store_true")
    parser.add_argument("--full-factory", action="store_true")
    parser.add_argument("--harmony", action="store_true")
    parser.add_argument("--musical", action="store_true")
    parser.add_argument("--voices", type=int, choices=(4, 6, 8), default=4)
    parser.add_argument("--environment", help="Explicit build directory name")
    args = parser.parse_args()
    project = Path(__file__).resolve().parents[1]
    environment = "guition-standalone-blueprint" + (f"-{args.voices}" if args.voices != 4 else "")
    stage_suffix = r"-(capture-g01?|sample-g[12](?:-fx)?|granular-g3)$"
    if args.environment:
        profile = re.sub(stage_suffix, "", args.environment)
        require(profile in {"guition-editor-8", "guition-editor-8-bench", "guition-factory-8", "guition-factory-8-bench", "guition-harmony-8", "guition-harmony-8-bench", "guition-unified-engine-8-bench", "guition-unified-engine-8", "guition-sound-library-8-bench", "guition-sound-library-8", "guition-standalone-blueprint", "guition-standalone-blueprint-6", "guition-standalone-blueprint-8", "guition-standalone-blueprint-6-bench", "guition-standalone-blueprint-8-bench"}, "unknown environment")
        environment = args.environment
    build = project / ".pio/build" / environment
    defines = dict(re.findall(r"^#define (CONFIG_\w+) ([^\r\n]+)", (build / "config/sdkconfig.h").read_text(), re.M))
    require((defines.get("CONFIG_SMKP4_SOUND_EDITOR")=="1")==args.sound_editor, "effective editor profile")
    require((defines.get("CONFIG_SMKP4_FULL_FACTORY_LIBRARY")=="1")==args.full_factory, "effective full factory profile")
    require((defines.get("CONFIG_SMKP4_HARMONY")=="1")==args.harmony, "effective harmony profile")
    require((defines.get("CONFIG_SMKP4_SOUND_LIBRARY")=="1")==args.sound_library, "effective resident library profile")
    require((defines.get("CONFIG_SMKP4_UNIFIED_ENGINE")=="1")==args.unified_engine, "effective unified engine profile")
    require(defines.get("CONFIG_SMKP4_AMY_VOICES") == str(args.voices), "compiled polyphony differs from selected profile")
    require((defines.get("CONFIG_SMKP4_HARDWARE_017B_TELEMETRY") == "1") ==
            (re.sub(stage_suffix, "", environment) == "guition-editor-8-bench"), "0.17B bench-only telemetry")
    shared_fx = environment.endswith("-sample-g2-fx")
    granular = environment.endswith("-granular-g3")
    g2 = granular or shared_fx or environment.endswith("-sample-g2")
    require((defines.get("CONFIG_SMKP4_GRANULAR_G3") == "1") == granular, "G3 granular gate")
    sample_enabled = g2 or environment.endswith("-sample-g1")
    require((defines.get("CONFIG_SMKP4_SAMPLE_G2") == "1") == g2, "G2 sampler gate")
    require((defines.get("CONFIG_SMKP4_SAMPLE_SHARED_FX") == "1") == shared_fx, "G2 shared FX gate")
    if g2:
        require(defines.get("CONFIG_SMKP4_SAMPLE_VOICES") == "4", "default G2 capacity")
    capture_bound = environment.endswith("-capture-g01") or sample_enabled
    require((defines.get("CONFIG_SMKP4_SAMPLE_ENGINE") == "1") == sample_enabled, "G1 sampler gate")
    capture_enabled = environment.endswith("-capture-g0") or capture_bound
    require((defines.get("CONFIG_SMKP4_AUDIO_CAPTURE") == "1") == capture_enabled, "capture Kconfig gate")
    require((defines.get("CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W") == "1") == capture_bound,
            "physical capture profile gate")
    if capture_bound:
        require(defines.get("CONFIG_FATFS_LFN_HEAP") == "1", "FAT long paths")
        require("CONFIG_SMKP4_CAPTURE_LONG_TAKES" not in defines, "default capture memory limit")
    for key in ("CONFIG_IDF_TARGET_ESP32P4", "CONFIG_SMKP4_STANDALONE", "CONFIG_SMKP4_UI_BLUEPRINT", "CONFIG_LV_FONT_MONTSERRAT_14"):
        require(defines.get(key) == "1", key)
    for key in ("CONFIG_SMK_LINK_ENABLED", "CONFIG_SMKP4_PCM_DIAGNOSTIC"):
        require(key not in defines, key + " must be disabled")
    for key in ("CONFIG_SMKP4_PCM_WIRING_CONFIRMED", "CONFIG_SMKP4_USB_WIRING_CONFIRMED"):
        require((defines.get(key) == "1") == args.musical, key + " gate")
    if args.musical:
        for key, value in {"CONFIG_SMKP4_PCM_BCLK": "50", "CONFIG_SMKP4_PCM_WS": "51", "CONFIG_SMKP4_PCM_DATA": "52", "CONFIG_SMKP4_USB_CONTROLLER": "0"}.items():
            require(defines.get(key) == value, "reconfirmed bench profile: " + key)
        require("CONFIG_SMKP4_AMY_RAM_SELF_TEST" not in defines, "RAM self-test must be disabled for musical use")
    require(defines.get("CONFIG_LV_MEM_SIZE_KILOBYTES") == "128", "LVGL pool changed")
    entries = json.loads((build / "compile_commands.json").read_text())
    files = [str(item["file"]).replace("\\", "/") for item in entries]
    require(any(path.endswith("ui_blueprint_performance_adapter.cpp") for path in files), "missing live adapter")
    require(any(path.endswith("standalone_main.cpp") for path in files), "missing standalone boot")
    for capture_file in ("audio_capture.cpp", "capture_idf.cpp"):
        require(any(path.endswith("/audio_capture/" + capture_file) for path in files) == capture_enabled,
                "G0 capture translation unit: " + capture_file)
    for capture_file in ("es8311_control.cpp", "recording_worker.cpp", "recording_sd.cpp", "wave_export.cpp"):
        require(any(path.endswith("/audio_capture/" + capture_file) for path in files) == capture_bound,
                "G0.1 capture translation unit: " + capture_file)
    for name in ("sample_panel.cpp", "sample_library.cpp"):
        require(any(path.endswith("/" + name) for path in files) == sample_enabled, "G1 translation unit: " + name)
    require(any(path.endswith("/audio_capture/granular_engine.cpp") for path in files) == granular,
            "G3 granular translation unit")
    require(not any(path.endswith(("p4_link.cpp", "esp_preview_main.cpp")) for path in files), "wrong app sources")
    lvgl_roots = {path.split("/src/")[0] for path in files if "/lvgl__lvgl/src/" in path}
    require(len(lvgl_roots) == 1, "missing or duplicated LVGL source tree")
    amy = next(item for item in entries if str(item["file"]).replace("\\", "/").endswith("/src/amy.c"))
    for flag in ("AMY_SAMPLE_RATE=48000", "AMY_BLOCK_SIZE=256", "AMY_PATCH_CHECKED_RESOURCE_ADMISSION=1", "AMY_EXCLUSIVE_FM_PHASE_RESTART=1"):
        require(flag in amy["command"], flag)
    firmware = (build / "firmware.bin").read_bytes()
    require(len(firmware) > 0, "missing firmware")
    require((b"CAPTURE codec=" in firmware) == (capture_enabled and not capture_bound),
            "G0 capture serial diagnostics gate")
    for marker in (b"CAPTURE state=", b"CAPTURE_SAVED"):
        require((marker in firmware) == capture_bound, "G0.1 serial diagnostics gate: " + marker.decode())
    require((b"ENGINE active=" in firmware) == sample_enabled, "G1 serial diagnostics gate")
    require((b"SAMPLER voices=" in firmware) == g2, "G2 PCM diagnostics gate")
    require((b"GRAIN emitters=" in firmware) == granular, "G3 granular diagnostics gate")
    if args.sound_editor:
        require(args.full_factory and args.harmony and args.unified_engine and args.voices==8, "editor requires qualified factory baseline")
        require(b"SMK-P4 PERFORMANCE 0.15" in (build / "firmware.bin").read_bytes(), "missing 0.15 firmware identity")
        memory_map = (build / "firmware.map").read_text(encoding="utf-8", errors="replace")
        require(re.search(r"^\s+0x[0-9a-f]+\s+smkp4_lvgl_pool\s*$", memory_map, re.M),
                "missing linked LVGL PSRAM pool hook")
        require(".bss.work_mem_int." not in memory_map, "LVGL still reserves a static internal pool")
    elif args.full_factory:
        require(args.harmony and args.unified_engine and args.voices==8, "factory requires harmony and reusable eight voices")
        require(b"SMK-P4 FACTORY 0.10 EXPERIMENTAL" in (build / "firmware.bin").read_bytes(), "missing0.10 identity")
    elif args.harmony:
        require(args.unified_engine and args.voices==8, "harmony requires unified eight voices")
        require(b"SMK-P4 HARMONY 0.9 EXPERIMENTAL" in (build / "firmware.bin").read_bytes(), "missing0.9 identity")
    elif args.unified_engine:
        require(b"SMK-P4 UNIFIED 0.8 CANDIDATE" in (build / "firmware.bin").read_bytes(), "missing0.8 firmware UI identity")
    print("PASS: effective Blueprint target, electrical gates, live adapter, single LVGL, pool128KB, AMY48000/256")
    print("MANUAL: compilation does not qualify physical audio, USB, touch, memory or deadlines")


if __name__ == "__main__":
    main()
