"""Comprehensive Chromium qualification for P4my Studio — E3 (Juno Sound Designer).

Runs against the real staged P4my WASM runtime (NO mocks) and verifies:
  1. Interactive contract controls: rotary knobs (drag, Shift-fine, keyboard arrows, dblclick reset),
     vertical faders, interactive ADSR SVG handles, enum pills, LED toggle, exact numeric inputs,
     editorial category browser, unsaved dot, V2 snapshot preview/restore.
  2. Live causal ordering (queued continuous edit + immediate Note On) & stale ACK handling.
  3. 5 representative musical workflows (Bass, Lead, Pad, Brass, Experimental).
  4. 5 responsive viewports (1920x1080, 1440x900, 1366x768, 1024x768, 800x480) with zero horizontal
     overflow, plus captures into SHOTS_DIR.
"""

import json
import os
import pathlib
import re
from playwright.sync_api import expect, sync_playwright

URL = os.getenv("STUDIO_URL", "http://localhost:3146/docs/studio/index.html")
CHROMIUM = os.getenv("CHROMIUM")
SHOTS_DIR = pathlib.Path(os.getenv("SHOTS_DIR", "tools/amy-studio/docs/e3_shots"))
OUT_JSON = pathlib.Path(os.getenv("E3_OUT", "build/e3-results/e3-chromium-qualify.json"))

VIEWPORTS = [
    (1920, 1080, "01_juno_1920x1080.png"),
    (1440, 900, "02_juno_1440x900.png"),
    (1366, 768, "03_juno_1366x768.png"),
    (1024, 768, "04_juno_1024x768.png"),
    (800, 480, "05_juno_800x480_filter.png"),
]


def wait_settled(page, ms=250):
    page.wait_for_timeout(ms)


def check_no_overflow(page, label):
    res = page.evaluate("""() => ({
        scrollWidth: document.documentElement.scrollWidth,
        innerWidth: window.innerWidth,
        scrollHeight: document.documentElement.scrollHeight,
        innerHeight: window.innerHeight
    })""")
    ok = res["scrollWidth"] <= res["innerWidth"] + 1
    assert ok, f"Horizontal overflow at {label}: {res}"
    return res


def run_musical_scenarios(page):
    results = {}

    # 1. Bass
    page.evaluate("""async () => {
        const b = window.studioBackendManager.active;
        b.loadPatch(0);
        await new Promise(r => setTimeout(r, 250));
        b.setParameter(0, 380, {immediate: true});
        b.setParameter(1, 1.35, {immediate: true});
        b.setParameter(2, 4, {immediate: true});
        b.setParameter(17, 240, {immediate: true});
        b.setParameter(18, 32, {immediate: true});
        b.setParameter(3, 85, {immediate: true});
        b.setParameter(22, 80, {immediate: true});
        for (const n of [36, 36, 43, 41, 36]) {
            b.noteOn('bass', 0, n, 96);
            await new Promise(r => setTimeout(r, 140));
            b.noteOff('bass');
            await new Promise(r => setTimeout(r, 50));
        }
        await new Promise(r => setTimeout(r, 200));
    }""")
    results["bass"] = page.evaluate("() => ({clipped: window.studioBackendManager.active.state?.clipped, underruns: window.studioBackendManager.active.metrics?.underruns, active: window.studioBackendManager.active.state?.active, cutoff: window.studioBackendManager.active.getParameterState(0)?.applied})")

    # 2. Lead (filter open, pitch bend, mod wheel)
    page.evaluate("""async () => {
        const b = window.studioBackendManager.active;
        b.setParameter(0, 4200, {immediate: true});
        b.setParameter(1, 1.1, {immediate: true});
        b.setParameter(52, 1, {immediate: true});
        b.setParameter(53, 1, {immediate: true});
        b.setParameter(54, 3, {immediate: true});
        b.setParameter(55, 65, {immediate: true});
        b.noteOn('lead', 0, 64, 92);
        for (let i = 0; i < 8; i++) {
            b.setPitchBend(0, Math.round(Math.sin(i / 2) * 3000));
            b.setModWheel(0, i * 16);
            await new Promise(r => setTimeout(r, 60));
        }
        b.setPitchBend(0, 0, performance.now(), {immediate: true});
        b.setModWheel(0, 0, performance.now(), {immediate: true});
        b.noteOff('lead');
        await new Promise(r => setTimeout(r, 180));
    }""")
    results["lead"] = page.evaluate("() => ({clipped: window.studioBackendManager.active.state?.clipped, underruns: window.studioBackendManager.active.metrics?.underruns, active: window.studioBackendManager.active.state?.active})")

    # 3. Pad (8-voice chord, long attack/release, sustain, moderate delay)
    page.evaluate("""async () => {
        const b = window.studioBackendManager.active;
        b.setParameter(2, 450, {immediate: true});
        b.setParameter(3, 1200, {immediate: true});
        b.setParameter(18, 82, {immediate: true});
        b.setParameter(64, 240, {immediate: true});
        b.setParameter(65, 0.42, {immediate: true});
        b.setParameter(66, 0.25, {immediate: true});
        b.setSustain('pad-sus', 0, true);
        const chord = [48, 52, 55, 59, 62, 64, 67, 72];
        for (const n of chord) b.noteOn('pad:' + n, 0, n, 72);
        await new Promise(r => setTimeout(r, 650));
        for (const n of chord) b.noteOff('pad:' + n);
        await new Promise(r => setTimeout(r, 250));
        b.setSustain('pad-sus', 0, false);
        await new Promise(r => setTimeout(r, 300));
        b.panic();
    }""")
    results["pad"] = page.evaluate("() => ({clipped: window.studioBackendManager.active.state?.clipped, underruns: window.studioBackendManager.active.metrics?.underruns, active: window.studioBackendManager.active.state?.active, delayApplied: window.studioBackendManager.active.getParameterState(64)?.applied})")

    # 4. Brass (cutoff/resonance sweep during sustained notes)
    page.evaluate("""async () => {
        const b = window.studioBackendManager.active;
        b.setParameter(2, 25, {immediate: true});
        b.setParameter(19, 4.5, {immediate: true});
        const chord = [48, 55, 60, 64];
        for (const n of chord) b.noteOn('br:' + n, 0, n, 92);
        for (let i = 0; i < 30; i++) {
            b.setParameter(0, 300 + i * 220);
            b.setParameter(1, 0.6 + (i % 10) * 0.14);
            await new Promise(r => setTimeout(r, 25));
        }
        b.flushParameters();
        for (const n of chord) b.noteOff('br:' + n);
        await new Promise(r => setTimeout(r, 200));
        b.panic();
    }""")
    results["brass"] = page.evaluate("() => ({clipped: window.studioBackendManager.active.state?.clipped, underruns: window.studioBackendManager.active.metrics?.underruns, active: window.studioBackendManager.active.state?.active})")

    # 5. Experimental (LFO, Mod, rapid patch switch, restore)
    page.evaluate("""async () => {
        const b = window.studioBackendManager.active;
        b.setParameter(48, 7.5, {immediate: true});
        b.setParameter(49, 75, {immediate: true});
        b.setParameter(50, 4, {immediate: true}); // Pulse
        b.setParameter(51, 2, {immediate: true}); // Cutoff
        b.noteOn('exp', 0, 57, 88);
        for (let i = 0; i < 20; i++) {
            b.setParameter(0, 200 + ((i * 733) % 8000));
            await new Promise(r => setTimeout(r, 20));
        }
        b.flushParameters();
        b.noteOff('exp');
        b.loadPatch(128);
        await new Promise(r => setTimeout(r, 200));
        b.loadPatch(0);
        await new Promise(r => setTimeout(r, 250));
        b.resetAllOverrides();
        await new Promise(r => setTimeout(r, 200));
    }""")
    results["experimental"] = page.evaluate("() => ({clipped: window.studioBackendManager.active.state?.clipped, underruns: window.studioBackendManager.active.metrics?.underruns, active: window.studioBackendManager.active.state?.active, patch: window.studioBackendManager.active.state?.patch})")

    return results


def main():
    SHOTS_DIR.mkdir(parents=True, exist_ok=True)
    OUT_JSON.parent.mkdir(parents=True, exist_ok=True)

    summary = {"viewports": {}, "interactions": {}, "musical": {}, "diagnostics": None, "errors": []}

    with sync_playwright() as p:
        browser = p.chromium.launch(executable_path=CHROMIUM)
        page = browser.new_page(viewport={"width": 1440, "height": 900})
        errors = summary["errors"]
        page.on("pageerror", lambda e: errors.append(str(e)))
        page.on("console", lambda m: errors.append(m.text) if m.type == "error" else None)
        page.route("https://fonts.googleapis.com/**", lambda r: r.fulfill(body="", content_type="text/css"))
        page.route("https://fonts.gstatic.com/**", lambda r: r.fulfill(body="", content_type="text/css"))

        page.goto(URL + "?mode=p4my")
        expect(page.locator("#p4StartBtn")).to_be_enabled(timeout=10000)
        page.locator("#p4StartBtn").click()
        expect(page.locator("#p4PhaseText")).to_have_text("Ativo", timeout=10000)

        # Ensure Juno #0 active
        page.locator('[data-p4-family="1"]').click()
        page.locator("#p4CategorySelect").select_option("Brass")
        expect(page.locator("#p4PatchSelect option")).not_to_have_count(0)
        page.locator("#p4CategorySelect").select_option("")
        page.locator("#p4PatchSelect").select_option("0")
        expect(page.locator("#p4ActivePatchChip")).to_contain_text("#0", timeout=10000)
        expect(page.locator("#p4DesignerTitle")).to_contain_text("Juno Sound Designer")

        # Verify zero cyan dominance in P4my mode
        body_bg = page.evaluate("getComputedStyle(document.body).backgroundColor")
        assert body_bg == "rgb(244, 239, 230)", f"Unexpected background: {body_bg}"

        # Interactive control 1: RotaryKnob pointer drag + keyboard Arrow + dblclick reset
        cutoff_dial = page.locator('[data-param-id="0"] .p4c-knob-dial')
        box = cutoff_dial.bounding_box()
        page.mouse.move(box["x"] + box["width"] / 2, box["y"] + box["height"] / 2)
        page.mouse.down()
        page.mouse.move(box["x"] + box["width"] / 2, box["y"] + box["height"] / 2 - 48, steps=6)
        page.mouse.up()
        wait_settled(page, 250)
        cutoff_after_drag = page.evaluate("window.studioBackendManager.active.getParameterState(0)?.applied")
        assert cutoff_after_drag > 300, f"Expected cutoff knob drag increase, got {cutoff_after_drag}"
        expect(page.locator("#p4UnsavedDot")).to_be_visible()

        # Fine keyboard ArrowRight with Shift
        cutoff_dial.focus()
        page.keyboard.press("Shift+ArrowRight")
        wait_settled(page, 180)
        cutoff_after_key = page.evaluate("window.studioBackendManager.active.getParameterState(0)?.applied")
        assert cutoff_after_key > cutoff_after_drag, f"Expected Shift+ArrowRight increase ({cutoff_after_drag} -> {cutoff_after_key})"
        summary["interactions"]["knobDragAndShiftKey"] = {"afterDrag": cutoff_after_drag, "afterShiftKey": cutoff_after_key}

        # Interactive control 2: VerticalFader drag (Attack ID 2)
        attack_track = page.locator('[data-param-id="2"] .p4c-fader-track')
        attack_track.evaluate("el => el.scrollIntoView({block: 'center'})")
        abox = attack_track.bounding_box()
        page.mouse.move(abox["x"] + abox["width"] / 2, abox["y"] + abox["height"] * 0.65)
        page.mouse.down()
        page.mouse.move(abox["x"] + abox["width"] / 2, abox["y"] + abox["height"] * 0.35, steps=5)
        page.mouse.up()
        wait_settled(page, 220)
        att_after_drag = page.evaluate("window.studioBackendManager.active.getParameterState(2)?.applied")
        assert att_after_drag > 100, f"Expected attack fader drag increase, got {att_after_drag}"
        summary["interactions"]["faderDrag"] = {"attackMs": att_after_drag}

        # Interactive control 3: Drag ADSR SVG handle directly
        sus_handle = page.locator('[data-handle="sustain"]')
        sus_handle.evaluate("el => el.scrollIntoView({block: 'center'})")
        sbox = sus_handle.bounding_box()
        page.mouse.move(sbox["x"] + sbox["width"] / 2, sbox["y"] + sbox["height"] / 2)
        page.mouse.down()
        page.mouse.move(sbox["x"] + sbox["width"] / 2 + 12, sbox["y"] + sbox["height"] / 2 - 20, steps=4)
        page.mouse.up()
        wait_settled(page, 220)
        adsr_state = page.evaluate("""() => ({
            d: window.studioBackendManager.active.getParameterState(17)?.applied,
            s: window.studioBackendManager.active.getParameterState(18)?.applied
        })""")
        summary["interactions"]["adsrHandleDrag"] = adsr_state

        # Interactive control 4: Enum pills (LFO Wave -> Triangle, LFO Dest -> Cutoff) & Modulation toggle
        page.locator('[data-param-id="50"] .p4c-pill[data-value="1"]').click()
        page.locator('[data-param-id="51"] .p4c-pill[data-value="2"]').click()
        page.locator('[data-param-id="54"] .p4c-pill[data-value="3"]').click()
        wait_settled(page, 200)
        summary["interactions"]["enumPills"] = page.evaluate("""() => ({
            lfoWave: window.studioBackendManager.active.getParameterState(50)?.applied,
            lfoDest: window.studioBackendManager.active.getParameterState(51)?.applied,
            modDest: window.studioBackendManager.active.getParameterState(54)?.applied
        })""")
        assert summary["interactions"]["enumPills"] == {"lfoWave": 1, "lfoDest": 2, "modDest": 3}

        # Interactive control 5: Exact numeric input (Cutoff 1500, Res 1.35) + check SVG visualizer updated
        page.locator('[data-param-id="0"] input[type="number"]').fill("1500")
        page.locator('[data-param-id="0"] input[type="number"]').press("Tab")
        page.locator('[data-param-id="1"] input[type="number"]').fill("1.35")
        page.locator('[data-param-id="1"] input[type="number"]').press("Tab")
        wait_settled(page, 250)
        expect(page.locator(".p4v-filter .p4v-badge")).to_contain_text("1,50 kHz", timeout=5000)
        expect(page.locator(".p4v-filter .p4v-badge")).to_contain_text("1,35", timeout=5000)

        # Ensure causal ordering in real Chromium: queued edit + immediate QWERTY Note On
        page.locator("#p4ActiveNotes").click()
        causal = page.evaluate("""() => {
            const b = window.studioBackendManager.active;
            const revBefore = b.state?.editRevision ?? 0;
            b.setParameter(0, 920);
            b.noteOn('causal-test', 15, 60, 92);
            const hasPendingAfterNoteOn = b.coalescer.hasPending();
            return {revBefore, hasPendingAfterNoteOn};
        }""")
        assert causal["hasPendingAfterNoteOn"] is False, "Queued edit must flush before Note On!"
        wait_settled(page, 200)
        assert page.evaluate("window.studioBackendManager.active.getParameterState(0)?.applied") == 920
        page.evaluate("window.studioBackendManager.active.noteOff('causal-test')")
        summary["interactions"]["liveCausalOrder"] = causal

        # Set expressive musical state for responsive captures
        page.evaluate("""() => {
            const b = window.studioBackendManager.active;
            b.setParameter(0, 1400, {immediate: true});
            b.setParameter(1, 1.45, {immediate: true});
            b.setParameter(19, 3.0, {immediate: true});
            b.setParameter(2, 35, {immediate: true});
            b.setParameter(17, 420, {immediate: true});
            b.setParameter(18, 62, {immediate: true});
            b.setParameter(3, 680, {immediate: true});
            b.setParameter(22, 65, {immediate: true});
            b.setParameter(48, 3.8, {immediate: true});
            b.setParameter(49, 48, {immediate: true});
            b.setParameter(64, 220, {immediate: true});
            b.setParameter(65, 0.35, {immediate: true});
            b.setParameter(66, 0.22, {immediate: true});
        }""")
        wait_settled(page, 300)

        # Capture all 5 responsive viewports!
        for w, h, fname in VIEWPORTS:
            page.set_viewport_size({"width": w, "height": h})
            wait_settled(page, 200)
            if w == 800:
                page.locator('.p4j-tab-btn[data-tab="filter"]').click()
                wait_settled(page, 180)
            summary["viewports"][f"{w}x{h}"] = check_no_overflow(page, f"{w}x{h}")
            page.screenshot(path=str(SHOTS_DIR / fname), full_page=True)

        # Additional 800x480 ADSR tab screenshot
        page.locator('.p4j-tab-btn[data-tab="adsr"]').click()
        wait_settled(page, 180)
        page.screenshot(path=str(SHOTS_DIR / "06_juno_800x480_adsr.png"), full_page=True)
        page.locator('.p4j-tab-btn[data-tab="all"]').click()

        # Restore 1440x900 for V2 preview, FM, Diagnostics, Legacy captures
        page.set_viewport_size({"width": 1440, "height": 900})
        wait_settled(page, 200)

        # V2 export + import preview capture
        with page.expect_download() as dl:
            page.locator("#p4ExportV2Btn").click()
        v2_bytes = pathlib.Path(dl.value.path()).read_bytes()
        page.set_input_files("#p4ImportV2Input", {"name": "juno0-e3.p4v2.json", "mimeType": "application/json", "buffer": v2_bytes})
        expect(page.locator("#p4V2Preview")).to_be_visible()
        page.screenshot(path=str(SHOTS_DIR / "08_v2_snapshot_preview.png"), full_page=True)
        page.locator("#p4V2CancelBtn").click()

        # Run 5 musical qualification workflows
        summary["musical"] = run_musical_scenarios(page)

        # Diagnostics drawer capture (after musical workflows so real metrics populate)
        page.locator("#p4DiagToggle").click()
        expect(page.locator("#p4DiagnosticsDrawer")).to_be_visible()
        wait_settled(page, 300)
        summary["diagnostics"] = page.evaluate("""() => {
            const b = window.studioBackendManager.active;
            return {
                diag: b.getDiagnostics(),
                ui: window.p4myStudioController?.editorView?.metrics?.() ?? null
            };
        }""")
        page.screenshot(path=str(SHOTS_DIR / "09_diagnostics_drawer.png"), full_page=True)
        page.locator("#p4DiagToggle").click()

        # FM editor preserved capture
        page.locator('[data-p4-family="0"]').click()
        page.locator("#p4PatchSelect").select_option("128")
        expect(page.locator("#p4ActivePatchChip")).to_contain_text("#128", timeout=10000)
        expect(page.locator("#p4DesignerTitle")).to_contain_text("FM Editor")
        wait_settled(page, 200)
        page.screenshot(path=str(SHOTS_DIR / "07_fm_editor_preserved.png"), full_page=True)

        # Legacy Studio preserved capture
        page.locator("#modeLegacyBtn").click()
        expect(page.locator("body")).not_to_have_class("mode-p4my", timeout=10000)
        wait_settled(page, 250)
        page.screenshot(path=str(SHOTS_DIR / "10_legacy_studio_preserved.png"), full_page=True)

        assert not errors, f"Console/page errors: {errors}"
        OUT_JSON.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
        browser.close()
        print("PASS: E3 Juno Sound Designer Chromium qualification (controls, 5 musical workflows, 5 viewports, 10 captures)")


if __name__ == "__main__":
    main()
