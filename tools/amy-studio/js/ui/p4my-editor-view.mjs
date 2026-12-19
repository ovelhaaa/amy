// Contract-driven Editor View for P4my Studio Reference.
// Family 1 (Juno): Specialized P4my — Juno Sound Designer layout with
// musical signal flow, rotary knobs, vertical faders, and rAF-coalesced SVG visualizers.
// Family 0 (FM): Preserves the E2.5 contract-driven FM editor layout.
// Zero direct Worker or backend calls — purely presentation + event callbacks.

import {
    createEnumSelector,
    createHorizontalSlider,
    createRotaryKnob,
    createToggleControl,
    createVerticalFader
} from "./controls/param-controls.mjs";
import {formatParameterValue} from "./controls/parameter-math.mjs";
import {AdsrEnvelopeView, FilterResponseView, LfoWaveView} from "./controls/synth-visualizers.mjs";
import {getJunoEditorialMeta} from "./juno-editorial-tags.mjs";

const FM_MODULES = [
    {id: "fm-global", title: "Algoritmo & Global FM", subtitle: "fm", span2: true, match: d =>
        d.family === "fm" && (d.group === "topology" || d.numericId === 16 || d.numericId === 29)},
    {id: "fm-op-level", title: "Operadores · Níveis", subtitle: "OP1–OP6", span2: true, opGrid: true, match: d =>
        d.numericId >= 4 && d.numericId <= 9},
    {id: "fm-op-ratio", title: "Operadores · Ratios", subtitle: "OP1–OP6", span2: true, opGrid: true, match: d =>
        d.numericId >= 10 && d.numericId <= 15},
    {id: "fm-op-env", title: "Operadores · Envelopes", subtitle: "attack / decay", span2: true, opGrid: true, match: d =>
        d.group === "operator-envelope"},
    {id: "fm-op-vel", title: "Operadores · Velocity", subtitle: "OP1–OP6", span2: true, opGrid: true, match: d =>
        d.group === "operator-performance"},
    {id: "lfo", title: "LFO", subtitle: "compatível", match: d => d.group === "lfo"},
    {id: "modulation", title: "Modulação", subtitle: "compatível", match: d => d.group === "modulation"},
    {id: "shared", title: "Compartilhados & Sessão", subtitle: "nível / delay", match: d =>
        d.numericId === 26 || d.scope === "session"}
];

const JUNO_TAB_GROUPS = [
    {id: "all", label: "Todos"},
    {id: "tone", label: "DCO / Mixer"},
    {id: "filter", label: "Filtro"},
    {id: "adsr", label: "ADSR"},
    {id: "mod", label: "LFO / Mod"},
    {id: "fx", label: "FX / Perf"}
];

const VISUALIZER_WATCH_IDS = new Set([0, 1, 2, 3, 17, 18, 19, 20, 48, 49, 50, 51, 52, 53, 54, 55, 56]);

export class P4myEditorView {
    constructor(container, {onEdit, onFlush, onReset}) {
        this.container = container;
        this.callbacks = {onEdit, onFlush, onReset};
        this.descriptors = [];
        this.byId = new Map();
        this.indexById = new Map();
        this.builtFamily = null;
        this.widgets = new Map();
        this.activeTab = "all";

        // Juno-specific sub-views
        this.junoRoot = null;
        this.junoOriginBadges = null;
        this.junoModFlow = null;
        this.filterView = null;
        this.adsrView = null;
        this.lfoView = null;
        this.visRaf = null;
        this.pendingVisCtx = null;

        // Telemetry
        this.domUpdateSumMs = 0;
        this.domUpdateMaxMs = 0;
        this.domUpdates = 0;
        this.visUpdates = 0;
        this.visUpdateSumMs = 0;
        this.visUpdateMaxMs = 0;
    }

    setDescriptors(descriptors) {
        this.descriptors = descriptors;
        this.byId = new Map(descriptors.map(d => [d.numericId, d]));
        this.indexById = new Map(descriptors.map((d, i) => [d.numericId, i]));
        this.builtFamily = null;
        this.widgets.clear();
        this.cancelVisRaf();
    }

    cancelVisRaf() {
        if (this.visRaf !== null) {
            cancelAnimationFrame(this.visRaf);
            this.visRaf = null;
        }
        this.pendingVisCtx = null;
    }

    registerWidget(widget) {
        this.widgets.set(widget.descriptor.numericId, widget);
        return widget.el;
    }

    makeModule(id, title, subtitle, {group = "", cls = ""} = {}) {
        const section = document.createElement("section");
        section.className = `p4-module ${cls}`.trim();
        section.dataset.module = id;
        if (group) section.dataset.junoGroup = group;
        const head = document.createElement("div");
        head.className = "p4-module-header";
        const h3 = document.createElement("h3");
        h3.textContent = title;
        const sub = document.createElement("span");
        sub.textContent = subtitle;
        head.append(h3, sub);
        section.append(head);
        return section;
    }

    setJunoTab(tabId) {
        this.activeTab = tabId;
        if (!this.junoRoot) return;
        this.junoRoot.dataset.activeTab = tabId;
        for (const btn of this.junoRoot.querySelectorAll(".p4j-tab-btn")) {
            const active = btn.dataset.tab === tabId;
            btn.classList.toggle("active", active);
            btn.setAttribute("aria-pressed", String(active));
        }
    }

    buildJunoLayout() {
        this.container.classList.add("is-juno");
        this.container.classList.remove("is-fm");

        const root = document.createElement("div");
        root.className = "p4j-shell";
        root.dataset.activeTab = this.activeTab;
        this.junoRoot = root;

        // Compact contextual tab bar (visible on smaller viewports like 800x480)
        const tabBar = document.createElement("div");
        tabBar.className = "p4j-tabs";
        tabBar.setAttribute("role", "group");
        tabBar.setAttribute("aria-label", "Grupos do editor Juno");
        for (const t of JUNO_TAB_GROUPS) {
            const btn = document.createElement("button");
            btn.type = "button";
            btn.className = "p4j-tab-btn" + (t.id === this.activeTab ? " active" : "");
            btn.dataset.tab = t.id;
            btn.setAttribute("aria-pressed", String(t.id === this.activeTab));
            btn.textContent = t.label;
            btn.onclick = () => this.setJunoTab(t.id);
            tabBar.append(btn);
        }

        // Subtle signal flow header strip (conceptual guide, does not alter engine topology)
        const flowStrip = document.createElement("div");
        flowStrip.className = "p4j-flow-strip";
        flowStrip.innerHTML =
            '<span>DCO / OSC</span><span class="p4j-flow-arr">→</span>' +
            '<span>MIXER</span><span class="p4j-flow-arr">→</span>' +
            '<span>FILTER LPF24</span><span class="p4j-flow-arr">→</span>' +
            '<span>ADSR / AMP</span><span class="p4j-flow-arr">→</span>' +
            '<span>DELAY (SESSÃO)</span><span class="p4j-flow-sep">·</span>' +
            '<span class="p4j-flow-mod">LFO / MOD → destinos compatíveis</span>';

        const grid = document.createElement("div");
        grid.className = "p4j-grid";

        // 1. OSCILLATOR / DCO
        const dcoMod = this.makeModule("oscillator", "DCO / Oscillator", "fonte real da ROM", {group: "tone", cls: "p4j-mod-dco"});
        const originBar = document.createElement("div");
        originBar.className = "p4j-origin-bar";
        this.junoOriginBadges = {
            patch: document.createElement("span"),
            main: this.makeCompChip("Main"),
            sub: this.makeCompChip("Sub"),
            noise: this.makeCompChip("Noise"),
            pwm: this.makeCompChip("PWM"),
            lfo: this.makeCompChip("LFO")
        };
        this.junoOriginBadges.patch.className = "p4j-origin-id";
        originBar.append(
            this.junoOriginBadges.patch,
            this.junoOriginBadges.main,
            this.junoOriginBadges.sub,
            this.junoOriginBadges.noise,
            this.junoOriginBadges.pwm,
            this.junoOriginBadges.lfo
        );
        const dcoNote = document.createElement("div");
        dcoNote.className = "p4j-module-note";
        dcoNote.textContent = "Forma de onda definida pelo patch factory (contrato v1 não expõe troca direta de onda).";
        const dcoKnobs = document.createElement("div");
        dcoKnobs.className = "p4j-knob-row";
        if (this.byId.has(24)) dcoKnobs.append(this.registerWidget(createRotaryKnob(this.byId.get(24), this.callbacks, {size: "md", label: "Pulse Width"})));
        if (this.byId.has(25)) dcoKnobs.append(this.registerWidget(createRotaryKnob(this.byId.get(25), this.callbacks, {size: "md", label: "Detune"})));
        dcoMod.append(originBar, dcoKnobs, dcoNote);

        // 2. MIXER
        const mixMod = this.makeModule("mixer", "Mixer", "níveis e pan", {group: "tone", cls: "p4j-mod-mixer"});
        const mixStrip = document.createElement("div");
        mixStrip.className = "p4j-fader-strip";
        for (const [id, shortLabel] of [[21, "Main"], [22, "Sub"], [23, "Noise"], [26, "Patch"]]) {
            if (this.byId.has(id)) {
                mixStrip.append(this.registerWidget(createVerticalFader(this.byId.get(id), this.callbacks, {label: shortLabel, heightPx: 112})));
            }
        }
        const panWrap = document.createElement("div");
        panWrap.className = "p4j-pan-wrap";
        if (this.byId.has(27)) {
            panWrap.append(this.registerWidget(createRotaryKnob(this.byId.get(27), this.callbacks, {size: "sm", label: "Pan"})));
        }
        mixStrip.append(panWrap);
        mixMod.append(mixStrip);

        // 3. FILTER · LPF24 (Hero Module)
        const fltMod = this.makeModule("filter", "Filter · LPF24", "candB estabilizado", {group: "filter", cls: "p4j-mod-filter"});
        const fltBody = document.createElement("div");
        fltBody.className = "p4j-filter-body";
        const fltControls = document.createElement("div");
        fltControls.className = "p4j-filter-controls";
        const fltHeroRow = document.createElement("div");
        fltHeroRow.className = "p4j-knob-row hero";
        if (this.byId.has(0)) fltHeroRow.append(this.registerWidget(createRotaryKnob(this.byId.get(0), this.callbacks, {size: "hero", label: "Cutoff"})));
        if (this.byId.has(1)) fltHeroRow.append(this.registerWidget(createRotaryKnob(this.byId.get(1), this.callbacks, {size: "hero", label: "Resonance"})));
        const fltSubRow = document.createElement("div");
        fltSubRow.className = "p4j-knob-row";
        if (this.byId.has(19)) fltSubRow.append(this.registerWidget(createRotaryKnob(this.byId.get(19), this.callbacks, {size: "sm", label: "Env Amt"})));
        if (this.byId.has(20)) fltSubRow.append(this.registerWidget(createRotaryKnob(this.byId.get(20), this.callbacks, {size: "sm", label: "Keytrack"})));
        fltControls.append(fltHeroRow, fltSubRow);

        this.filterView = new FilterResponseView();
        fltBody.append(fltControls, this.filterView.el);
        fltMod.append(fltBody);

        // 4. ENVELOPE ADSR
        const envMod = this.makeModule("envelope", "Envelope ADSR", "EG0 · interativo", {group: "adsr", cls: "p4j-mod-adsr"});
        const envBody = document.createElement("div");
        envBody.className = "p4j-adsr-body";
        const envFaders = document.createElement("div");
        envFaders.className = "p4j-fader-strip compact";
        for (const [id, shortLabel] of [[2, "Attack"], [17, "Decay"], [18, "Sustain"], [3, "Release"]]) {
            if (this.byId.has(id)) {
                envFaders.append(this.registerWidget(createVerticalFader(this.byId.get(id), this.callbacks, {label: shortLabel, heightPx: 108})));
            }
        }
        this.adsrView = new AdsrEnvelopeView({onEdit: this.callbacks.onEdit, onFlush: this.callbacks.onFlush});
        envBody.append(envFaders, this.adsrView.el);
        envMod.append(envBody);

        // 5. LFO
        const lfoMod = this.makeModule("lfo", "LFO", "taxa / onda / destino", {group: "mod", cls: "p4j-mod-lfo"});
        const lfoTop = document.createElement("div");
        lfoTop.className = "p4j-lfo-top";
        const lfoKnobs = document.createElement("div");
        lfoKnobs.className = "p4j-knob-row";
        if (this.byId.has(48)) lfoKnobs.append(this.registerWidget(createRotaryKnob(this.byId.get(48), this.callbacks, {size: "sm", label: "Rate"})));
        if (this.byId.has(49)) lfoKnobs.append(this.registerWidget(createRotaryKnob(this.byId.get(49), this.callbacks, {size: "sm", label: "Depth"})));
        this.lfoView = new LfoWaveView();
        lfoTop.append(lfoKnobs, this.lfoView.el);
        const lfoEnums = document.createElement("div");
        lfoEnums.className = "p4j-enum-stack";
        if (this.byId.has(50)) lfoEnums.append(this.registerWidget(createEnumSelector(this.byId.get(50), this.callbacks, {mode: "pills", label: "Onda"})));
        if (this.byId.has(51)) lfoEnums.append(this.registerWidget(createEnumSelector(this.byId.get(51), this.callbacks, {mode: "pills", label: "Destino"})));
        lfoMod.append(lfoTop, lfoEnums);

        // 6. MODULATION (single contract route)
        const modMod = this.makeModule("modulation", "Modulation", "rota única do contrato", {group: "mod", cls: "p4j-mod-route"});
        const modFlow = document.createElement("div");
        modFlow.className = "p4j-route-banner";
        modFlow.innerHTML =
            '<span class="p4j-route-src">—</span>' +
            '<span class="p4j-route-line"><span class="p4j-route-amt">—</span></span>' +
            '<span class="p4j-route-dst">—</span>';
        this.junoModFlow = {
            banner: modFlow,
            src: modFlow.querySelector(".p4j-route-src"),
            amt: modFlow.querySelector(".p4j-route-amt"),
            dst: modFlow.querySelector(".p4j-route-dst")
        };
        const modTop = document.createElement("div");
        modTop.className = "p4j-mod-top";
        if (this.byId.has(52)) modTop.append(this.registerWidget(createToggleControl(this.byId.get(52), this.callbacks, {label: "Enable"})));
        if (this.byId.has(55)) modTop.append(this.registerWidget(createHorizontalSlider(this.byId.get(55), this.callbacks, {label: "Amount"})));
        const modEnums = document.createElement("div");
        modEnums.className = "p4j-enum-stack";
        if (this.byId.has(53)) modEnums.append(this.registerWidget(createEnumSelector(this.byId.get(53), this.callbacks, {mode: "pills", label: "Source"})));
        if (this.byId.has(54)) modEnums.append(this.registerWidget(createEnumSelector(this.byId.get(54), this.callbacks, {mode: "pills", label: "Destination"})));
        if (this.byId.has(56)) modEnums.append(this.registerWidget(createEnumSelector(this.byId.get(56), this.callbacks, {mode: "pills", label: "Polarity"})));
        modMod.append(modFlow, modTop, modEnums);

        // 7. FX & PERFORMANCE (distinct Patch vs Session sub-blocks)
        const fxMod = this.makeModule("shared", "FX & Performance", "patch vs sessão", {group: "fx", cls: "p4j-mod-fx"});
        const fxSplit = document.createElement("div");
        fxSplit.className = "p4j-fx-split";

        const patchBox = document.createElement("div");
        patchBox.className = "p4j-scope-box";
        const patchCap = document.createElement("div");
        patchCap.className = "p4j-scope-cap";
        patchCap.textContent = "PATCH (V2)";
        const patchRow = document.createElement("div");
        patchRow.className = "p4j-knob-row";
        if (this.byId.has(28)) patchRow.append(this.registerWidget(createRotaryKnob(this.byId.get(28), this.callbacks, {size: "sm", label: "Vel Sens"})));
        patchBox.append(patchCap, patchRow);

        const sessBox = document.createElement("div");
        sessBox.className = "p4j-scope-box is-session";
        const sessCap = document.createElement("div");
        sessCap.className = "p4j-scope-cap";
        sessCap.textContent = "SESSÃO · DELAY (FORA DO V2)";
        const sessRow = document.createElement("div");
        sessRow.className = "p4j-knob-row";
        if (this.byId.has(64)) sessRow.append(this.registerWidget(createRotaryKnob(this.byId.get(64), this.callbacks, {size: "sm", label: "Time"})));
        if (this.byId.has(65)) sessRow.append(this.registerWidget(createRotaryKnob(this.byId.get(65), this.callbacks, {size: "sm", label: "Feedback"})));
        if (this.byId.has(66)) sessRow.append(this.registerWidget(createRotaryKnob(this.byId.get(66), this.callbacks, {size: "sm", label: "Mix"})));
        sessBox.append(sessCap, sessRow);

        const fxNote = document.createElement("div");
        fxNote.className = "p4j-module-note";
        fxNote.textContent = "Chorus, Reverb, EQ e Delay Sync não fazem parte do Parameter Contract v1.";

        fxSplit.append(patchBox, sessBox);
        fxMod.append(fxSplit, fxNote);

        grid.append(dcoMod, mixMod, fltMod, envMod, lfoMod, modMod, fxMod);
        root.append(tabBar, flowStrip, grid);
        this.container.replaceChildren(root);
    }

    makeCompChip(label) {
        const span = document.createElement("span");
        span.className = "p4j-comp-chip";
        span.textContent = label;
        return span;
    }

    buildFmLayout() {
        this.container.classList.add("is-fm");
        this.container.classList.remove("is-juno");
        this.junoRoot = null;
        this.filterView = null;
        this.adsrView = null;
        this.lfoView = null;
        this.junoOriginBadges = null;
        this.junoModFlow = null;

        const fragment = document.createDocumentFragment();
        for (const mod of FM_MODULES) {
            const list = this.descriptors.filter(mod.match);
            if (!list.length) continue;
            const section = this.makeModule(mod.id, mod.title, mod.subtitle, {cls: mod.span2 ? "span-2" : ""});
            const body = document.createElement("div");
            body.className = mod.opGrid ? "p4-op-grid" : "p4-param-list";
            for (const descriptor of list) {
                let widget;
                if (descriptor.type === "boolean") widget = createToggleControl(descriptor, this.callbacks);
                else if (descriptor.type === "enum") widget = createEnumSelector(descriptor, this.callbacks, {mode: "select"});
                else widget = createHorizontalSlider(descriptor, this.callbacks);
                body.append(this.registerWidget(widget));
            }
            section.append(body);
            fragment.append(section);
        }
        this.container.replaceChildren(fragment);
    }

    ensureLayout(family) {
        if (family !== 0 && family !== 1) return false;
        if (this.builtFamily === family) return false;
        this.builtFamily = family;
        this.widgets.clear();
        this.cancelVisRaf();
        if (family === 1) this.buildJunoLayout();
        else this.buildFmLayout();
        return true;
    }

    updateAll({family, states, requests, accepting, changedIndices = null, patchInfo = null}) {
        const start = performance.now();
        if (family !== 0 && family !== 1) return;
        const rebuilt = this.ensureLayout(family);
        const idsToUpdate = (!rebuilt && Array.isArray(changedIndices))
            ? changedIndices.map(i => this.descriptors[i]?.numericId).filter(id => id !== undefined)
            : [...this.widgets.keys()];
        const hasSnapshot = Boolean(states);

        let visRelevant = rebuilt;
        for (const id of idsToUpdate) {
            const widget = this.widgets.get(id);
            if (!widget) continue;
            const index = this.indexById.get(id);
            const state = states ? states[index] : null;
            const request = requests?.get(id) ?? null;
            widget.update({state, request, accepting, hasSnapshot});
            if (VISUALIZER_WATCH_IDS.has(id)) visRelevant = true;
        }

        if (family === 1 && (visRelevant || rebuilt || changedIndices === null)) {
            this.scheduleJunoVisualizers({states, accepting, patchInfo});
        }

        const elapsed = performance.now() - start;
        this.domUpdates++;
        this.domUpdateSumMs += elapsed;
        if (elapsed > this.domUpdateMaxMs) this.domUpdateMaxMs = elapsed;
    }

    scheduleJunoVisualizers(ctx) {
        this.pendingVisCtx = ctx;
        if (this.visRaf !== null) return;
        this.visRaf = requestAnimationFrame(() => {
            this.visRaf = null;
            const pending = this.pendingVisCtx;
            this.pendingVisCtx = null;
            if (!pending || this.builtFamily !== 1) return;
            this.paintJunoVisualizers(pending);
        });
    }

    stateOf(states, id) {
        if (!states) return null;
        const idx = this.indexById.get(id);
        return idx === undefined ? null : (states[idx] ?? null);
    }

    paintJunoVisualizers({states, accepting, patchInfo}) {
        const start = performance.now();
        let didWork = false;

        if (this.junoOriginBadges) {
            const meta = patchInfo ? getJunoEditorialMeta(patchInfo.id) : null;
            const patchText = patchInfo
                ? `#${patchInfo.id}${meta ? ` · ${meta.bank}` : ""}`
                : "Patch —";
            if (this.junoOriginBadges.patch.textContent !== patchText) {
                this.junoOriginBadges.patch.textContent = patchText;
            }
            const setActive = (el, on) => el.classList.toggle("active", Boolean(on));
            setActive(this.junoOriginBadges.main, this.stateOf(states, 21));
            setActive(this.junoOriginBadges.sub, this.stateOf(states, 22));
            setActive(this.junoOriginBadges.noise, this.stateOf(states, 23));
            setActive(this.junoOriginBadges.pwm, this.stateOf(states, 24));
            setActive(this.junoOriginBadges.lfo, this.stateOf(states, 48));
        }

        const cutoff = this.stateOf(states, 0);
        const res = this.stateOf(states, 1);
        const fltEnv = this.stateOf(states, 19);
        const fltKt = this.stateOf(states, 20);
        const lfoRate = this.stateOf(states, 48);
        const lfoDepth = this.stateOf(states, 49);
        const lfoWave = this.stateOf(states, 50);
        const lfoDest = this.stateOf(states, 51);
        const modEn = this.stateOf(states, 52);
        const modSrc = this.stateOf(states, 53);
        const modDst = this.stateOf(states, 54);
        const modAmt = this.stateOf(states, 55);
        const modPol = this.stateOf(states, 56);

        if (this.filterView) {
            const lfoToCutoff = Boolean(lfoDest && Math.round(lfoDest.applied) === 2 && lfoDepth && lfoDepth.applied > 0);
            const modToCutoff = Boolean(modEn && modEn.applied && modSrc && Math.round(modSrc.applied) === 1 && modDst && Math.round(modDst.applied) === 3);
            didWork = this.filterView.update({
                cutoffHz: cutoff?.applied,
                resonance: res?.applied,
                envAmt: fltEnv?.applied ?? 0,
                keytrack: fltKt?.applied ?? 0,
                lfoToCutoff,
                modWheelToCutoff: modToCutoff,
                available: Boolean(cutoff && res)
            }) || didWork;
        }

        if (this.adsrView) {
            const att = this.stateOf(states, 2);
            const dec = this.stateOf(states, 17);
            const sus = this.stateOf(states, 18);
            const rel = this.stateOf(states, 3);
            didWork = this.adsrView.update({
                attackMs: att?.applied ?? 10,
                decayMs: dec?.applied ?? 200,
                sustainPct: sus?.applied ?? 50,
                releaseMs: rel?.applied ?? 200,
                available: Boolean(att && dec && sus && rel),
                accepting
            }) || didWork;
        }

        if (this.lfoView) {
            const waveDesc = this.byId.get(50);
            const waveIdx = lfoWave?.applied ?? 0;
            const waveLabel = waveDesc ? formatParameterValue(waveDesc, waveIdx) : String(waveIdx);
            didWork = this.lfoView.update({
                waveIndex: waveIdx,
                waveLabel,
                depthPct: lfoDepth?.applied ?? 0,
                rateHz: lfoRate?.applied ?? 1,
                available: Boolean(lfoRate && lfoWave)
            }) || didWork;
        }

        if (this.junoModFlow) {
            const enabled = Boolean(modEn && modEn.applied);
            const srcDesc = this.byId.get(53);
            const dstDesc = this.byId.get(54);
            const polDesc = this.byId.get(56);
            this.junoModFlow.banner.classList.toggle("is-active", enabled);
            this.junoModFlow.src.textContent = (modSrc && srcDesc) ? formatParameterValue(srcDesc, modSrc.applied) : "—";
            this.junoModFlow.dst.textContent = (modDst && dstDesc) ? formatParameterValue(dstDesc, modDst.applied) : "—";
            const amtVal = modAmt ? `${modAmt.applied > 0 ? "+" : ""}${Math.round(modAmt.applied)}%` : "—";
            const polVal = (modPol && polDesc) ? formatParameterValue(polDesc, modPol.applied) : "";
            this.junoModFlow.amt.textContent = enabled ? `${amtVal}${polVal ? ` · ${polVal}` : ""}` : "DESLIGADA";
        }

        if (didWork) {
            const elapsed = performance.now() - start;
            this.visUpdates++;
            this.visUpdateSumMs += elapsed;
            if (elapsed > this.visUpdateMaxMs) this.visUpdateMaxMs = elapsed;
        }
    }

    metrics() {
        return {
            updates: this.domUpdates,
            meanMs: this.domUpdates ? this.domUpdateSumMs / this.domUpdates : 0,
            maxMs: this.domUpdateMaxMs,
            visUpdates: this.visUpdates,
            visMeanMs: this.visUpdates ? this.visUpdateSumMs / this.visUpdates : 0,
            visMaxMs: this.visUpdateMaxMs
        };
    }
}
