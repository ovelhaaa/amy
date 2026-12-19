// Reusable contract-driven musical controls for P4my Studio Reference.
// Every widget binds directly to a Parameter Contract v1 descriptor and reports
// user gestures through {onEdit, onFlush, onReset} without storing shadow state.

import {
    availableEnumOptions,
    clamp,
    formatCompactValue,
    formatParameterValue,
    fromNormalized,
    isBipolarDescriptor,
    stepValue,
    toNormalized
} from "./parameter-math.mjs";

const SVG_NS = "http://www.w3.org/2000/svg";

const POLICY_HINTS = {
    block: "Fronteira de bloco",
    envelope: "Envelope",
    note: "Por nota (velocity)",
    topology: "Topologia (exige 0 notas)",
    delay: "Delay da sessão (fora do V2)"
};

function svgEl(tag, attrs = {}) {
    const node = document.createElementNS(SVG_NS, tag);
    for (const [k, v] of Object.entries(attrs)) node.setAttribute(k, String(v));
    return node;
}

function polarToCartesian(cx, cy, r, angleDeg) {
    const rad = ((angleDeg - 90) * Math.PI) / 180;
    return {x: cx + r * Math.cos(rad), y: cy + r * Math.sin(rad)};
}

function arcPath(cx, cy, r, startDeg, endDeg) {
    if (Math.abs(endDeg - startDeg) < 0.1) return "";
    const s = Math.min(startDeg, endDeg);
    const e = Math.max(startDeg, endDeg);
    const start = polarToCartesian(cx, cy, r, e);
    const end = polarToCartesian(cx, cy, r, s);
    const largeArc = e - s <= 180 ? "0" : "1";
    return `M${start.x.toFixed(2)},${start.y.toFixed(2)} A${r},${r} 0 ${largeArc},0 ${end.x.toFixed(2)},${end.y.toFixed(2)}`;
}

export function buildTooltipText(descriptor, state = null, request = null) {
    const curveLabel = descriptor.curve === "logarithmic" ? "logarítmica" : "linear";
    const unitLabel = descriptor.unit ? ` ${descriptor.unit}` : "";
    const lines = [
        `${descriptor.label} [${descriptor.id} · #${descriptor.numericId}]`,
        descriptor.description,
        `Domínio: ${descriptor.min}–${descriptor.max}${unitLabel} · curva ${curveLabel}`,
        `Escopo: ${descriptor.scope === "session" ? "Sessão (não persistido em V2)" : "Patch (persistido em V2)"}`,
        `Aplicação: ${POLICY_HINTS[descriptor.policy] || descriptor.policy}`
    ];
    if (state) {
        lines.push(`Original: ${formatParameterValue(descriptor, state.original)} · Aplicado: ${formatParameterValue(descriptor, state.applied)}`);
    }
    if (request?.status) {
        lines.push(`Estado: ${request.status}`);
    }
    return lines.join("\n");
}

function isRequestPending(request) {
    if (!request) return false;
    if (typeof request.pending === "boolean") return request.pending;
    return Boolean(request.seq || request.status === "Aguardando envio" || request.status === "Aguardando confirmação");
}

function createSharedMeta(descriptor, {compact = false, onReset}) {
    const dot = document.createElement("span");
    dot.className = "p4c-override-dot";
    dot.setAttribute("aria-hidden", "true");

    const resetBtn = document.createElement("button");
    resetBtn.type = "button";
    resetBtn.className = "p4-param-reset";
    resetBtn.textContent = "↺";
    resetBtn.title = descriptor.scope === "session" ? "Restaurar padrão da sessão" : "Restaurar original do patch";
    resetBtn.setAttribute("aria-label", `Restaurar ${descriptor.label}`);
    resetBtn.disabled = true;
    resetBtn.onclick = () => onReset(descriptor.numericId);

    const exactInput = document.createElement("input");
    exactInput.type = "number";
    exactInput.className = "p4-param-exact";
    exactInput.min = String(descriptor.min);
    exactInput.max = String(descriptor.max);
    exactInput.step = descriptor.step > 0 ? String(descriptor.step) : "any";
    exactInput.setAttribute("aria-label", `${descriptor.label} (valor exato)`);

    const readout = document.createElement("div");
    readout.className = compact ? "p4c-readout compact" : "p4c-readout";
    const origEl = document.createElement("span");
    origEl.className = "p4c-orig";
    const appliedEl = document.createElement("span");
    appliedEl.className = "applied p4c-applied";
    const statusEl = document.createElement("span");
    statusEl.className = "p4c-status";
    readout.append(origEl, appliedEl, statusEl);

    return {dot, resetBtn, exactInput, readout, origEl, appliedEl, statusEl};
}

function applyCardStatus(el, shared, descriptor, {state, request, accepting, hasSnapshot}) {
    const available = Boolean(hasSnapshot && state);
    const pending = isRequestPending(request);
    const hasError = Boolean(request?.error);
    const enabled = Boolean(descriptor.writable && available && accepting);

    el.classList.toggle("is-unavailable", hasSnapshot && !state);
    el.classList.toggle("is-overridden", Boolean(state?.overridden));
    el.classList.toggle("is-pending", pending);
    el.classList.toggle("is-error", hasError);
    el.title = buildTooltipText(descriptor, available ? state : null, request);

    if (shared.resetBtn) shared.resetBtn.disabled = !enabled || (!state?.overridden && !pending);

    const origPrefix = descriptor.scope === "session" ? "Pad." : "Orig.";
    if (shared.origEl) {
        shared.origEl.textContent = available ? `${origPrefix} ${formatCompactValue(descriptor, state.original)}` : `${origPrefix} —`;
    }
    if (shared.appliedEl) {
        shared.appliedEl.textContent = available
            ? formatParameterValue(descriptor, state.applied)
            : (hasSnapshot ? "N/D neste patch" : "Aguardando");
    }
    if (shared.statusEl) {
        shared.statusEl.className = "p4c-status";
        if (hasError) {
            shared.statusEl.className = "p4c-status status-err";
            shared.statusEl.textContent = request.status;
        } else if (pending) {
            shared.statusEl.className = "p4c-status status-pend";
            const reqText = typeof request.requested === "number"
                ? formatCompactValue(descriptor, request.requested)
                : String(request.requested);
            shared.statusEl.textContent = `Pend. ${reqText}`;
        } else if (state?.overridden) {
            shared.statusEl.textContent = descriptor.scope === "session" ? "Sessão alt." : "Mod.";
        } else {
            shared.statusEl.textContent = "";
        }
    }
    return {available, pending, hasError, enabled};
}

function attachExactInputHandlers(input, descriptor, onEdit) {
    input.onchange = () => {
        if (input.value !== "" && Number.isFinite(input.valueAsNumber)) {
            onEdit(descriptor.numericId, input.valueAsNumber, {immediate: true});
        }
    };
    input.addEventListener("keydown", e => {
        if (e.key === "Enter") {
            input.blur();
        }
    });
}

function attachSliderKeyboard(el, descriptor, getCurrent, isEnabled, {onEdit, onFlush, onReset}, onPreview) {
    el.addEventListener("keydown", e => {
        if (!isEnabled()) return;
        const fine = e.shiftKey;
        let next = null;
        if (e.key === "ArrowUp" || e.key === "ArrowRight") next = stepValue(descriptor, getCurrent(), 1, {fine});
        else if (e.key === "ArrowDown" || e.key === "ArrowLeft") next = stepValue(descriptor, getCurrent(), -1, {fine});
        else if (e.key === "PageUp") next = stepValue(descriptor, getCurrent(), 5, {fine});
        else if (e.key === "PageDown") next = stepValue(descriptor, getCurrent(), -5, {fine});
        else if (e.key === "Home") next = descriptor.min;
        else if (e.key === "End") next = descriptor.max;
        else if (e.key === "Backspace" || e.key === "Delete") {
            e.preventDefault();
            onReset(descriptor.numericId);
            return;
        }
        if (next !== null) {
            e.preventDefault();
            onPreview(next);
            onEdit(descriptor.numericId, next, {immediate: false});
            onFlush();
        }
    });
}

// ---------------------------------------------------------------------------
// RotaryKnob (hero / md / sm)
// ---------------------------------------------------------------------------
export function createRotaryKnob(descriptor, callbacks, {size = "md", label = null} = {}) {
    const {onEdit, onFlush, onReset} = callbacks;
    const px = size === "hero" ? 72 : (size === "sm" ? 46 : 56);
    const cx = px / 2;
    const cy = px / 2;
    const trackR = px * 0.42;
    const START_DEG = -135;
    const END_DEG = 135;
    const bipolar = isBipolarDescriptor(descriptor);
    const zeroT = bipolar ? toNormalized(descriptor, 0) : 0;

    const el = document.createElement("div");
    el.className = `p4-param p4c-knob-card size-${size}` + (descriptor.scope === "session" ? " is-session" : "");
    el.dataset.paramId = String(descriptor.numericId);
    el.dataset.paramKey = descriptor.id;

    const head = document.createElement("div");
    head.className = "p4c-card-head";
    const shared = createSharedMeta(descriptor, {compact: true, onReset});
    const titleWrap = document.createElement("span");
    titleWrap.className = "p4c-label";
    const titleText = document.createElement("span");
    titleText.textContent = label || descriptor.label;
    titleWrap.append(shared.dot, titleText);
    head.append(titleWrap, shared.resetBtn);

    const dial = document.createElement("div");
    dial.className = "p4c-knob-dial";
    dial.setAttribute("role", "slider");
    dial.setAttribute("tabindex", "-1");
    dial.setAttribute("aria-label", descriptor.label);
    dial.setAttribute("aria-valuemin", String(descriptor.min));
    dial.setAttribute("aria-valuemax", String(descriptor.max));
    dial.style.width = `${px}px`;
    dial.style.height = `${px}px`;

    const svg = svgEl("svg", {viewBox: `0 0 ${px} ${px}`, width: px, height: px, class: "p4c-knob-svg"});
    const ticksGroup = svgEl("g", {class: "p4c-knob-ticks"});
    for (let i = 0; i <= 10; i++) {
        const ang = START_DEG + (i / 10) * (END_DEG - START_DEG);
        const p1 = polarToCartesian(cx, cy, trackR + 3, ang);
        const p2 = polarToCartesian(cx, cy, trackR + (i % 5 === 0 ? 6 : 4.5), ang);
        ticksGroup.append(svgEl("line", {x1: p1.x.toFixed(1), y1: p1.y.toFixed(1), x2: p2.x.toFixed(1), y2: p2.y.toFixed(1)}));
    }
    const bgArc = svgEl("path", {class: "p4c-knob-track", d: arcPath(cx, cy, trackR, START_DEG, END_DEG)});
    const activeArc = svgEl("path", {class: "p4c-knob-arc", d: ""});
    const cap = svgEl("circle", {class: "p4c-knob-cap", cx, cy, r: (px * 0.30).toFixed(1)});
    const pointer = svgEl("line", {class: "p4c-knob-pointer", x1: cx, y1: cy, x2: cx, y2: (cy - px * 0.27).toFixed(1)});
    svg.append(ticksGroup, bgArc, activeArc, cap, pointer);
    dial.append(svg);

    attachExactInputHandlers(shared.exactInput, descriptor, onEdit);

    let currentValue = descriptor.min;
    let enabled = false;
    let dragging = false;
    let dragStartY = 0;
    let dragStartT = 0;

    function paintValue(val) {
        currentValue = clamp(val, descriptor.min, descriptor.max);
        const t = toNormalized(descriptor, currentValue);
        const ang = START_DEG + t * (END_DEG - START_DEG);
        const fromDeg = bipolar ? (START_DEG + zeroT * (END_DEG - START_DEG)) : START_DEG;
        activeArc.setAttribute("d", arcPath(cx, cy, trackR, fromDeg, ang));
        const pOuter = polarToCartesian(cx, cy, px * 0.29, ang);
        const pInner = polarToCartesian(cx, cy, px * 0.11, ang);
        pointer.setAttribute("x1", pInner.x.toFixed(1));
        pointer.setAttribute("y1", pInner.y.toFixed(1));
        pointer.setAttribute("x2", pOuter.x.toFixed(1));
        pointer.setAttribute("y2", pOuter.y.toFixed(1));
        dial.setAttribute("aria-valuenow", String(Number(currentValue.toFixed(3))));
        dial.setAttribute("aria-valuetext", formatParameterValue(descriptor, currentValue));
    }

    dial.addEventListener("pointerdown", e => {
        if (!enabled || e.button !== 0) return;
        e.preventDefault();
        dial.focus();
        dragging = true;
        dragStartY = e.clientY;
        dragStartT = toNormalized(descriptor, currentValue);
        dial.setPointerCapture(e.pointerId);
        el.classList.add("is-dragging");
    });
    dial.addEventListener("pointermove", e => {
        if (!dragging) return;
        const dy = dragStartY - e.clientY;
        const sensitivity = e.shiftKey ? 480 : 140;
        const nextT = clamp(dragStartT + dy / sensitivity, 0, 1);
        dragStartY = e.clientY;
        dragStartT = nextT;
        const nextVal = fromNormalized(descriptor, nextT);
        paintValue(nextVal);
        if (document.activeElement !== shared.exactInput) {
            shared.exactInput.value = String(Number(nextVal.toFixed(3)));
        }
        onEdit(descriptor.numericId, nextVal, {immediate: false});
    });
    const endDrag = () => {
        if (!dragging) return;
        dragging = false;
        el.classList.remove("is-dragging");
        onFlush();
    };
    dial.addEventListener("pointerup", endDrag);
    dial.addEventListener("pointercancel", endDrag);
    dial.addEventListener("lostpointercapture", endDrag);
    dial.addEventListener("dblclick", () => {
        if (enabled) onReset(descriptor.numericId);
    });

    attachSliderKeyboard(dial, descriptor, () => currentValue, () => enabled, callbacks, next => {
        paintValue(next);
        if (document.activeElement !== shared.exactInput) {
            shared.exactInput.value = String(Number(next.toFixed(3)));
        }
    });

    const inputWrap = document.createElement("div");
    inputWrap.className = "p4c-input-wrap";
    inputWrap.append(shared.exactInput);

    el.append(head, dial, inputWrap, shared.readout);
    paintValue(descriptor.min);

    return {
        el,
        descriptor,
        update(ctx) {
            const status = applyCardStatus(el, shared, descriptor, ctx);
            enabled = status.enabled;
            dial.setAttribute("aria-disabled", String(!enabled));
            dial.setAttribute("tabindex", enabled ? "0" : "-1");
            shared.exactInput.disabled = !enabled;
            if (status.available && !dragging && !status.pending) {
                paintValue(ctx.state.applied);
                if (document.activeElement !== shared.exactInput) {
                    shared.exactInput.value = String(Number(ctx.state.applied.toFixed(3)));
                }
            } else if (status.available && !dragging && status.pending && typeof ctx.request?.requested === "number") {
                paintValue(ctx.request.requested);
            }
        },
        destroy() {}
    };
}

// ---------------------------------------------------------------------------
// VerticalFader (Mixer & ADSR)
// ---------------------------------------------------------------------------
export function createVerticalFader(descriptor, callbacks, {label = null, heightPx = 112} = {}) {
    const {onEdit, onFlush, onReset} = callbacks;
    const el = document.createElement("div");
    el.className = "p4-param p4c-fader-card" + (descriptor.scope === "session" ? " is-session" : "");
    el.dataset.paramId = String(descriptor.numericId);
    el.dataset.paramKey = descriptor.id;

    const shared = createSharedMeta(descriptor, {compact: true, onReset});
    const head = document.createElement("div");
    head.className = "p4c-card-head";
    const titleWrap = document.createElement("span");
    titleWrap.className = "p4c-label";
    const titleText = document.createElement("span");
    titleText.textContent = label || descriptor.label;
    titleWrap.append(shared.dot, titleText);
    head.append(titleWrap, shared.resetBtn);

    const track = document.createElement("div");
    track.className = "p4c-fader-track";
    track.style.height = `${heightPx}px`;
    track.setAttribute("role", "slider");
    track.setAttribute("aria-orientation", "vertical");
    track.setAttribute("tabindex", "-1");
    track.setAttribute("aria-label", descriptor.label);
    track.setAttribute("aria-valuemin", String(descriptor.min));
    track.setAttribute("aria-valuemax", String(descriptor.max));

    const slot = document.createElement("div");
    slot.className = "p4c-fader-slot";
    const fill = document.createElement("div");
    fill.className = "p4c-fader-fill";
    const thumb = document.createElement("div");
    thumb.className = "p4c-fader-thumb";
    track.append(slot, fill, thumb);

    attachExactInputHandlers(shared.exactInput, descriptor, onEdit);

    let currentValue = descriptor.min;
    let enabled = false;
    let dragging = false;
    let dragStartY = 0;
    let dragStartT = 0;

    function paintValue(val) {
        currentValue = clamp(val, descriptor.min, descriptor.max);
        const t = toNormalized(descriptor, currentValue);
        const pct = t * 100;
        fill.style.height = `${pct.toFixed(1)}%`;
        thumb.style.bottom = `calc(${pct.toFixed(1)}% - 7px)`;
        track.setAttribute("aria-valuenow", String(Number(currentValue.toFixed(3))));
        track.setAttribute("aria-valuetext", formatParameterValue(descriptor, currentValue));
    }

    function valueFromPointerY(clientY) {
        const rect = track.getBoundingClientRect();
        const pad = 7;
        const inner = Math.max(20, rect.height - pad * 2);
        return clamp((rect.bottom - pad - clientY) / inner, 0, 1);
    }

    track.addEventListener("pointerdown", e => {
        if (!enabled || e.button !== 0) return;
        e.preventDefault();
        track.focus();
        dragging = true;
        dragStartY = e.clientY;
        const directT = e.shiftKey ? toNormalized(descriptor, currentValue) : valueFromPointerY(e.clientY);
        dragStartT = directT;
        track.setPointerCapture(e.pointerId);
        el.classList.add("is-dragging");
        if (!e.shiftKey) {
            const nextVal = fromNormalized(descriptor, directT);
            paintValue(nextVal);
            if (document.activeElement !== shared.exactInput) {
                shared.exactInput.value = String(Number(nextVal.toFixed(3)));
            }
            onEdit(descriptor.numericId, nextVal, {immediate: false});
        }
    });
    track.addEventListener("pointermove", e => {
        if (!dragging) return;
        let nextT;
        if (e.shiftKey) {
            const dy = dragStartY - e.clientY;
            nextT = clamp(dragStartT + dy / 420, 0, 1);
            dragStartY = e.clientY;
            dragStartT = nextT;
        } else {
            nextT = valueFromPointerY(e.clientY);
            dragStartY = e.clientY;
            dragStartT = nextT;
        }
        const nextVal = fromNormalized(descriptor, nextT);
        paintValue(nextVal);
        if (document.activeElement !== shared.exactInput) {
            shared.exactInput.value = String(Number(nextVal.toFixed(3)));
        }
        onEdit(descriptor.numericId, nextVal, {immediate: false});
    });
    const endDrag = () => {
        if (!dragging) return;
        dragging = false;
        el.classList.remove("is-dragging");
        onFlush();
    };
    track.addEventListener("pointerup", endDrag);
    track.addEventListener("pointercancel", endDrag);
    track.addEventListener("lostpointercapture", endDrag);
    track.addEventListener("dblclick", () => {
        if (enabled) onReset(descriptor.numericId);
    });

    attachSliderKeyboard(track, descriptor, () => currentValue, () => enabled, callbacks, next => {
        paintValue(next);
        if (document.activeElement !== shared.exactInput) {
            shared.exactInput.value = String(Number(next.toFixed(3)));
        }
    });

    const inputWrap = document.createElement("div");
    inputWrap.className = "p4c-input-wrap";
    inputWrap.append(shared.exactInput);

    el.append(head, track, inputWrap, shared.readout);
    paintValue(descriptor.min);

    return {
        el,
        descriptor,
        update(ctx) {
            const status = applyCardStatus(el, shared, descriptor, ctx);
            enabled = status.enabled;
            track.setAttribute("aria-disabled", String(!enabled));
            track.setAttribute("tabindex", enabled ? "0" : "-1");
            shared.exactInput.disabled = !enabled;
            if (status.available && !dragging && !status.pending) {
                paintValue(ctx.state.applied);
                if (document.activeElement !== shared.exactInput) {
                    shared.exactInput.value = String(Number(ctx.state.applied.toFixed(3)));
                }
            } else if (status.available && !dragging && status.pending && typeof ctx.request?.requested === "number") {
                paintValue(ctx.request.requested);
            }
        },
        destroy() {}
    };
}

// ---------------------------------------------------------------------------
// HorizontalSlider (compact row control, also used by FM editor)
// ---------------------------------------------------------------------------
export function createHorizontalSlider(descriptor, callbacks, {label = null} = {}) {
    const {onEdit, onFlush, onReset} = callbacks;
    const el = document.createElement("div");
    el.className = "p4-param p4c-hslider-card" + (descriptor.scope === "session" ? " is-session" : "");
    el.dataset.paramId = String(descriptor.numericId);
    el.dataset.paramKey = descriptor.id;

    const shared = createSharedMeta(descriptor, {compact: false, onReset});
    const head = document.createElement("div");
    head.className = "p4-param-head";
    const titleWrap = document.createElement("span");
    titleWrap.className = "p4-param-label";
    const titleText = document.createElement("span");
    titleText.textContent = (label || descriptor.label) + (descriptor.scope === "session" ? " · Sessão" : "");
    titleWrap.append(shared.dot, titleText);
    head.append(titleWrap, shared.resetBtn);

    const row = document.createElement("div");
    row.className = "p4-param-control-row";
    const slider = document.createElement("input");
    slider.type = "range";
    slider.className = "p4-param-slider";
    slider.min = "0";
    slider.max = "1";
    slider.step = "0.001";
    slider.setAttribute("aria-label", descriptor.label);
    slider.oninput = () => {
        const val = fromNormalized(descriptor, slider.value);
        if (document.activeElement !== shared.exactInput) {
            shared.exactInput.value = String(Number(val.toFixed(3)));
        }
        onEdit(descriptor.numericId, val, {immediate: false});
    };
    slider.onchange = () => onFlush();
    slider.onpointerup = () => onFlush();

    attachExactInputHandlers(shared.exactInput, descriptor, onEdit);
    row.append(slider, shared.exactInput);
    el.append(head, row, shared.readout);

    return {
        el,
        descriptor,
        update(ctx) {
            const status = applyCardStatus(el, shared, descriptor, ctx);
            slider.disabled = !status.enabled;
            shared.exactInput.disabled = !status.enabled;
            if (status.available && !status.pending) {
                if (document.activeElement !== slider) {
                    slider.value = String(toNormalized(descriptor, ctx.state.applied));
                }
                if (document.activeElement !== shared.exactInput) {
                    shared.exactInput.value = String(Number(ctx.state.applied.toFixed(3)));
                }
            }
        },
        destroy() {}
    };
}

// ---------------------------------------------------------------------------
// EnumSelector ("pills" for compact enums, "select" for large enums like FM Algorithm)
// ---------------------------------------------------------------------------
export function createEnumSelector(descriptor, callbacks, {mode = "select", label = null} = {}) {
    const {onEdit, onReset} = callbacks;
    const el = document.createElement("div");
    el.className = `p4-param p4c-enum-card mode-${mode}` + (descriptor.scope === "session" ? " is-session" : "");
    el.dataset.paramId = String(descriptor.numericId);
    el.dataset.paramKey = descriptor.id;

    const shared = createSharedMeta(descriptor, {compact: mode === "pills", onReset});
    const head = document.createElement("div");
    head.className = "p4-param-head";
    const titleWrap = document.createElement("span");
    titleWrap.className = "p4-param-label";
    const titleText = document.createElement("span");
    titleText.textContent = label || descriptor.label;
    titleWrap.append(shared.dot, titleText);
    head.append(titleWrap, shared.resetBtn);

    const row = document.createElement("div");
    row.className = mode === "pills" ? "p4c-pills" : "p4-param-control-row";
    if (mode === "pills") row.setAttribute("role", "radiogroup");
    row.setAttribute("aria-label", descriptor.label);

    let select = null;
    let pills = [];
    let lastMask = null;

    if (mode === "select") {
        select = document.createElement("select");
        select.className = "p4-param-select";
        select.setAttribute("aria-label", descriptor.label);
        select.onchange = () => {
            if (select.value !== "") onEdit(descriptor.numericId, Number(select.value), {immediate: true});
        };
        row.append(select);
    }

    el.append(head, row, shared.readout);

    function syncOptions(mask, enabled) {
        if (mask === lastMask) return;
        lastMask = mask;
        const opts = availableEnumOptions(descriptor, mask);
        if (mode === "select") {
            select.replaceChildren(...opts.map(o => new Option(o.label, String(o.value))));
        } else {
            pills = opts.map(o => {
                const btn = document.createElement("button");
                btn.type = "button";
                btn.className = "p4c-pill";
                btn.dataset.value = String(o.value);
                btn.setAttribute("role", "radio");
                btn.setAttribute("aria-checked", "false");
                btn.textContent = o.label;
                btn.disabled = !enabled;
                btn.onclick = () => onEdit(descriptor.numericId, o.value, {immediate: true});
                return btn;
            });
            row.replaceChildren(...pills);
        }
    }

    return {
        el,
        descriptor,
        update(ctx) {
            const status = applyCardStatus(el, shared, descriptor, ctx);
            const mask = ctx.state?.options ?? descriptor.options;
            syncOptions(mask, status.enabled);
            if (mode === "select") {
                select.disabled = !status.enabled;
                if (status.available && document.activeElement !== select && !status.pending) {
                    select.value = String(Math.round(ctx.state.applied));
                }
            } else {
                const current = status.available ? Math.round(ctx.state.applied) : null;
                for (const btn of pills) {
                    const active = current !== null && Number(btn.dataset.value) === current;
                    btn.classList.toggle("active", active);
                    btn.setAttribute("aria-checked", String(active));
                    btn.disabled = !status.enabled;
                }
            }
        },
        destroy() {}
    };
}

// ---------------------------------------------------------------------------
// ToggleControl (Boolean LED switch)
// ---------------------------------------------------------------------------
export function createToggleControl(descriptor, callbacks, {label = null} = {}) {
    const {onEdit, onReset} = callbacks;
    const el = document.createElement("div");
    el.className = "p4-param p4c-toggle-card";
    el.dataset.paramId = String(descriptor.numericId);
    el.dataset.paramKey = descriptor.id;

    const shared = createSharedMeta(descriptor, {compact: true, onReset});
    const head = document.createElement("div");
    head.className = "p4-param-head";
    const titleWrap = document.createElement("span");
    titleWrap.className = "p4-param-label";
    const titleText = document.createElement("span");
    titleText.textContent = label || descriptor.label;
    titleWrap.append(shared.dot, titleText);
    head.append(titleWrap, shared.resetBtn);

    const switchRow = document.createElement("label");
    switchRow.className = "p4c-toggle-row";
    const checkbox = document.createElement("input");
    checkbox.type = "checkbox";
    checkbox.setAttribute("role", "switch");
    checkbox.setAttribute("aria-label", descriptor.label);
    checkbox.onchange = () => onEdit(descriptor.numericId, Number(checkbox.checked), {immediate: true});
    const pill = document.createElement("span");
    pill.className = "p4c-toggle-pill";
    const txt = document.createElement("span");
    txt.className = "p4c-toggle-text";
    txt.textContent = "Desligado";
    switchRow.append(checkbox, pill, txt);

    el.append(head, switchRow, shared.readout);

    return {
        el,
        descriptor,
        update(ctx) {
            const status = applyCardStatus(el, shared, descriptor, ctx);
            checkbox.disabled = !status.enabled;
            if (status.available && !status.pending) {
                const on = Boolean(ctx.state.applied);
                if (document.activeElement !== checkbox) checkbox.checked = on;
                checkbox.setAttribute("aria-checked", String(on));
                txt.textContent = on ? "Ligado" : "Desligado";
                el.classList.toggle("is-on", on);
            }
        },
        destroy() {}
    };
}
