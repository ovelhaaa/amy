import assert from "node:assert/strict";
import {createRequire} from "node:module";
import {readFile} from "node:fs/promises";
import {resolve} from "node:path";

const [packagePath, executablePath, url, directory, fixture] = process.argv.slice(2);
assert(fixture, "browser_smoke.mjs PLAYWRIGHT_CORE CHROME URL OUTPUT_DIRECTORY WAV");
const {chromium} = createRequire(import.meta.url)(resolve(packagePath));
const browser = await chromium.launch({executablePath, headless: true});
try {
  const page = await browser.newPage({viewport: {width: 1320, height: 970}});
  const errors = [];
  await page.addInitScript(() => {
    const makePort = id => ({id, type: "input", state: "connected", onmidimessage: null});
    const access = {inputs: new Map([["a", makePort("a")], ["b", makePort("b")]])};
    Object.defineProperty(navigator, "requestMIDIAccess", {value: async () => access});
    window.midiFixture = {
      send: (device, data) => access.inputs.get(device).onmidimessage({data: Uint8Array.from(data)}),
      disconnect: device => {
        const port = access.inputs.get(device);
        port.state = "disconnected";
        access.onstatechange({port});
      }
    };
  });
  page.on("pageerror", error => errors.push(error.message));
  await page.goto(url);
  await page.locator("#start").click();
  await page.waitForFunction(() => document.querySelector("#status").textContent.includes("Áudio ativo"));
  if (await page.locator("#demo optgroup").count()) {
    await page.locator("#demo").selectOption("fixture:glass-pad.wav");
    await page.waitForFunction(() => document.querySelector("#sample-name").textContent.includes("glass-pad.wav"));
  }
  await page.locator("#file").setInputFiles(fixture);
  await page.waitForFunction(() => document.querySelector("#sample-name").textContent.includes(".wav"));
  await page.locator("#preset").selectOption({label: "Frozen Choir"});
  await page.locator("#play").click();
  await page.waitForFunction(() => document.querySelector("#level").value > .005);
  await page.locator("#hold").click();
  const [first, second] = await Promise.all([
    page.locator('[data-note="64"]').boundingBox(), page.locator('[data-note="67"]').boundingBox()
  ]);
  for (const box of [first, second]) await page.mouse.click(box.x + box.width / 2, box.y + box.height / 2);
  await page.waitForFunction(() => document.querySelector("#voices").textContent === "3 emitters");
  assert.equal(await page.locator("#freeze").getAttribute("aria-pressed"), "true");
  await page.locator("#record").click();
  assert(await page.locator("#pool").isDisabled());
  assert(await page.locator("#file").isDisabled());
  await page.waitForTimeout(550);
  await page.locator("#record").click();
  const [wav] = await Promise.all([page.waitForEvent("download"), page.locator("#wav").click()]);
  const wavePath = resolve(directory, "browser-output.wav");
  await wav.saveAs(wavePath);
  const bytes = await readFile(wavePath);
  assert.equal(bytes.toString("ascii", 0, 4), "RIFF");
  assert(bytes.length > 10000 && bytes.subarray(44).some(byte => byte !== 0));
  const [json] = await Promise.all([page.waitForEvent("download"), page.locator("#json").click()]);
  const configPath = resolve(directory, "browser-config.json");
  await json.saveAs(configPath);
  await page.locator("#freeze").click();
  await page.locator("#import").setInputFiles(configPath);
  await page.waitForFunction(() => document.querySelector("#freeze").getAttribute("aria-pressed") === "true");
  await page.waitForFunction(() => document.querySelector("#status").textContent.includes("Áudio ativo"));
  assert.equal(await page.locator("#freeze").getAttribute("aria-pressed"), "true");
  await page.locator("#pool").selectOption("32");
  await page.waitForFunction(() => document.querySelector("#grains").textContent.includes("/ 32"));
  await page.locator("#play").click();
  await page.waitForFunction(() => document.querySelector("#voices").textContent === "1 emitters");
  await page.screenshot({path: resolve(directory, "laboratorio.png"), fullPage: true});
  await page.locator("#panic").click();
  await page.waitForFunction(() => document.querySelector("#voices").textContent === "0 emitters");
  await page.locator("summary", {hasText: "Diagnósticos"}).click();
  await page.locator("#capture").click();
  await page.locator("#midi").click();
  await page.waitForFunction(() => document.querySelector("#midi").textContent.endsWith("2"));
  const midi = (device, ...data) => page.evaluate(({device, data}) => window.midiFixture.send(device, data), {device, data});
  await midi("a", 0x91, 60, 110);
  await midi("b", 0x91, 60, 100);
  await midi("a", 0xb1, 64, 127);
  await midi("a", 0x81, 60, 0);
  await midi("a", 0xe1, 0, 96);
  await page.waitForFunction(() => {
    const text = document.querySelector("#diagnostics").textContent;
    return text.includes("bend 1.00 st") && text.includes("bend 0.00 st") && text.includes("pedal/hold");
  });
  await page.locator("#hold").click();
  await midi("a", 0xb1, 64, 0);
  await page.waitForFunction(() => document.querySelector("#diagnostics").textContent.includes("pedal/hold"));
  await page.locator("#hold").click();
  await midi("a", 0x91, 60, 110);
  await midi("a", 0xb1, 29, 63);
  assert.match(await page.locator("#midi-map").textContent(), /MOTION.*CC 29.*Pitch/);
  await midi("b", 0xb1, 64, 127);
  await page.locator("#stop").click();
  await page.waitForFunction(() => document.querySelector("#voices").textContent === "0 emitters");
  await midi("b", 0x91, 60, 100);
  await page.waitForFunction(() => document.querySelector("#voices").textContent === "1 emitters");
  await page.evaluate(() => window.midiFixture.disconnect("a"));
  await page.waitForFunction(() => document.querySelector("#voices").textContent === "0 emitters");
  await page.locator("#capture").click();
  const [session] = await Promise.all([page.waitForEvent("download"), page.locator("#session").click()]);
  const sessionPath = resolve(directory, "browser-session.json");
  await session.saveAs(sessionPath);
  const data = JSON.parse(await readFile(sessionPath, "utf8"));
  assert.equal(data.schema, "p4my-grain-evaluation");
  assert.equal(data.capture.omitted, 0);
  assert(data.capture.events.some(event => event.type === "bend_channel" && event.value === 4096));
  assert(data.capture.events.some(event => event.type === "off" && event.hold));
  assert(data.capture.events.some(event => event.type === "midi" && event.bytes[0] === 0xe1));
  assert.match(data.sample.pcmSha256, /^[0-9a-f]{64}$/);
  const [bundle] = await Promise.all([page.waitForEvent("download"), page.locator("#bundle").click()]);
  await bundle.saveAs(resolve(directory, "browser-take.zip"));
  if (await page.locator("#ab").isVisible()) {
    await page.locator("#ab-level").check();
    await page.locator("#ab-0").click();
    await page.waitForTimeout(150);
    await page.locator("#ab-stop").click();
  }
  assert.deepEqual(errors, []);
  console.log("PASS Chrome AudioWorklet, WAV upload and recorded export, preset, Hold chord, Freeze, JSON import/export, pool rebuild, Panic, Web MIDI sustain and device isolation, diagnostics, ZIP and A/B");
} finally {
  await browser.close();
}
