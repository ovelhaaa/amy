"""End-to-end Chromium integration test for P4my Studio Reference (E2.5H).

Covers the 18 primary integration scenarios and the 10 fault/edge-case scenarios
from E2.5 Section 12 against a staged Studio + P4my Live Lab deployment.
"""

import json
import os
import pathlib
import re
from playwright.sync_api import expect, sync_playwright

URL = os.getenv("STUDIO_URL", "http://localhost:3145/docs/studio/index.html")
CHROMIUM = os.getenv("CHROMIUM")
SHOTS_DIR = os.getenv("SHOTS_DIR")


def main():
    if SHOTS_DIR:
        pathlib.Path(SHOTS_DIR).mkdir(parents=True, exist_ok=True)

    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(executable_path=CHROMIUM)
        page = browser.new_page(viewport={"width": 1440, "height": 900})
        errors = []
        page.on("pageerror", lambda e: errors.append(str(e)))
        page.on("console", lambda m: errors.append(m.text) if m.type == "error" else None)
        page.route("https://fonts.googleapis.com/**", lambda r: r.fulfill(body="", content_type="text/css"))
        page.route("https://fonts.gstatic.com/**", lambda r: r.fulfill(body="", content_type="text/css"))

        # 1. Open Studio & switch to P4my Reference mode
        page.goto(URL)
        page.wait_for_selector("#modeP4myBtn")
        page.locator("#modeP4myBtn").click()
        expect(page.locator("body")).to_have_class("mode-p4my", timeout=10000)
        expect(page.locator("#p4StartBtn")).to_be_enabled(timeout=10000)
        page.locator("#p4StartBtn").click()
        expect(page.locator("#p4PhaseText")).to_have_text("Ativo", timeout=10000)

        # Verify visual identity (off-white chassis, zero horizontal overflow)
        bg = page.evaluate("getComputedStyle(document.body).backgroundColor")
        assert bg == "rgb(244, 239, 230)", f"Unexpected P4my chassis background: {bg}"
        assert page.evaluate("document.documentElement.scrollWidth <= window.innerWidth + 1"), "Horizontal overflow detected"

        # 2. Select Juno patch #0
        page.locator('[data-p4-family="1"]').click()
        page.locator("#p4PatchSelect").select_option("0")
        expect(page.locator("#p4ActivePatchChip")).to_contain_text("#0", timeout=10000)
        expect(page.locator("#p4ActivePatchChip")).to_contain_text("Juno")
        expect(page.locator("#p4PhaseText")).to_have_text("Ativo", timeout=10000)

        # 3. Play a note via virtual keyboard / QWERTY
        page.locator("#p4ActiveNotes").click()
        page.keyboard.down("a")
        expect(page.locator("#p4ActiveNotes")).to_have_text("1 nota ativa", timeout=5000)

        # 4 & 5. Edit cutoff (0) & resonance (1) and confirm real readback
        cutoff_card = page.locator('[data-param-id="0"]')
        cutoff_input = cutoff_card.locator('input[type="number"]')
        cutoff_input.fill("1500")
        cutoff_input.press("Tab")
        expect(cutoff_card).to_contain_text("1.500 Hz", timeout=5000)
        expect(cutoff_card).to_have_class(re.compile(r"\bis-overridden\b"), timeout=5000)

        res_card = page.locator('[data-param-id="1"]')
        res_input = res_card.locator('input[type="number"]')
        res_input.fill("1.25")
        res_input.press("Tab")
        expect(res_card).to_contain_text("1,25", timeout=5000)
        expect(page.locator("#p4OverrideChip")).to_contain_text("2 patch", timeout=5000)

        if SHOTS_DIR:
            page.screenshot(path=str(pathlib.Path(SHOTS_DIR, "01_p4my_juno_editor.png")), full_page=True)

        # 13. Export V2 snapshot (JSON envelope)
        with page.expect_download() as dl:
            page.locator("#p4ExportV2Btn").click()
        v2_bytes = pathlib.Path(dl.value.path()).read_bytes()
        v2_json = json.loads(v2_bytes)
        assert v2_json["format"] == "p4my-v2-snapshot" and v2_json["patchId"] == 0 and v2_json["overrideCount"] == 2

        # 6. Restore single parameter and remaining patch overrides
        res_card.locator(".p4-param-reset").click()
        expect(res_card).not_to_have_class(re.compile(r"\bis-overridden\b"), timeout=5000)
        page.locator("#p4ResetAllBtn").click()
        expect(page.locator("#p4OverrideChip")).to_contain_text("0 patch", timeout=5000)
        page.keyboard.up("a")
        expect(page.locator("#p4ActiveNotes")).to_have_text("0 notas ativas", timeout=5000)

        # 14. Import & restore compatible V2 snapshot (+ preview screenshot)
        page.set_input_files("#p4ImportV2Input", {
            "name": "juno0.p4v2.json", "mimeType": "application/json", "buffer": v2_bytes
        })
        expect(page.locator("#p4V2Preview")).to_be_visible()
        expect(page.locator("#p4V2ConfirmBtn")).to_be_enabled()
        if SHOTS_DIR:
            page.screenshot(path=str(pathlib.Path(SHOTS_DIR, "03_p4my_v2_snapshot.png")), full_page=True)
        page.locator("#p4V2ConfirmBtn").click()
        expect(page.locator("#p4V2Preview")).to_be_hidden()
        expect(page.locator("#p4OverrideChip")).to_contain_text("2 patch", timeout=5000)
        expect(cutoff_card).to_contain_text("1.500 Hz", timeout=5000)

        # Edge: reject legacy S3P file explicitly
        page.set_input_files("#p4ImportV2Input", {
            "name": "old.s3p", "mimeType": "application/octet-stream", "buffer": b"S3P\x01\x00{}"
        })
        expect(page.locator("#p4ErrorBanner")).to_be_visible()
        expect(page.locator("#p4ErrorText")).to_contain_text("Legacy")
        page.locator("#p4ErrorBanner button").click()

        # Edge: invalid parameter value rejected without changing applied readback
        cutoff_input.fill("0")
        cutoff_input.press("Tab")
        expect(cutoff_card).to_contain_text("Valor fora do domínio", timeout=5000)
        expect(cutoff_card).to_contain_text("1.500 Hz")

        # Edge: unknown parameter ID rejected via backend
        unknown_res = page.evaluate("window.studioBackendManager.active.setParameter(58, 1)")
        assert unknown_res is None

        # 7 & 8. Select FM patch #128, edit algorithm (idle) & operator controls
        page.locator('[data-p4-family="0"]').click()
        page.locator("#p4PatchSelect").select_option("128")
        expect(page.locator("#p4ActivePatchChip")).to_contain_text("#128", timeout=10000)
        expect(page.locator("#p4PhaseText")).to_have_text("Ativo", timeout=10000)
        algo_select = page.locator('[data-param-id="57"] select')
        algo_select.select_option("5")
        expect(page.locator('[data-param-id="57"]')).to_contain_text("5", timeout=5000)
        op2_level = page.locator('[data-param-id="5"] input[type="number"]')
        op2_level.fill("55")
        op2_level.press("Tab")
        expect(page.locator('[data-param-id="5"]')).to_contain_text("55 %", timeout=5000)
        # Edge: unavailable Juno param absent from FM view / unavailable in backend
        assert page.evaluate("window.studioBackendManager.active.getParameterState(0)") is None

        if SHOTS_DIR:
            page.screenshot(path=str(pathlib.Path(SHOTS_DIR, "02_p4my_fm_editor.png")), full_page=True)

        # Open Diagnostics drawer & capture screenshot
        page.locator("#p4DiagToggle").click()
        expect(page.locator("#p4DiagnosticsDrawer")).to_be_visible()
        page.wait_for_timeout(300)
        if SHOTS_DIR:
            page.screenshot(path=str(pathlib.Path(SHOTS_DIR, "04_p4my_diagnostics_drawer.png")), full_page=True)
        page.locator("#p4DiagToggle").click()

        # 9 & 10. Injected Web MIDI + sustain
        page.evaluate("""() => {
            const port = {id: "p4-test", name: "SMK25 Test", state: "connected"};
            const access = {inputs: new Map([[port.id, port]])};
            Object.defineProperty(navigator, "requestMIDIAccess", {configurable: true, value: async opts => {
                if (opts.sysex !== false) throw Error("Unexpected sysex");
                return access;
            }});
            window.p4TestMidi = {
                send: (...d) => port.onmidimessage({data: Uint8Array.from(d), timeStamp: performance.now()}),
                connect: yes => { port.state = yes ? "connected" : "disconnected"; access.onstatechange({port}); }
            };
        }""")
        page.locator("#p4MidiEnableBtn").click()
        expect(page.locator("#p4MidiStatus")).to_have_text("Conectado", timeout=5000)
        page.evaluate("p4TestMidi.send(0x90, 60, 96)")
        expect(page.locator("#p4ActiveNotes")).to_have_text("1 nota ativa", timeout=5000)
        page.evaluate("p4TestMidi.send(0xB0, 64, 127); p4TestMidi.send(0x80, 60, 0)")
        expect(page.locator("#p4ActiveNotes")).to_have_text("1 nota ativa", timeout=5000)

        # 11. Rapid parameter changes + queue pressure + stale ACK rejection
        page.evaluate("""() => {
            const b = window.studioBackendManager.active;
            for (let i = 0; i < 40; i++) b.setParameter(5, 30 + i);
            b.flushParameters();
            for (let i = 0; i < 160; i++) b.engine.command("bend", 0, 0, i % 4096);
            b.engine.session.worker.postMessage({type: "batch", commands: [{epoch: Math.max(1, b.engine.epoch - 1), seq: 999999, type: "on", args: [0, 60, 100]}]});
        }""")
        expect(page.locator("#p4PhaseText")).to_have_text("Ativo", timeout=5000)

        # 12. Panic clears held note & sustain
        page.locator("#p4PanicBtn").click()
        expect(page.locator("#p4ActiveNotes")).to_have_text("0 notas ativas", timeout=5000)
        expect(page.locator("#p4PhaseText")).to_have_text("Ativo", timeout=5000)

        # Edge: MIDI disconnect triggers Panic, reconnect resumes cleanly
        page.evaluate("p4TestMidi.send(0x90, 64, 100)")
        expect(page.locator("#p4ActiveNotes")).to_have_text("1 nota ativa", timeout=5000)
        page.evaluate("p4TestMidi.connect(false)")
        expect(page.locator("#p4MidiStatus")).to_have_text("Aguardando dispositivo", timeout=5000)
        expect(page.locator("#p4ActiveNotes")).to_have_text("0 notas ativas", timeout=5000)
        page.evaluate("p4TestMidi.connect(true)")
        expect(page.locator("#p4MidiStatus")).to_have_text("Conectado", timeout=5000)

        # Edge: AudioContext suspend & resume
        page.evaluate("p4TestMidi.send(0x90, 67, 100)")
        expect(page.locator("#p4ActiveNotes")).to_have_text("1 nota ativa", timeout=5000)
        page.evaluate("window.studioBackendManager.active.engine.session.context.suspend()")
        expect(page.locator("#p4ActiveNotes")).to_have_text("0 notas ativas", timeout=5000)
        page.evaluate("window.studioBackendManager.active.engine.session.context.resume()")
        expect(page.locator("#p4PhaseText")).to_have_text("Ativo", timeout=5000)

        # Edge: Rapid patch switching
        page.evaluate("""() => {
            const b = window.studioBackendManager.active;
            b.loadPatch(0); b.loadPatch(128); b.loadPatch(0); b.loadPatch(128);
        }""")
        expect(page.locator("#p4ActivePatchChip")).to_contain_text("#128", timeout=10000)
        expect(page.locator("#p4PhaseText")).to_have_text("Ativo", timeout=10000)

        # 18. Controlled error recovery (processorerror -> stop -> restart cleanly)
        page.evaluate("window.studioBackendManager.active.engine.session.node.dispatchEvent(new Event('processorerror'))")
        expect(page.locator("#p4PhaseText")).to_have_text("Erro", timeout=5000)
        expect(page.locator("#p4StartBtn")).to_be_enabled(timeout=5000)
        page.locator("#p4ErrorBanner button").click()
        page.locator("#p4StartBtn").click()
        expect(page.locator("#p4PhaseText")).to_have_text("Ativo", timeout=10000)
        expect(page.locator("#p4ActiveNotes")).to_have_text("0 notas ativas", timeout=5000)

        # 15 & 16 & 17. Switch to Legacy mode, verify preserved UI & zero stuck notes, then switch back to P4my
        page.locator("#modeLegacyBtn").click()
        expect(page.locator("body")).not_to_have_class("mode-p4my", timeout=10000)
        expect(page.locator("#patchSelect")).to_be_visible()
        assert page.evaluate("window.__studioActiveBackend === 'legacy'")
        if SHOTS_DIR:
            page.screenshot(path=str(pathlib.Path(SHOTS_DIR, "05_legacy_mode_preserved.png")), full_page=True)

        page.locator("#modeP4myBtn").click()
        expect(page.locator("body")).to_have_class("mode-p4my", timeout=10000)
        expect(page.locator("#p4StartBtn")).to_be_enabled(timeout=10000)
        page.locator("#p4StartBtn").click()
        expect(page.locator("#p4PhaseText")).to_have_text("Ativo", timeout=10000)
        expect(page.locator("#p4ActiveNotes")).to_have_text("0 notas ativas", timeout=5000)
        page.locator("#p4StopBtn").click()
        expect(page.locator("#p4PhaseText")).to_have_text("Parado", timeout=5000)

        # Edge: WASM fetch failure & manifest mismatch checked cleanly via isolated page
        bad_page = browser.new_page()
        bad_page.route("https://fonts.googleapis.com/**", lambda r: r.fulfill(body="", content_type="text/css"))
        bad_page.route("https://fonts.gstatic.com/**", lambda r: r.fulfill(body="", content_type="text/css"))
        bad_page.route("**/build.json", lambda r: r.fulfill(
            status=200,
            content_type="application/json",
            body=json.dumps({"abi": 99, "assets": "bad", "parameterContract": {"version": 1, "descriptors": []}})
        ))
        bad_page.goto(URL + "?mode=p4my")
        expect(bad_page.locator("#p4ErrorBanner")).to_be_visible(timeout=10000)
        expect(bad_page.locator("#p4ErrorText")).to_contain_text("ABI incompatível")
        bad_page.close()

        wasm_page = browser.new_page()
        wasm_page.route("https://fonts.googleapis.com/**", lambda r: r.fulfill(body="", content_type="text/css"))
        wasm_page.route("https://fonts.gstatic.com/**", lambda r: r.fulfill(body="", content_type="text/css"))
        wasm_page.route("**/p4my.wasm", lambda r: r.fulfill(status=404, body="missing"))
        wasm_page.goto(URL + "?mode=p4my")
        expect(wasm_page.locator("#p4StartBtn")).to_be_enabled(timeout=10000)
        wasm_page.locator("#p4StartBtn").click()
        expect(wasm_page.locator("#p4ErrorBanner")).to_be_visible(timeout=10000)
        expect(wasm_page.locator("#p4ErrorText")).to_contain_text("404")
        wasm_page.close()

        assert not errors, f"Unexpected page/console errors: {errors}"
        browser.close()
        print("PASS: P4my Studio Reference integration (18 scenarios + edge/fault checks)")


if __name__ == "__main__":
    main()
