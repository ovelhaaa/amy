"""Qualify the staged Pages artifact in real Chromium, using a loopback HTTP server."""
import argparse
import base64
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
import platform
from pathlib import Path
from threading import Thread
from urllib.parse import urlsplit

from playwright.sync_api import expect, sync_playwright

HERE = Path(__file__).resolve().parent


class Handler(SimpleHTTPRequestHandler):
    extensions_map = {**SimpleHTTPRequestHandler.extensions_map, ".mjs": "text/javascript",
                      ".wasm": "application/wasm"}

    def log_message(self, *_args):
        pass

    def do_GET(self):
        path = urlsplit(self.path).path
        if path.startswith("/qualification/"):
            match = {"live.mjs": HERE / "test/live.mjs",
                     "reference.mjs": HERE / "test/reference.mjs",
                     "capture.mjs": HERE / "test/capture.mjs",
                     "response.mjs": HERE / "test/response.mjs"}
            script = match.get(path.split("/")[-1])
            if script and script.is_file():
                self.send_response(200)
                self.send_header("Content-Type", "text/javascript")
                self.end_headers()
                self.wfile.write(script.read_bytes())
                return
        super().do_GET()


def write_report(path, report):
    if path:
        path.parent.mkdir(parents=True, exist_ok=True)
        temporary = path.with_suffix(path.suffix + ".tmp")
        temporary.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        temporary.replace(path)


def run(args):
    options = {"profile": args.profile, "duration": args.soak, "scenario": args.scenario,
               "family": args.family, "pressure": args.pressure, "contention": args.contention,
               "responseCycles": args.response_cycles, "velocity": args.velocity, "gainTrace": bool(args.gain_trace)}
    report = {"status": "running", "options": options,
              "environment": {"system": platform.platform(), "processor": platform.processor(),
                              "logicalCPUs": os.cpu_count(), "headless": True},
              "limitations": ["Chromium headless and software loopback; physical MIDI and DAC latency unmeasured"]}
    write_report(args.report, report)
    server = ThreadingHTTPServer(("127.0.0.1", 0), partial(Handler, directory=args.root))
    Thread(target=server.serve_forever, daemon=True).start()
    errors = []
    try:
        url = args.url or f"http://127.0.0.1:{server.server_port}/{args.path.strip('/')}/"
        with sync_playwright() as playwright:
            browser = playwright.chromium.launch(executable_path=os.environ.get("CHROMIUM"))
            page = browser.new_page()
            page.on("pageerror", lambda error: errors.append(str(error)))
            page.on("response", lambda response: errors.append(f"{response.status} {response.url}")
                    if response.status >= 400 else None)
            page.on("console", lambda message: errors.append(message.text) if message.type == "error" else None)
            page.goto(url)
            manifest = page.request.get(url + "build.json").json()
            assets = url + manifest["assets"] + "/"
            report["build"] = {key: manifest[key] for key in ("revision", "romSha256", "wasmSha256", "sourceSha256", "profile", "assets")}
            report["environment"]["chromium"] = browser.version
            assert page.request.get(assets + "p4my.wasm").headers["content-type"].split(";")[0] == "application/wasm"
            assert manifest["profile"]["patchCount"] == 229
            contract = manifest["parameterContract"]
            assert contract["version"] == 1 and contract["totalCount"] == 61
            assert contract["patchParameterCount"] == 58 and contract["sessionParameterCount"] == 3
            assert manifest["profile"]["parameterCount"] == 58
            session_ids = {d["numericId"] for d in contract["descriptors"] if d["scope"] == "session"}
            assert session_ids == {64, 65, 66}
            patches_by_id = {p["id"]: p for p in manifest["patches"]}
            assert len(patches_by_id[0]["parameters"]) > 10
            assert len(patches_by_id[128]["parameters"]) > 25
            assert all(not (session_ids & set(p["parameters"])) for p in manifest["patches"])
            print("Chromium", browser.version, url, flush=True)
            if not args.soak_only and not args.response_cycles:
                verify_ui(page, args.profile)
                if args.reference:
                    result = continuity(page, args.reference, assets, args.profile)
                    worst = max(channel["peakDifference"] for pair in result["deterministic"].values() for channel in pair)
                    cross_count = len(result.get("crossLibm", {}))
                    print(f"PCM continuity: {len(result['deterministic'])} deterministic fixtures (worst {worst} LSB), {cross_count} cross-libm fixture(s)", flush=True)
                    args.reference_report.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
            # The qualification script is served locally, while imports come from the deployed artifact.
            if not args.url:
                page.evaluate("""async ([assets, options]) => {
                    const {setup} = await import("/qualification/live.mjs");
                    await setup(assets, options);
                }""", [assets, options])
                page.locator("#qualification-start").click()
                page.wait_for_function("window.qualificationDone || window.qualificationError",
                                       timeout=(args.soak + args.response_cycles * 2 + 45) * 1000)
                report["live"] = page.evaluate("window.qualificationDone || window.qualificationReport")
                if args.gain_trace:
                    trace = page.evaluate("window.gainTrace")
                    assert trace and trace.get("events") and 0 < trace["blocks"] <= 10000, "Invalid gain trace"
                    events = []
                    for block, kind, *values in trace["events"]:
                        if kind == "load":
                            events.append(f"{block} panic")
                        if kind in ("sustain", "bend"):
                            values = [values[0], values[2]]
                        events.append(" ".join(map(str, [block, kind, *values])))
                    args.gain_trace.parent.mkdir(parents=True, exist_ok=True)
                    args.gain_trace.write_text(str(trace["blocks"]) + "\n" + "\n".join(events) + "\n",
                                               encoding="ascii")
                failure = page.evaluate("window.qualificationError")
                if failure:
                    raise AssertionError(failure)
            assert not errors, errors
        report["status"] = "passed"
    except BaseException as error:
        report["status"] = "failed"
        report["error"] = str(error)
        raise
    finally:
        write_report(args.report, report)
        live = report.get("live") or {}
        metrics = live.get("metrics") or {}
        print(json.dumps({"status": report["status"], "profile": args.profile, "path": str(args.report),
                          "underruns": metrics.get("underruns"), "missingFrames": metrics.get("missingFrames"),
                          "overruns": metrics.get("overruns"), "clipped": (live.get("state") or {}).get("clipped"),
                          "error": report.get("error")}), flush=True)
        server.shutdown()
        server.server_close()


def verify_ui(page, profile):
    start, stop = page.locator("#start"), page.locator("#stop")
    phase, active = page.locator("#phase"), page.locator("#active")
    expect(start).to_be_enabled(timeout=10000)
    page.locator("#family").select_option("1")
    page.locator("#search").fill("BRASS SET")
    expect(page.locator("#patch option")).to_have_count(1)
    page.locator("#patch").select_option("0")
    profile_select = page.locator("#latency-profile")
    expect(profile_select.locator("option")).to_have_count(4)
    profile_select.select_option(profile)
    start.click()
    expect(phase).to_have_text("Ativo", timeout=10000)
    expect(page.locator("#patch-state")).to_contain_text("aplicado #0")
    expect(profile_select).to_be_disabled()
    expect(page.locator("#audio-metrics")).to_contain_text(profile.capitalize())
    with page.expect_download() as download:
        page.locator("#export-performance").click()
    assert json.loads(download.value.path().read_text(encoding="utf-8"))["config"]["id"] == profile
    page.locator("h1").click()
    page.keyboard.down("a")
    expect(active).to_have_text("1 nota ativa")
    page.locator("#octave").select_option("5")
    page.keyboard.up("a")
    expect(active).to_have_text("0 notas ativas")
    assert page.locator(".key").last.evaluate(
        "(key) => key.getBoundingClientRect().right <= key.parentElement.getBoundingClientRect().right + 1"
    ), "Last key overflows the keyboard"
    page.locator(".key").first.hover()
    page.mouse.down()
    expect(active).to_have_text("1 nota ativa")
    page.mouse.up()
    expect(active).to_have_text("0 notas ativas")
    page.locator("h1").click()
    page.keyboard.down("a")
    expect(active).to_have_text("1 nota ativa")
    page.evaluate("dispatchEvent(new Event('blur'))")
    expect(active).to_have_text("0 notas ativas")
    page.keyboard.up("a")
    verify_inspector(page)
    verify_midi(page, active, phase)
    stop.click()
    expect(phase).to_have_text("Parado")
    expect(profile_select).to_be_enabled()
    page.reload()
    expect(profile_select).to_have_value(profile)
    page.locator("#safe-profile").click()
    expect(profile_select).to_have_value("safe")


def verify_inspector(page):
    panel = page.locator("#parameters")
    family = panel.locator("[data-control=family]")
    group = panel.locator("[data-control=group]")
    parameter = panel.locator("[data-control=parameter]")
    readback = panel.locator("[data-control=readback]")
    family.select_option("juno")
    group.select_option("filter")
    parameter.select_option("0")
    expect(panel.locator("[data-control=description]")).to_contain_text("juno.filter.cutoff")
    cutoff = panel.get_by_role("spinbutton", name="Filter cutoff (valor exato)")
    cutoff.fill("1500")
    cutoff.press("Tab")
    expect(readback).to_contain_text("Aplicado 1.500")
    expect(readback).to_contain_text("Override ativo")
    cutoff.fill("0")
    cutoff.press("Tab")
    expect(readback).to_contain_text("Valor fora do domínio")
    expect(readback).to_contain_text("Aplicado 1.500")
    with page.expect_download() as download:
        panel.locator("[data-control=exportJson]").click()
    snapshot = json.loads(download.value.path().read_text(encoding="utf-8"))
    assert snapshot["version"] == 1 and len(snapshot["parameters"]) == 61
    first = snapshot["parameters"][0]
    assert first["requested"] == 0 and first["state"]["applied"] == 1500 and first["state"]["overridden"]
    panel.locator("[data-control=restore]").click()
    expect(readback).not_to_contain_text("Override ativo")
    group.select_option("")
    family.select_option("fm")
    parameter.select_option("11")
    expect(panel.locator("[data-control=availability]")).to_have_text("Indisponível neste patch")


def verify_midi(page, active, phase):
    # Inject the Web MIDI boundary, independently of access to a physical controller.
    page.evaluate("""() => {
        const port = {id: "test-port", name: "MIDI test port", state: "connected"};
        const access = {inputs: new Map([[port.id, port]])};
        Object.defineProperty(navigator, "requestMIDIAccess", {configurable: true, value: async options => {
            if (options.sysex !== false) throw Error("Unexpected SysEx request");
            return access;
        }});
        window.testMidi = {
            packet: (...data) => port.onmidimessage({data: Uint8Array.from(data), timeStamp: performance.now()}),
            connect: yes => {
                port.state = yes ? "connected" : "disconnected";
                access.onstatechange({port});
            }
        };
    }""")
    page.locator("#midi-enable").click()
    expect(page.locator("#midi-status")).to_have_text("Conectado")
    page.locator("#midi-channel").select_option(label="3")
    expect(page.locator("#midi-channel")).to_have_value("3")
    expect(phase).to_have_text("Ativo")
    page.evaluate("testMidi.packet(0x92, 60, 99)")
    expect(active).to_have_text("1 nota ativa")
    page.evaluate("testMidi.packet(0xB2, 64, 127); testMidi.packet(0x92, 60, 0)")
    expect(page.locator("#diagnostics")).to_contain_text("Ligado")
    expect(active).to_have_text("1 nota ativa")
    page.evaluate("testMidi.packet(0xB2, 123, 0)")
    expect(active).to_have_text("0 notas ativas")
    page.evaluate("testMidi.packet(0x92, 61, 127)")
    expect(active).to_have_text("1 nota ativa")
    page.evaluate("testMidi.packet(0xB2, 64, 127); testMidi.packet(0x82, 61, 0)")
    expect(page.locator("#diagnostics")).to_contain_text("Ligado")
    expect(active).to_have_text("1 nota ativa")
    page.evaluate("testMidi.connect(false)")
    expect(page.locator("#midi-status")).to_have_text("Aguardando dispositivo")
    expect(active).to_have_text("0 notas ativas")
    expect(page.locator("#diagnostics")).to_contain_text("Desligado")
    page.evaluate("testMidi.connect(true)")
    expect(page.locator("#midi-status")).to_have_text("Conectado")
    expect(phase).to_have_text("Ativo")
    page.evaluate("testMidi.packet(0x92, 62, 127)")
    expect(active).to_have_text("1 nota ativa")
    page.evaluate("testMidi.packet(0xB2, 120, 0)")
    expect(active).to_have_text("0 notas ativas")


def continuity(page, reference, assets, profile):
    fixtures = json.loads((HERE / "fixtures.json").read_text())
    cross_path = HERE / "fixtures_cross_libm.json"
    cross_fixtures = json.loads(cross_path.read_text()) if cross_path.is_file() else []
    module_url = assets + "p4my.wasm"
    page.evaluate("""async ([url, assets]) => {
        window.reference = await import("/qualification/reference.mjs");
        window.referenceWasm = await WebAssembly.compileStreaming(fetch(url));
        window.referenceAssets = assets;
    }""", [module_url, assets])
    deterministic = {}
    for fixture in fixtures:
        pcm = (reference / (fixture["name"] + ".native.s16le")).read_bytes()
        metrics = page.evaluate("""([fixture, reference, profile]) =>
            window.reference.compare(window.referenceWasm, window.referenceAssets, fixture, reference, profile)
        """, [fixture, base64.b64encode(pcm).decode("ascii"), profile])
        deterministic[fixture["name"]] = metrics
        for channel in metrics:
            assert channel["peakDifference"] == 0 and channel["rmsDifference"] == 0, deterministic
    cross_libm = {}
    for fixture in cross_fixtures:
        pcm = (reference / (fixture["name"] + ".native.s16le")).read_bytes()
        metrics = page.evaluate("""([fixture, reference, profile]) =>
            window.reference.compare(window.referenceWasm, window.referenceAssets, fixture, reference, profile)
        """, [fixture, base64.b64encode(pcm).decode("ascii"), profile])
        tol = fixture["tolerance"]
        for channel in metrics:
            assert channel["peakDifference"] <= tol["samplePeak"] and channel["rmsDifference"] <= tol["differenceRms"], metrics
        cross_libm[fixture["name"]] = {
            "classification": fixture["classification"],
            "cause": fixture["cause"],
            "tolerance": tol,
            "channels": metrics,
        }
    return {"deterministic": deterministic, "crossLibm": cross_libm}


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("root", type=Path)
    cli.add_argument("--path", default="amy/p4my-runtime")
    cli.add_argument("--url", help="Check the production page over HTTPS")
    cli.add_argument("--soak", type=int, default=0)
    cli.add_argument("--soak-only", action="store_true")
    cli.add_argument("--report", type=Path)
    cli.add_argument("--reference", type=Path)
    cli.add_argument("--reference-report", type=Path, default=Path("build/browser-continuity.json"))
    cli.add_argument("--profile", choices=("performance", "balanced", "relaxed", "safe"), default="safe")
    cli.add_argument("--scenario", choices=("basic", "edits", "pressure", "patch", "mixed"), default="mixed")
    cli.add_argument("--family", choices=("juno", "fm", "both"), default="both")
    cli.add_argument("--pressure", type=int, default=300)
    cli.add_argument("--velocity", type=int, choices=range(1, 128), default=56, metavar="1..127")
    cli.add_argument("--contention", action="store_true")
    cli.add_argument("--response-cycles", type=int, default=0,
                     help="PCM response cycles; 35 cycles yield 210 measured events")
    cli.add_argument("--gain-trace", type=Path, help="Export applied commands by render block for Native gain replay")
    args = cli.parse_args()
    if args.gain_trace and not 0 < args.soak <= 48:
        cli.error("gain trace requires a soak of 1–48 seconds for the offline replay bound")
    if args.soak < 0 or not 0 <= args.pressure <= 10000 or not 0 <= args.response_cycles <= 100 or (args.soak_only and not args.soak):
        cli.error("invalid duration or event pressure")
    if args.soak and args.response_cycles:
        cli.error("choose separate soak and response runs")
    run(args)
