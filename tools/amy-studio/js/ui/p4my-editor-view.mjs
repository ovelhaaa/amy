// Contract-driven Parameter Editor View for P4my Studio Reference.
// Pure presentation + DOM event emission; zero direct backend or Worker calls.

const POLICY_HINTS = {
    block: "Fronteira de bloco",
    envelope: "Envelope",
    note: "Por nota (velocity)",
    topology: "Topologia (exige 0 notas)",
    delay: "Delay da sessão"
};

const JUNO_MODULES = [
    {id: "oscillator", title: "Osciladores", subtitle: "juno", match: d => d.family === "juno" && d.group === "oscillator"},
    {id: "mixer", title: "Mixer", subtitle: "juno", match: d => d.family === "juno" && d.group === "mixer"},
    {id: "filter", title: "Filtro", subtitle: "juno", match: d => d.family === "juno" && d.group === "filter"},
    {id: "envelope", title: "Envelope", subtitle: "juno", match: d => d.family === "juno" && d.group === "envelope"},
    {id: "lfo", title: "LFO", subtitle: "compatível", match: d => d.group === "lfo"},
    {id: "modulation", title: "Modulação", subtitle: "compatível", match: d => d.group === "modulation"},
    {id: "shared", title: "Compartilhados & Sessão", subtitle: "nível / vel / delay", match: d =>
        d.numericId === 26 || d.numericId === 28 || d.scope === "session"}
];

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

function fmtVal(value, unit = "") {
    if (value == null || !Number.isFinite(value)) return "—";
    const text = Number(value.toFixed(3)).toLocaleString("pt-BR");
    return unit ? `${text} ${unit}` : text;
}

function toSliderPosition(descriptor, value) {
    const {min, max, curve} = descriptor;
    const clamped = Math.min(max, Math.max(min, Number.isFinite(value) ? value : min));
    if (curve === "logarithmic" && min > 0 && max > min) {
        return Math.log(clamped / min) / Math.log(max / min);
    }
    return max > min ? (clamped - min) / (max - min) : 0;
}

function fromSliderPosition(descriptor, pos) {
    const {min, max, step, curve} = descriptor;
    const t = Math.min(1, Math.max(0, Number(pos)));
    let value;
    if (curve === "logarithmic" && min > 0 && max > min) {
        value = min * ((max / min) ** t);
    } else {
        value = min + t * (max - min);
    }
    if (step > 0) value = Math.round(value / step) * step;
    return Math.min(max, Math.max(min, value));
}

function formatChoice(descriptor, value) {
    if (value == null || !Number.isFinite(value)) return "—";
    if (descriptor.type === "boolean") return value ? "Ligado" : "Desligado";
    if (descriptor.type === "enum") {
        if (!descriptor.optionLabels) return String(Math.round(value));
        const labels = descriptor.optionLabels.split("|");
        const idx = Math.round(value - descriptor.min);
        return labels[idx] || String(Math.round(value));
    }
    return fmtVal(value, descriptor.unit);
}

export class P4myEditorView {
    constructor(container, {onEdit, onFlush, onReset}) {
        this.container = container;
        this.onEdit = onEdit;
        this.onFlush = onFlush;
        this.onReset = onReset;
        this.descriptors = [];
        this.indexById = new Map();
        this.builtFamily = null;
        this.widgets = new Map();
        this.domUpdateSumMs = 0;
        this.domUpdateMaxMs = 0;
        this.domUpdates = 0;
    }

    setDescriptors(descriptors) {
        this.descriptors = descriptors;
        this.indexById = new Map(descriptors.map((d, i) => [d.numericId, i]));
        this.builtFamily = null;
        this.widgets.clear();
    }

    ensureLayout(family) {
        if (family !== 0 && family !== 1) return;
        if (this.builtFamily === family) return;
        this.builtFamily = family;
        this.widgets.clear();
        const modules = family === 1 ? JUNO_MODULES : FM_MODULES;
        const fragment = document.createDocumentFragment();
        for (const mod of modules) {
            const list = this.descriptors.filter(mod.match);
            if (!list.length) continue;
            const section = document.createElement("section");
            section.className = "p4-module" + (mod.span2 ? " span-2" : "");
            section.dataset.module = mod.id;
            const head = document.createElement("div");
            head.className = "p4-module-header";
            const title = document.createElement("h3");
            title.textContent = mod.title;
            const sub = document.createElement("span");
            sub.textContent = mod.subtitle;
            head.append(title, sub);
            const body = document.createElement("div");
            body.className = mod.opGrid ? "p4-op-grid" : "p4-param-list";
            for (const descriptor of list) {
                body.append(this.buildControl(descriptor));
            }
            section.append(head, body);
            fragment.append(section);
        }
        this.container.replaceChildren(fragment);
    }

    buildControl(descriptor) {
        const card = document.createElement("div");
        card.className = "p4-param";
        card.dataset.paramId = String(descriptor.numericId);
        card.dataset.paramKey = descriptor.id;

        const head = document.createElement("div");
        head.className = "p4-param-head";
        const label = document.createElement("span");
        label.className = "p4-param-label";
        const dot = document.createElement("span");
        dot.className = "p4-param-dot";
        const name = document.createElement("span");
        name.textContent = descriptor.label + (descriptor.scope === "session" ? " · Sessão" : "");
        label.title = `${descriptor.id} — ${descriptor.description} (${POLICY_HINTS[descriptor.policy] || descriptor.policy})`;
        label.append(dot, name);

        const resetBtn = document.createElement("button");
        resetBtn.type = "button";
        resetBtn.className = "p4-param-reset";
        resetBtn.textContent = "↺";
        resetBtn.title = descriptor.scope === "session" ? "Restaurar padrão da sessão" : "Restaurar original do patch";
        resetBtn.setAttribute("aria-label", `Restaurar ${descriptor.label}`);
        resetBtn.disabled = true;
        resetBtn.onclick = () => this.onReset(descriptor.numericId);
        head.append(label, resetBtn);

        const row = document.createElement("div");
        row.className = "p4-param-control-row";
        let slider = null, input = null, select = null, checkbox = null;

        if (descriptor.type === "boolean") {
            const toggleLabel = document.createElement("label");
            toggleLabel.style.cssText = "display:inline-flex;align-items:center;gap:6px;font-size:11px;color:var(--p4-text-dim);";
            checkbox = document.createElement("input");
            checkbox.type = "checkbox";
            checkbox.setAttribute("aria-label", descriptor.label);
            checkbox.style.accentColor = "var(--p4-orange)";
            checkbox.onchange = () => this.onEdit(descriptor.numericId, Number(checkbox.checked), {immediate: true});
            const txt = document.createElement("span");
            txt.textContent = "Ativo";
            toggleLabel.append(checkbox, txt);
            row.append(toggleLabel);
        } else if (descriptor.type === "enum") {
            select = document.createElement("select");
            select.className = "p4-param-select";
            select.setAttribute("aria-label", descriptor.label);
            select.onchange = () => {
                if (select.value !== "") {
                    this.onEdit(descriptor.numericId, Number(select.value), {immediate: true});
                }
            };
            row.append(select);
        } else {
            slider = document.createElement("input");
            slider.type = "range";
            slider.className = "p4-param-slider";
            slider.min = "0";
            slider.max = "1";
            slider.step = "0.001";
            slider.setAttribute("aria-label", descriptor.label);
            slider.oninput = () => {
                const value = fromSliderPosition(descriptor, slider.value);
                if (input && document.activeElement !== input) {
                    input.value = Number(value.toFixed(3));
                }
                this.onEdit(descriptor.numericId, value, {immediate: false});
            };
            slider.onchange = () => this.onFlush();
            slider.onpointerup = () => this.onFlush();

            input = document.createElement("input");
            input.type = "number";
            input.className = "p4-param-exact";
            input.min = String(descriptor.min);
            input.max = String(descriptor.max);
            input.step = descriptor.step > 0 ? String(descriptor.step) : "any";
            input.setAttribute("aria-label", `${descriptor.label} (valor exato)`);
            input.onchange = () => {
                if (input.value !== "") this.onEdit(descriptor.numericId, input.valueAsNumber, {immediate: true});
            };
            row.append(slider, input);
        }

        const meta = document.createElement("div");
        meta.className = "p4-param-meta";
        const origEl = document.createElement("span");
        const appliedEl = document.createElement("span");
        appliedEl.className = "applied";
        const statusEl = document.createElement("span");
        meta.append(origEl, appliedEl, statusEl);

        card.append(head, row, meta);
        this.widgets.set(descriptor.numericId, {
            descriptor, card, resetBtn, slider, input, select, checkbox,
            origEl, appliedEl, statusEl, lastOptions: null
        });
        return card;
    }

    updateAll({family, states, requests, accepting, changedIndices = null}) {
        const start = performance.now();
        if (family !== 0 && family !== 1) return;
        const rebuilt = this.builtFamily !== family;
        this.ensureLayout(family);
        const idsToUpdate = (!rebuilt && Array.isArray(changedIndices))
            ? changedIndices.map(i => this.descriptors[i]?.numericId).filter(id => id !== undefined)
            : [...this.widgets.keys()];
        for (const id of idsToUpdate) {
            const widget = this.widgets.get(id);
            if (!widget) continue;
            const index = this.indexById.get(id);
            const state = states ? states[index] : null;
            const request = requests?.get(id) ?? null;
            this.updateWidget(widget, state, request, accepting, Boolean(states));
        }
        const elapsed = performance.now() - start;
        this.domUpdates++;
        this.domUpdateSumMs += elapsed;
        if (elapsed > this.domUpdateMaxMs) this.domUpdateMaxMs = elapsed;
    }

    updateWidget(widget, state, request, accepting, hasSnapshot) {
        const {descriptor, card, resetBtn, slider, input, select, checkbox, origEl, appliedEl, statusEl} = widget;
        const available = Boolean(hasSnapshot && state);
        const isPending = Boolean(request && (request.seq || request.status === "Aguardando envio" || request.status === "Aguardando confirmação"));
        const hasError = Boolean(request?.error);
        const enabled = Boolean(descriptor.writable && available && accepting);

        card.classList.toggle("is-unavailable", hasSnapshot && !state);
        card.classList.toggle("is-overridden", Boolean(state?.overridden));
        card.classList.toggle("is-pending", isPending);
        card.classList.toggle("is-error", hasError);

        if (slider) slider.disabled = !enabled;
        if (input) input.disabled = !enabled;
        if (select) select.disabled = !enabled;
        if (checkbox) checkbox.disabled = !enabled;

        if (select) {
            const options = state?.options ?? descriptor.options;
            if (options !== widget.lastOptions) {
                const labels = descriptor.optionLabels ? descriptor.optionLabels.split("|") : [];
                const opts = [];
                for (let n = descriptor.min; n <= descriptor.max; n++) {
                    if ((options >>> (n - descriptor.min)) & 1) {
                        opts.push(new Option(labels[n - descriptor.min] || String(n), String(n)));
                    }
                }
                select.replaceChildren(...opts);
                widget.lastOptions = options;
            }
        }

        if (available) {
            if (checkbox && document.activeElement !== checkbox && !isPending) {
                checkbox.checked = Boolean(state.applied);
            }
            if (select && document.activeElement !== select && !isPending) {
                select.value = String(Math.round(state.applied));
            }
            if (slider && document.activeElement !== slider && !isPending) {
                slider.value = String(toSliderPosition(descriptor, state.applied));
            }
            if (input && document.activeElement !== input && !isPending) {
                input.value = String(Number(state.applied.toFixed(3)));
            }
        }

        resetBtn.disabled = !enabled || (!state?.overridden && !isPending);

        const origPrefix = descriptor.scope === "session" ? "Pad." : "Orig.";
        origEl.textContent = available ? `${origPrefix} ${formatChoice(descriptor, state.original)}` : `${origPrefix} —`;
        appliedEl.textContent = available ? `Apl. ${formatChoice(descriptor, state.applied)}` :
            (hasSnapshot ? "Indisponível neste patch" : "Aguardando runtime");

        statusEl.className = "";
        if (hasError) {
            statusEl.className = "status-err";
            statusEl.textContent = request.status;
        } else if (isPending) {
            statusEl.className = "status-pend";
            statusEl.textContent = `Pend. ${typeof request.requested === "number" ? formatChoice(descriptor, request.requested) : request.requested}`;
        } else if (state?.overridden) {
            statusEl.textContent = descriptor.scope === "session" ? "Sessão alt." : "Override";
        } else {
            statusEl.textContent = "";
        }
    }

    metrics() {
        return {
            updates: this.domUpdates,
            meanMs: this.domUpdates ? this.domUpdateSumMs / this.domUpdates : 0,
            maxMs: this.domUpdateMaxMs
        };
    }
}
