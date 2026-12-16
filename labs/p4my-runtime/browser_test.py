"""Qualify the staged Pages artifact in real Chromium, using a loopback HTTP server."""
import argparse
import base64
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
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
        if path == "/qualification/duration":
            self.send_response(200)
            self.end_headers()
            self.wfile.write(str(self.server.soak).encode("ascii"))
            return
        if path.startswith("/qualification/"):
            match = {"live.mjs": HERE / "test/live.mjs",
                     "reference.mjs": HERE / "test/reference.mjs"}
            script = match.get(path.split("/")[-1])
            if script and script.is_file():
                self.send_response(200)
                self.send_header("Content-Type", "text/javascript")
                self.end_headers()
                self.wfile.write(script.read_bytes())
                return
        super().do_GET()


def run(args):
    server = ThreadingHTTPServer(("127.0.0.1", 0), partial(Handler, directory=args.root))
    server.soak = args.soak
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
            def console(message):
                if message.type == "error":
                    errors.append(message.text)
                if message.text.startswith("Soak result"):
                    print(message.text, flush=True)
            page.on("console", console)
            page.goto(url)
            manifest = page.request.get(url + "build.json").json()
            assets = url + manifest["assets"] + "/"
            assert page.request.get(assets + "p4my.wasm").headers["content-type"].split(";")[0] == "application/wasm"
            assert manifest["profile"]["patchCount"] == 229
            print("Chromium", browser.version, url, flush=True)
            if not args.soak_only:
                verify_ui(page)
                if args.reference:
                    result = continuity(page, args.reference, assets)
                    worst = max(channel["peakDifference"] for pair in result.values() for channel in pair)
                    print(f"PCM continuity: {len(result)} fixtures, worst difference {worst} LSB", flush=True)
                    args.reference_report.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
            # The qualification script is served locally, while imports come from the deployed artifact.
            if not args.url:
                page.evaluate("""async assets => {
                    const {setup} = await import("/qualification/live.mjs");
                    await setup(assets);
                }""", assets)
                page.locator("#qualification-start").click()
                page.wait_for_function("window.qualificationDone || window.qualificationError",
                                       timeout=(args.soak + 45) * 1000)
                report = page.evaluate("window.qualificationDone || {error: window.qualificationError}")
                print(json.dumps({"live": report}), flush=True)
                if args.report:
                    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
                assert "error" not in report, report
            assert not errors, errors
    finally:
        server.shutdown()
        server.server_close()


def verify_ui(page):
    start, stop = page.locator("#start"), page.locator("#stop")
    phase, active = page.locator("#phase"), page.locator("#active")
    page.locator("#family").select_option("1")
    page.locator("#search").fill("BRASS SET")
    expect(page.locator("#patch option")).to_have_count(1)
    page.locator("#patch").select_option("0")
    start.click()
    expect(phase).to_have_text("Ativo", timeout=10000)
    expect(page.locator("#patch-state")).to_contain_text("aplicado #0")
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
    verify_midi(page, active, phase)
    stop.click()
    expect(phase).to_have_text("Parado")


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


def continuity(page, reference, assets):
    fixtures = json.loads((HERE / "fixtures.json").read_text())
    module_url = assets + "p4my.wasm"
    page.evaluate("""async ([url, assets]) => {
        window.reference = await import("/qualification/reference.mjs");
        window.referenceWasm = await WebAssembly.compileStreaming(fetch(url));
        window.referenceAssets = assets;
    }""", [module_url, assets])
    result = {}
    for fixture in fixtures:
        pcm = (reference / (fixture["name"] + ".native.s16le")).read_bytes()
        metrics = page.evaluate("""([fixture, reference]) =>
            window.reference.compare(window.referenceWasm, window.referenceAssets, fixture, reference)
        """, [fixture, base64.b64encode(pcm).decode("ascii")])
        result[fixture["name"]] = metrics
        for channel in metrics:
            assert channel["peakDifference"] <= 4 and channel["rmsDifference"] <= 0.5, result
            assert abs(channel["peak"] - channel["referencePeak"]) <= 4, result
            assert abs(channel["rms"] - channel["referenceRms"]) <= 0.5, result
    return result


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
    args = cli.parse_args()
    run(args)
