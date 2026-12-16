import assert from "node:assert/strict";
import {spawn, spawnSync} from "node:child_process";
import {once} from "node:events";
import {existsSync, mkdirSync, readFileSync, writeFileSync} from "node:fs";
import {resolve} from "node:path";
import {setTimeout as delay} from "node:timers/promises";
import {fileURLToPath} from "node:url";

const [native, wasm, root] = process.argv.slice(2);
assert(native && wasm && root, "node test/qualifier.mjs NATIVE WASM.js OUTPUT_DIR");
const script = fileURLToPath(new URL("../qualify.mjs", import.meta.url));
const output = resolve(root);
const read = file => JSON.parse(readFileSync(resolve(output, file)));
mkdirSync(output, {recursive: true});
writeFileSync(resolve(output, "equivalence.json"), '{"legacy": true}');
const args = [script, native, wasm, output];
const first = spawnSync(process.execPath, args, {encoding: "utf8", timeout: 60000});
assert.ifError(first.error);
assert.equal(first.status, 0, first.stderr);
const approved = read("current.json");
assert.equal(read(approved.manifest).status, "passed");
assert(existsSync(resolve(output, "runs", approved.id, "previous-legacy-equivalence.json")));
assert(!existsSync(resolve(output, "equivalence.json")));

const child = spawn(process.execPath, args, {stdio: "ignore"});
const closed = once(child, "close");
try {
    let next = approved;
    for (let i = 0; i < 500 && next.id === approved.id; i++) {
        await delay(5);
        next = read("current.json");
    }
    assert.notEqual(next.id, approved.id);
    assert(child.kill("SIGKILL"), "Qualification ended before interruption");
    await closed;
    assert.equal(read("current.json").id, next.id);
    assert.equal(read(next.manifest).status, "running");
    assert(!existsSync(resolve(output, "runs", next.id, "equivalence.json")));
    assert.equal(read(approved.manifest).status, "passed");
} finally {
    if (child.exitCode === null && child.signalCode === null) child.kill("SIGKILL");
}
console.log("PASS: interrupted qualification cannot reuse historical success");

if (existsSync("/dev/full")) {
    const events = resolve(output, "write-error.events");
    writeFileSync(events, "1\n");
    const result = spawnSync(resolve(native), ["render", events, "/dev/full"], {encoding: "utf8"});
    assert.ifError(result.error);
    assert.equal(result.status, 1, "Expected PCM write/flush/close failure");
    console.log("PASS: runner reports PCM write/flush/close failure");
}
