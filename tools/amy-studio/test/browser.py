"""Run against the Studio server with Playwright and Chromium."""
import os
import re
from playwright.sync_api import sync_playwright

with sync_playwright() as playwright:
    browser = playwright.chromium.launch(executable_path=os.getenv("CHROMIUM"))
    page = browser.new_page()
    errors = []
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.on("console", lambda m: errors.append(m.text) if m.type == "error" else None)
    # Keep the test offline. Fonts are unrelated to WASM and audio.
    page.route("https://fonts.googleapis.com/**", lambda r: r.fulfill(body="", content_type="text/css"))
    page.goto(os.getenv("STUDIO_URL", "http://localhost:3145/"))
    page.wait_for_function("!!window.amy_module")
    page.locator("header.app-header").click(position={"x": 5, "y": 5})
    page.wait_for_timeout(800)
    print(browser.version, page.locator("#audioStatusText").inner_text(), errors, flush=True)
    page.wait_for_function("amyAudioBridge.isPlaying", timeout=6000)
    page.wait_for_timeout(250)
    assert "iv8in1Z" in page.evaluate("amy_c_api.get_synth_commands(1)")
    page.select_option("#patchSelect", "0")
    knob = page.locator('[data-param="filter_cutoff"]')
    assert knob.get_attribute("data-current") == "179.93"
    box = knob.bounding_box()
    x, y = box["x"]+10, box["y"]+10
    page.mouse.move(x, y)
    page.mouse.down()
    page.mouse.move(x, y-30, steps=5)
    page.mouse.up()
    value = page.evaluate("synthStateManager.currentPatch.filter_cutoff")
    assert value > 180
    page.evaluate("synthStateManager.undo()")
    assert knob.get_attribute("data-current") == "179.93"
    page.evaluate("synthStateManager.redo()")
    assert float(knob.get_attribute("data-current")) == value

    def peak():
        return page.evaluate("""() => {
          const bytes = amy_c_api.get_output_buffer();
          if (!bytes?.length) throw Error('PCM unavailable');
          return Math.max(...Array.from(new Int16Array(bytes.buffer), Math.abs));
        }""")

    page.wait_for_timeout(1200)  # exclude the upstream startup bleep
    readback = page.evaluate("amy_c_api.get_synth_commands(1)")
    print(readback)
    assert "iv10in6Z" in readback and "v0w20" in readback
    assert "A30,,1355,0.354,232,0" in readback and "k1,320,0.5,0.5" in readback
    idle = peak()
    page.keyboard.down("z")
    page.wait_for_timeout(220)
    playing = peak()
    page.keyboard.up("z")
    page.wait_for_timeout(1250)
    released = peak()
    page.keyboard.down("x")
    page.wait_for_timeout(150)
    second = peak()
    page.click("#btnPanic")
    page.keyboard.up("x")
    page.wait_for_timeout(1250)
    stopped = peak()
    print("PCM peaks", idle, playing, released, second, stopped, errors)
    assert min(playing, second) > 100
    assert max(idle, released, stopped) < min(playing, second) / 10
    # Suspend while holding a note, release during suspension, and resume
    # without another keyboard/pointer gesture. Check actual WASM PCM.
    page.keyboard.down("z")
    page.wait_for_timeout(220)
    before_suspend = peak()
    assert before_suspend > 100
    page.evaluate("amyAudioBridge.context.suspend()")
    page.wait_for_function("!amyAudioBridge.isPlaying && amyAudioBridge.suspended")
    page.keyboard.up("z")
    page.evaluate("amyAudioBridge.context.resume()")
    page.wait_for_function("amyAudioBridge.isPlaying && !amyAudioBridge.suspended", timeout=6000)
    page.wait_for_timeout(1250)
    after_resume = peak()
    assert after_resume < before_suspend / 10
    page.keyboard.down("x")
    page.wait_for_timeout(220)
    assert peak() > 100
    page.keyboard.up("x")
    page.wait_for_timeout(1250)
    assert peak() < before_suspend / 10
    print("Suspension PCM", before_suspend, after_resume, errors)
    # Exercise the actual serializer, input handler, confirmation and WASM read-back.
    page.evaluate("""() => {
        synthStateManager.setParam('filter_cutoff', 550);
        synthStateManager.setParam('amp_attack', 15);
        synthStateManager.setParam('reverb_level', 0.4);
    }""")
    with page.expect_download() as download:
        page.click("#btnExportPatch")
    page.select_option("#patchSelect", "custom")
    page.once("dialog", lambda dialog: dialog.accept())
    page.set_input_files("#fileImportPatch", {
        "name": "local.s3p", "mimeType": "application/octet-stream",
        "buffer": download.value.path().read_bytes()
    })
    page.wait_for_function("synthStateManager.currentPatch.filter_cutoff === 550", timeout=3000)
    page.wait_for_timeout(300)
    restored = page.evaluate("amy_c_api.get_synth_commands(1)")
    print(restored)
    cutoff = float(re.search(r"F([0-9.]+)", restored)[1])
    assert abs(cutoff - 550) < 0.01
    assert "A15,,1355,0.354,232,0" in restored
    assert re.search(r"h0[.]40*,0[.]85,0[.]5,", restored)
    assert not errors, errors
    browser.close()
