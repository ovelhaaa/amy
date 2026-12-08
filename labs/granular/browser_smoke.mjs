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
  await page.waitForFunction(() => document.querySelector("#status").textContent.includes("Áudio ativo"));
  assert.equal(await page.locator("#freeze").getAttribute("aria-pressed"), "true");
  await page.locator("#pool").selectOption("32");
  await page.waitForFunction(() => document.querySelector("#grains").textContent.includes("/ 32"));
  await page.locator("#play").click();
  await page.waitForFunction(() => document.querySelector("#voices").textContent === "1 emitters");
  await page.screenshot({path: resolve(directory, "laboratorio.png"), fullPage: true});
  await page.locator("#panic").click();
  await page.waitForFunction(() => document.querySelector("#voices").textContent === "0 emitters");
  assert.deepEqual(errors, []);
  console.log("PASS Chrome AudioWorklet, WAV upload and recorded export, preset, Hold chord, Freeze, JSON import/export, pool rebuild, and Panic");
} finally {
  await browser.close();
}
