import {BACKEND_MODES, BackendManager} from "../backends/synth-backend.mjs";
import {LegacyAmyBackend} from "../backends/legacy-amy-backend.mjs";
import {P4myReferenceBackend} from "../backends/p4my-reference-backend.mjs";
import {V2_LIMITATIONS} from "../backends/v2-preset.mjs";
import {P4myEditorView} from "./p4my-editor-view.mjs";
import {JUNO_EDITORIAL_CATEGORIES, getJunoEditorialMeta} from "./juno-editorial-tags.mjs";

const QWERTY_KEYS = "awsedftgyhujkolp";
const LOCAL_CHANNEL = 15;
const BLACK_OFFSETS = [1, 3, 6, 8, 10, 13, 15];
const fmt = v => v == null || !Number.isFinite(v) ? "—" : Number(v.toFixed(3)).toLocaleString("pt-BR");
const ms = v => Number.isFinite(v) ? `${fmt(v)} ms` : "—";
const familyLabel = f => f === 0 ? "FM" : f === 1 ? "Juno" : "—";

function readInitialMode() {
    try {
        const mode = new URLSearchParams(window.location.search).get("mode");
        if (mode === BACKEND_MODES.P4MY || mode === BACKEND_MODES.LEGACY) return mode;
    } catch { /* ignore */ }
    return BACKEND_MODES.LEGACY;
}

class P4myStudioController {
    constructor() {
        this.root = document.getElementById("p4myWorkspace");
        this.modeBar = document.getElementById("studioModeBar");
        this.btnLegacy = document.getElementById("modeLegacyBtn");
        this.btnP4my = document.getElementById("modeP4myBtn");
        this.modeMeta = document.getElementById("studioModeMeta");
        const liveLabLink = document.getElementById("liveLabLink");
        const runtimeMeta = document.querySelector('meta[name="p4my-runtime-base"]')?.getAttribute("content");
        if (liveLabLink && runtimeMeta) liveLabLink.href = runtimeMeta;
        if (!this.root || !this.btnLegacy || !this.btnP4my) return;

        this.backend = null;
        this.unsubscribe = null;
        this.editorView = null;
        this.keyButtons = [];
        this.keyOwners = new Map();
        this.familyFilter = "";
        this.categoryFilter = "";
        this.searchText = "";
        this.keyboardOpen = true;
        this.pendingV2Import = null;
        this.diagDefs = new Map();
        this.telemetryTimer = null;
        this.telemetryDirty = false;
        this.diagOpen = false;
        this.bound = false;

        this.manager = new BackendManager({
            [BACKEND_MODES.LEGACY]: mgr => new LegacyAmyBackend(mgr),
            [BACKEND_MODES.P4MY]: mgr => new P4myReferenceBackend(mgr)
        }, {
            onModeChange: info => this.handleModeChange(info),
            initialPreferences: this.loadPreferences()
        });
        window.studioBackendManager = this.manager;

        this.btnLegacy.onclick = () => this.requestMode(BACKEND_MODES.LEGACY);
        this.btnP4my.onclick = () => this.requestMode(BACKEND_MODES.P4MY);

        this.requestMode(readInitialMode());
    }

    loadPreferences() {
        const prefs = {latencyProfile: "safe"};
        try {
            const saved = localStorage.getItem("p4my.pcm-profile");
            if (["performance", "balanced", "relaxed", "safe"].includes(saved)) prefs.latencyProfile = saved;
        } catch { /* ignore */ }
        return prefs;
    }

    saveLatencyProfile(id) {
        this.manager.updatePreferences({latencyProfile: id});
        try { localStorage.setItem("p4my.pcm-profile", id); } catch { /* ignore */ }
    }

    el(id) { return document.getElementById(id); }

    async requestMode(mode) {
        this.btnLegacy.disabled = true;
        this.btnP4my.disabled = true;
        try {
            await this.manager.switchMode(mode);
        } catch (error) {
            if (mode === BACKEND_MODES.P4MY && this.manager.active) {
                this.handleModeChange({mode, backend: this.manager.active});
            }
            this.showError(`Falha ao inicializar modo ${mode}: ${error.message || error}`);
        } finally {
            this.btnLegacy.disabled = false;
            this.btnP4my.disabled = false;
        }
    }

    handleModeChange({mode, backend}) {
        if (this.unsubscribe) {
            this.unsubscribe();
            this.unsubscribe = null;
        }
        this.backend = backend;
        this.keyOwners.clear();
        const isP4my = mode === BACKEND_MODES.P4MY;

        document.body.classList.toggle("mode-p4my", isP4my);
        this.btnLegacy.classList.toggle("active", !isP4my);
        this.btnP4my.classList.toggle("active", isP4my);
        this.btnLegacy.setAttribute("aria-pressed", String(!isP4my));
        this.btnP4my.setAttribute("aria-pressed", String(isP4my));

        for (const legacyNode of document.querySelectorAll("header.app-header, nav.view-tabs, main.workspace, #padBankContainer, footer.performance-footer")) {
            legacyNode.inert = isP4my;
        }
        this.root.hidden = !isP4my;
        this.root.inert = !isP4my;

        this.modeMeta.textContent = isP4my
            ? "P4my Reference · Experimental · 48 kHz / 256 / 8 vozes / V2 160 B"
            : "AMY Studio Legacy · Backend original preservado";

        if (isP4my) {
            this.ensureWorkspaceBound();
            this.mountP4my(backend);
        }
    }

    ensureWorkspaceBound() {
        if (this.bound) return;
        this.bound = true;

        this.editorView = new P4myEditorView(this.el("p4EditorGrid"), {
            onEdit: (id, value, opts) => {
                if (this.backend?.id === BACKEND_MODES.P4MY) {
                    this.backend.setParameter(id, value, opts);
                    this.refreshEditor([id]);
                }
            },
            onFlush: () => this.backend?.flushParameters?.(),
            onReset: id => {
                if (this.backend?.id === BACKEND_MODES.P4MY) {
                    this.backend.resetParameter(id);
                    this.refreshEditor([id]);
                }
            }
        });

        this.setupKeyboard();
        this.el("p4StartBtn").onclick = () => {
            this.clearError();
            const profile = this.el("p4ProfileSelect").value;
            this.saveLatencyProfile(profile);
            this.backend?.start?.({patch: this.backend.desiredPatch, profile});
        };
        this.el("p4StopBtn").onclick = () => this.backend?.stop?.();
        this.el("p4PanicBtn").onclick = () => this.backend?.panic?.();
        const dockPanic = this.el("p4DockPanicBtn");
        if (dockPanic) dockPanic.onclick = () => this.backend?.panic?.();
        const kbdToggle = this.el("p4KeyboardToggle");
        if (kbdToggle) {
            kbdToggle.onclick = () => {
                this.keyboardOpen = !this.keyboardOpen;
                this.el("p4Keyboard").hidden = !this.keyboardOpen;
                kbdToggle.setAttribute("aria-expanded", String(this.keyboardOpen));
                kbdToggle.classList.toggle("active", this.keyboardOpen);
            };
        }
        this.el("p4DiagToggle").onclick = () => {
            this.diagOpen = !this.diagOpen;
            this.el("p4DiagnosticsDrawer").hidden = !this.diagOpen;
            this.el("p4DiagToggle").setAttribute("aria-expanded", String(this.diagOpen));
            if (this.diagOpen) this.renderDiagnostics();
        };
        this.el("p4ProfileSelect").onchange = e => this.saveLatencyProfile(e.target.value);
        this.el("p4SafeProfileBtn").onclick = () => {
            this.el("p4ProfileSelect").value = "safe";
            this.saveLatencyProfile("safe");
        };

        // Patch catalog navigation
        const catSelect = this.el("p4CategorySelect");
        if (catSelect) {
            for (const cat of JUNO_EDITORIAL_CATEGORIES) {
                catSelect.add(new Option(`Cat: ${cat}`, cat));
            }
            catSelect.onchange = e => {
                this.categoryFilter = e.target.value;
                this.renderCatalog();
            };
        }
        this.el("p4SearchInput").oninput = e => {
            this.searchText = e.target.value;
            this.renderCatalog();
        };
        for (const btn of this.root.querySelectorAll("[data-p4-family]")) {
            btn.onclick = () => {
                this.familyFilter = btn.dataset.p4Family;
                if (this.familyFilter === "0") {
                    this.categoryFilter = "";
                    if (catSelect) catSelect.value = "";
                }
                if (catSelect) catSelect.hidden = this.familyFilter === "0";
                for (const other of this.root.querySelectorAll("[data-p4-family]")) {
                    other.classList.toggle("active", other === btn);
                }
                this.renderCatalog();
            };
        }
        this.el("p4PatchSelect").onchange = e => {
            this.backend?.loadPatch?.(Number(e.target.value));
            this.updatePatchHeader();
        };
        this.el("p4PrevPatch").onclick = () => this.stepPatch(-1);
        this.el("p4NextPatch").onclick = () => this.stepPatch(1);
        this.el("p4ResetAllBtn").onclick = () => this.backend?.resetAllOverrides?.();

        // V2 Snapshot export/import
        this.el("p4ExportV2Btn").onclick = () => this.handleExportV2("envelope");
        this.el("p4ExportV2BinBtn").onclick = () => this.handleExportV2("binary");
        this.el("p4ImportV2Input").onchange = async e => {
            const file = e.target.files?.[0];
            e.target.value = "";
            if (!file) return;
            await this.handleImportV2File(file);
        };
        this.el("p4V2ConfirmBtn").onclick = () => this.confirmPendingV2Import();
        this.el("p4V2CancelBtn").onclick = () => this.hideV2Preview();
        this.el("p4ExportDiagBtn").onclick = () => this.downloadJson(this.backend?.getDiagnostics?.(), "p4my-studio-diagnostics.json");
        this.el("p4ExportParamsBtn").onclick = () => this.downloadJson(this.backend?.exportParameterSnapshot?.(), "p4my-studio-parameters.json");

        // Performance & MIDI
        const octSel = this.el("p4OctaveSelect");
        for (let i = 1; i <= 7; i++) octSel.add(new Option(String(i), String(i), i === 4, i === 4));
        octSel.onchange = () => this.manager.updatePreferences({octave: Number(octSel.value)});
        this.el("p4VelocityInput").onchange = e => {
            const v = Math.min(127, Math.max(1, Math.round(Number(e.target.value) || 100)));
            e.target.value = String(v);
            this.manager.updatePreferences({velocity: v});
        };
        this.el("p4SustainToggle").onchange = e => {
            if (!this.backend?.setSustain("ui", LOCAL_CHANNEL, e.target.checked)) {
                e.target.checked = false;
            }
        };
        this.el("p4BendRange").oninput = e => this.backend?.setPitchBend(LOCAL_CHANNEL, Number(e.target.value));
        this.el("p4BendRange").onchange = e => {
            e.target.value = "0";
            this.backend?.setPitchBend(LOCAL_CHANNEL, 0, performance.now(), {immediate: true});
        };
        this.el("p4ModRange").oninput = e => this.backend?.setModWheel(LOCAL_CHANNEL, Number(e.target.value));
        this.el("p4ModRange").onchange = e => this.backend?.setModWheel(LOCAL_CHANNEL, Number(e.target.value), performance.now(), {immediate: true});
        this.el("p4MidiEnableBtn").onclick = async () => {
            const btn = this.el("p4MidiEnableBtn");
            btn.disabled = true;
            try {
                await this.backend?.enableMidi?.();
            } catch (error) {
                this.el("p4MidiStatus").textContent = error.message;
                btn.disabled = false;
            }
        };
        this.el("p4MidiDeviceSelect").onchange = e => this.backend?.selectMidiDevice?.(e.target.value);
        const chSel = this.el("p4MidiChannelSelect");
        for (let i = 1; i <= 16; i++) chSel.add(new Option(String(i), String(i)));
        chSel.onchange = e => this.backend?.selectMidiChannel?.(e.target.value);

        // Global shortcuts strictly gated to active P4my mode.
        window.addEventListener("keydown", event => {
            if (window.__studioActiveBackend !== BACKEND_MODES.P4MY) return;
            if (event.key === "Escape" && !event.repeat) {
                event.preventDefault();
                this.backend?.panic?.();
                return;
            }
            if (event.repeat || event.ctrlKey || event.altKey || event.metaKey ||
                event.target.closest?.("input, select, textarea, [contenteditable], [role='slider'], [role='switch'], [role='radio']")) return;
            const ch = /^Key([A-Z])$/.exec(event.code)?.[1]?.toLowerCase();
            const idx = ch ? QWERTY_KEYS.indexOf(ch) : -1;
            if (idx >= 0) {
                event.preventDefault();
                this.playKey(event.code, idx, event.timeStamp);
            }
        });
        window.addEventListener("keyup", event => {
            if (window.__studioActiveBackend !== BACKEND_MODES.P4MY) return;
            this.releaseKey(event.code, event.timeStamp);
        });
        window.addEventListener("blur", () => {
            if (window.__studioActiveBackend === BACKEND_MODES.P4MY) this.backend?.panic?.();
        });
        document.addEventListener("visibilitychange", () => {
            if (document.hidden && window.__studioActiveBackend === BACKEND_MODES.P4MY) this.backend?.panic?.();
        });
        window.addEventListener("pagehide", () => {
            if (window.__studioActiveBackend === BACKEND_MODES.P4MY) this.backend?.stop?.();
        });
    }

    mountP4my(backend) {
        this.clearError();
        this.hideV2Preview();
        const prefs = this.manager.getPreferences();
        this.el("p4ProfileSelect").value = prefs.latencyProfile;
        this.el("p4OctaveSelect").value = String(prefs.octave);
        this.el("p4VelocityInput").value = String(prefs.velocity);
        this.el("p4MidiChannelSelect").value = prefs.midiChannel || "";

        this.editorView.setDescriptors(backend.getParameterDescriptors());
        this.renderCatalog();
        this.updatePatchHeader();
        this.applyPhase(backend.engine?.phase ?? "Parado");
        this.refreshEditor();
        this.renderDiagnostics();

        this.unsubscribe = backend.subscribe((event, payload) => {
            if (this.backend !== backend) return;
            switch (event) {
                case "phase": this.applyPhase(payload); break;
                case "reset":
                    this.keyOwners.clear();
                    this.el("p4SustainToggle").checked = false;
                    this.el("p4BendRange").value = "0";
                    this.keyButtons.forEach(k => k.classList.remove("pressed"));
                    this.refreshEditor();
                    this.updatePatchHeader();
                    break;
                case "state":
                    this.updatePatchHeader();
                    this.refreshEditor(payload?.changedIndices ?? null);
                    this.scheduleDiagnostics();
                    break;
                case "parameterRequest":
                    this.refreshEditor([payload.id]);
                    break;
                case "parameterRequestsChanged":
                    this.refreshEditor();
                    break;
                case "bulkStatus":
                    this.showNotice(payload);
                    break;
                case "metrics":
                case "timing":
                case "queue":
                case "rate":
                    this.scheduleDiagnostics();
                    break;
                case "midiPorts":
                    this.updateMidiPorts(payload);
                    break;
                case "midiMonitor":
                    this.el("p4MidiLast").textContent = payload[0] || "—";
                    break;
                case "error":
                    this.showError(payload);
                    this.scheduleDiagnostics();
                    break;
                case "ownerLost":
                    if (payload === "ui") this.el("p4SustainToggle").checked = false;
                    this.clearKeyVisual(payload);
                    break;
                case "patchRequested":
                    this.updatePatchHeader();
                    break;
            }
        });
    }

    setupKeyboard() {
        const container = this.el("p4Keyboard");
        container.replaceChildren();
        this.keyButtons = [];
        let white = 0;
        const whiteSpan = 9 + 0.29;
        for (let idx = 0; idx < QWERTY_KEYS.length; idx++) {
            const black = BLACK_OFFSETS.includes(idx);
            const btn = document.createElement("button");
            btn.type = "button";
            btn.className = "p4-key" + (black ? " black" : "");
            btn.textContent = QWERTY_KEYS[idx].toUpperCase();
            btn.style.left = `${(white - (black ? 0.29 : 0)) * 100 / whiteSpan}%`;
            btn.style.width = `${(black ? 0.58 : 1) * 100 / whiteSpan}%`;
            btn.disabled = true;
            btn.onpointerdown = e => {
                e.preventDefault();
                btn.setPointerCapture(e.pointerId);
                this.playKey(`pointer:${e.pointerId}`, idx, e.timeStamp);
            };
            const release = e => this.releaseKey(`pointer:${e.pointerId}`, e.timeStamp);
            btn.onpointerup = btn.onpointercancel = btn.onlostpointercapture = release;
            if (!black) white++;
            container.append(btn);
            this.keyButtons.push(btn);
        }
    }

    playKey(owner, index, ts) {
        if (!this.backend?.accepting) return;
        const octave = Number(this.el("p4OctaveSelect").value);
        const velocity = Math.min(127, Math.max(1, Math.round(Number(this.el("p4VelocityInput").value) || 100)));
        const note = 12 * (1 + octave) + index;
        if (this.backend.noteOn(owner, LOCAL_CHANNEL, note, velocity, ts)) {
            this.keyOwners.set(owner, index);
            this.keyButtons[index]?.classList.add("pressed");
        }
    }

    clearKeyVisual(owner) {
        const index = this.keyOwners.get(owner);
        this.keyOwners.delete(owner);
        if (index !== undefined && ![...this.keyOwners.values()].includes(index)) {
            this.keyButtons[index]?.classList.remove("pressed");
        }
    }

    releaseKey(owner, ts) {
        this.backend?.noteOff?.(owner, ts);
        this.clearKeyVisual(owner);
    }

    applyPhase(phase) {
        const hasSession = Boolean(this.backend?.engine?.session);
        const accepting = Boolean(this.backend?.accepting);
        this.el("p4PhaseText").textContent = phase;
        const dot = this.el("p4PhaseDot");
        dot.classList.toggle("active", phase === "Ativo");
        dot.classList.toggle("error", phase === "Erro");

        const hasManifest = Boolean(this.backend?.manifest);
        this.el("p4StartBtn").disabled = hasSession || !hasManifest;
        this.el("p4StopBtn").disabled = !hasSession;
        this.el("p4PanicBtn").disabled = !hasSession;
        const dockPanic = this.el("p4DockPanicBtn");
        if (dockPanic) dockPanic.disabled = !hasSession;
        this.el("p4ProfileSelect").disabled = hasSession;
        this.el("p4SafeProfileBtn").disabled = hasSession;
        this.el("p4ExportV2Btn").disabled = !accepting;
        this.el("p4ExportV2BinBtn").disabled = !accepting;
        this.el("p4SustainToggle").disabled = !accepting;
        this.el("p4BendRange").disabled = !accepting;
        this.el("p4ModRange").disabled = !accepting;
        this.keyButtons.forEach(btn => { btn.disabled = !accepting; });
        this.refreshEditor();
    }

    filteredPatches() {
        const query = this.searchText.trim().toLocaleLowerCase();
        const patches = this.backend?.getPatches?.() ?? [];
        return patches.filter(p => {
            if (this.familyFilter && String(p.family) !== this.familyFilter) return false;
            if (this.categoryFilter) {
                const meta = p.family === 1 ? getJunoEditorialMeta(p.id) : null;
                if (!meta || meta.category !== this.categoryFilter) return false;
            }
            return p.name.toLocaleLowerCase().includes(query);
        });
    }

    renderCatalog() {
        const list = this.filteredPatches();
        const select = this.el("p4PatchSelect");
        const groups = new Map();
        for (const patch of list) {
            if (!groups.has(patch.family)) {
                const og = document.createElement("optgroup");
                og.label = familyLabel(patch.family);
                groups.set(patch.family, og);
            }
            groups.get(patch.family).append(new Option(`#${patch.id} ${patch.name}`, String(patch.id)));
        }
        select.replaceChildren(...groups.values());
        select.value = String(this.backend?.desiredPatch ?? "");
        select.disabled = !list.length;
        this.el("p4PrevPatch").disabled = !list.length;
        this.el("p4NextPatch").disabled = !list.length;
    }

    stepPatch(delta) {
        const list = this.filteredPatches();
        if (!list.length) return;
        const idx = list.findIndex(p => p.id === this.backend?.desiredPatch);
        const next = idx < 0 ? 0 : (idx + delta + list.length) % list.length;
        this.el("p4PatchSelect").value = String(list[next].id);
        this.backend?.loadPatch?.(list[next].id);
        this.updatePatchHeader();
    }

    updatePatchHeader() {
        const backend = this.backend;
        if (!backend || backend.id !== BACKEND_MODES.P4MY) return;
        const patches = backend.getPatches();
        const applied = patches.find(p => p.id === backend.state?.patch);
        const desired = patches.find(p => p.id === backend.desiredPatch);
        const currentFamily = applied?.family ?? desired?.family ?? 1;
        const titleEl = this.el("p4DesignerTitle");
        if (titleEl) {
            titleEl.textContent = currentFamily === 0 ? "P4my · FM Editor" : "P4my · Juno Sound Designer";
        }
        const meta = applied?.family === 1 ? getJunoEditorialMeta(applied.id) : null;
        const patchText = applied
            ? `#${applied.id} ${applied.name} · ${familyLabel(applied.family)}${meta ? ` · ${meta.bank}` : ""}`
            : (desired ? `Solicitado #${desired.id} ${desired.name}` : "—");
        const patchTextEl = this.el("p4ActivePatchText");
        if (patchTextEl) patchTextEl.textContent = patchText;
        else this.el("p4ActivePatchChip").textContent = patchText;

        const states = backend.getAllParameterStates();
        const descriptors = backend.getParameterDescriptors();
        const patchOverrides = states ? states.filter((s, i) => s?.overridden && descriptors[i]?.scope === "patch").length : 0;
        const sessionOverrides = states ? states.filter((s, i) => s?.overridden && descriptors[i]?.scope === "session").length : 0;
        const unsavedDot = this.el("p4UnsavedDot");
        if (unsavedDot) unsavedDot.hidden = patchOverrides === 0;
        this.el("p4OverrideChip").textContent = `${patchOverrides} patch · ${sessionOverrides} sessão`;
        this.el("p4ResetAllBtn").disabled = !backend.accepting || patchOverrides === 0;
        const activeCount = backend.state?.active ?? null;
        this.el("p4ActiveNotes").textContent = activeCount === null ? "—" :
            `${activeCount} ${activeCount === 1 ? "nota ativa" : "notas ativas"}`;
    }

    refreshEditor(changedIds = null) {
        const backend = this.backend;
        if (!backend || backend.id !== BACKEND_MODES.P4MY || !this.editorView) return;
        const patches = backend.getPatches();
        const patchInfo = patches.find(p => p.id === (backend.state?.patch ?? backend.desiredPatch)) ?? null;
        const family = backend.state?.family ?? patchInfo?.family ?? 1;
        let changedIndices = null;
        if (Array.isArray(changedIds) && this.editorView.builtFamily === family) {
            changedIndices = changedIds
                .map(x => typeof x === "number" && this.editorView.indexById.has(x) ? this.editorView.indexById.get(x) : x)
                .filter(i => Number.isInteger(i));
        }
        this.editorView.updateAll({
            family,
            states: backend.getAllParameterStates(),
            requests: backend.parameterRequests,
            accepting: backend.accepting,
            changedIndices,
            patchInfo
        });
    }

    updateMidiPorts({ports, selectedId, status}) {
        const sel = this.el("p4MidiDeviceSelect");
        sel.replaceChildren(...ports.map(p => new Option(p.name, p.id)));
        sel.value = selectedId || "";
        sel.disabled = !ports.length;
        this.el("p4MidiStatus").textContent = status;
    }

    async handleExportV2(format) {
        this.clearError();
        try {
            const exported = await this.backend.exportPreset();
            if (format === "binary") {
                this.downloadBlob(new Blob([exported.bytes], {type: "application/octet-stream"}), `${exported.filenameBase}.p4v2`);
            } else {
                this.downloadJson(exported.envelope, `${exported.filenameBase}.p4v2.json`);
            }
            this.showNotice(`Snapshot V2 exportado · patch #${exported.envelope.patchId} (${exported.envelope.familyName}) · ${exported.envelope.overrideCount} overrides · CRC 0x${exported.envelope.crc32.toString(16).padStart(8, "0")}.`);
        } catch (error) {
            this.showError(error.message || String(error));
        }
    }

    async handleImportV2File(file) {
        this.clearError();
        try {
            const bytes = new Uint8Array(await file.arrayBuffer());
            const inspected = this.backend.inspectPreset(bytes, file.name);
            this.pendingV2Import = {bytes, name: file.name, inspected};
            this.renderV2Preview(inspected, file.name);
        } catch (error) {
            this.hideV2Preview();
            this.showError(error.message || String(error));
        }
    }

    renderV2Preview(inspected, filename) {
        const {header, compatibility} = inspected;
        this.el("p4V2Preview").hidden = false;
        this.el("p4V2Summary").textContent =
            `${filename} · Patch #${header.patchId} (${header.familyName}) · ${header.overrideCount} overrides · ` +
            `Modo ${header.modeLabel} · ROM 0x${header.romHex} · CRC 0x${header.crc32.toString(16).padStart(8, "0")} (${header.crcValid ? "OK" : "INVÁLIDO"})`;
        const limList = this.el("p4V2Limitations");
        limList.replaceChildren(...V2_LIMITATIONS.map(line => {
            const li = document.createElement("li");
            li.textContent = line;
            return li;
        }));
        const compatEl = this.el("p4V2CompatMsg");
        compatEl.textContent = compatibility.ok
            ? "Compatível com o patch materializado atual. Clique em Confirmar Restauração para aplicar via codec V2."
            : `Incompatível: ${compatibility.errors.join(" ")}`;
        this.el("p4V2ConfirmBtn").disabled = !compatibility.ok || !this.backend?.accepting;
    }

    async confirmPendingV2Import() {
        if (!this.pendingV2Import) return;
        const {bytes, name} = this.pendingV2Import;
        try {
            const res = await this.backend.importPreset(bytes, name);
            this.hideV2Preview();
            this.showNotice(`Snapshot V2 restaurado · patch #${res.header.patchId} · ${res.header.overrideCount} overrides confirmados pelo runtime.`);
        } catch (error) {
            this.showError(error.message || String(error));
        }
    }

    hideV2Preview() {
        this.pendingV2Import = null;
        this.el("p4V2Preview").hidden = true;
    }

    scheduleDiagnostics() {
        if (!this.diagOpen) return;
        this.telemetryDirty = true;
        if (this.telemetryTimer !== null) return;
        this.telemetryTimer = setTimeout(() => {
            this.telemetryTimer = null;
            if (this.telemetryDirty && this.diagOpen) {
                this.telemetryDirty = false;
                this.renderDiagnostics();
            }
        }, 120);
    }

    setDefMap(containerId, pairs) {
        let entry = this.diagDefs.get(containerId);
        if (!entry) {
            const dl = this.el(containerId);
            const map = new Map();
            const nodes = [];
            for (const [k, v] of pairs) {
                const dt = document.createElement("dt");
                dt.textContent = k;
                const dd = document.createElement("dd");
                dd.textContent = v ?? "—";
                map.set(k, dd);
                nodes.push(dt, dd);
            }
            dl.replaceChildren(...nodes);
            this.diagDefs.set(containerId, map);
        } else {
            for (const [k, v] of pairs) {
                const dd = entry.get(k);
                const text = v ?? "—";
                if (dd && dd.textContent !== text) dd.textContent = text;
            }
        }
    }

    renderDiagnostics() {
        const d = this.backend?.getDiagnostics?.();
        if (!d) return;
        const m = d.metrics;
        const r = d.timing?.timing;
        const c = d.comm;
        const fifo = this.el("p4FifoMeter");
        fifo.max = d.profile?.frames ?? 1;
        fifo.value = m?.buffered ?? 0;
        const ser = c?.worker?.serialization;
        const uiMetrics = this.editorView?.metrics?.();
        this.setDefMap("p4DiagRuntime", [
            ["Contrato", d.manifest ? `v${d.manifest.parameterContract.version} (${d.manifest.parameterContract.patchParameterCount}+${d.manifest.parameterContract.sessionParameterCount}=${d.manifest.parameterContract.totalCount})` : "—"],
            ["Perfil / Taxa", d.profile ? `${d.profile.id} · ${d.sampleRate ?? "—"} Hz` : "—"],
            ["FIFO", d.profile ? `${m?.buffered ?? "—"} / ${d.profile.frames}` : "—"],
            ["Underruns / Missing", m ? `${m.underruns} / ${m.missingFrames}` : "—"],
            ["Overruns / Clip / OOM", `${m?.overruns ?? 0} / ${d.state?.clipped ?? 0} / ${d.state?.oom ?? 0}`],
            ["Revisões (P/E/FX)", d.state ? `${d.state.patchRevision} / ${d.state.editRevision} / ${d.state.fxRevision}` : "—"],
            ["Build / ROM / WASM", d.manifest ? `${d.manifest.revision.slice(0, 8)} / ${d.manifest.romSha256.slice(0, 8)} / ${d.manifest.wasmSha256.slice(0, 8)}` : "—"]
        ]);
        this.setDefMap("p4DiagComm", [
            ["DSP render méd / P95 / máx", r ? `${fmt(r.mean)} / ${fmt(r.p95)} / ${fmt(r.max)} ms` : "—"],
            ["Cmd apply méd / máx", c?.worker?.commandApplyMs ? `${fmt(c.worker.commandApplyMs.mean)} / ${fmt(c.worker.commandApplyMs.max)} ms` : "—"],
            ["Param read méd / máx", c?.worker?.parameterReadMs ? `${fmt(c.worker.parameterReadMs.mean)} / ${fmt(c.worker.parameterReadMs.max)} ms` : "—"],
            ["Snapshot build méd / máx", c?.worker?.snapshotBuildMs ? `${fmt(c.worker.snapshotBuildMs.mean)} / ${fmt(c.worker.snapshotBuildMs.max)} ms` : "—"],
            ["ACK delivery méd / P95", c?.ackDeliveryMs ? `${fmt(c.ackDeliveryMs.mean)} / ${fmt(c.ackDeliveryMs.p95)} ms` : "—"],
            ["PCM interval méd / máx", c?.pcmDeliveryIntervalMs ? `${fmt(c.pcmDeliveryIntervalMs.mean)} / ${fmt(c.pcmDeliveryIntervalMs.max)} ms` : "—"],
            ["Serialização (full/delta/skip)", ser ? `${ser.fullSnapshots} / ${ser.deltaSnapshots} / ${ser.skippedSnapshots} (${ser.totalEntriesSent} ent.)` : "—"],
            ["DOM méd / máx · LongTasks", `${ms(uiMetrics?.meanMs)} / ${ms(uiMetrics?.maxMs)} · ${c?.longTasks?.count ?? 0}`],
            ["SVG vis. méd / máx (n)", `${ms(uiMetrics?.visMeanMs)} / ${ms(uiMetrics?.visMaxMs)} (${uiMetrics?.visUpdates ?? 0})`],
            ["Controles coalescidos", String(d.coalescedControls ?? 0)],
            ["Memória WASM", d.timing ? `${d.timing.memory / 1048576} MiB` : "—"]
        ]);
    }

    showError(message) {
        this.el("p4ErrorBanner").hidden = false;
        this.el("p4ErrorText").textContent = String(message);
    }

    clearError() {
        this.el("p4ErrorBanner").hidden = true;
        this.el("p4ErrorText").textContent = "";
    }

    showNotice(message) {
        this.el("p4NoticeBanner").hidden = false;
        this.el("p4NoticeText").textContent = String(message);
    }

    downloadJson(data, filename) {
        if (!data) return;
        this.downloadBlob(new Blob([JSON.stringify(data, null, 2)], {type: "application/json"}), filename);
    }

    downloadBlob(blob, filename) {
        const url = URL.createObjectURL(blob);
        const link = Object.assign(document.createElement("a"), {href: url, download: filename});
        link.click();
        setTimeout(() => URL.revokeObjectURL(url), 1000);
    }
}

document.addEventListener("DOMContentLoaded", () => {
    window.p4myStudioController = new P4myStudioController();
});
