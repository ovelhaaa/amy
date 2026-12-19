// Lightweight SVG visualizers for P4my Studio Juno Sound Designer.
// Pure presentation driven strictly by applied Parameter Contract state.
// Redraws are skipped when inputs haven't changed and never run per audio quantum.

import {
    AMY_SAMPLE_RATE_HZ,
    clamp,
    computeAdsrCurvePoints,
    computeLfoWavePoints,
    computeLpf24Response,
    formatCompactValue
} from "./parameter-math.mjs";

const SVG_NS = "http://www.w3.org/2000/svg";

function svgEl(tag, attrs = {}) {
    const node = document.createElementNS(SVG_NS, tag);
    for (const [k, v] of Object.entries(attrs)) node.setAttribute(k, String(v));
    return node;
}

// ---------------------------------------------------------------------------
// FilterResponseView — Exact AMY FILTER_LPF24 static magnitude response
// ---------------------------------------------------------------------------
export class FilterResponseView {
    constructor() {
        this.width = 360;
        this.height = 176;
        this.padLeft = 36;
        this.padRight = 14;
        this.padTop = 16;
        this.padBottom = 26;
        this.minHz = 20;
        this.maxHz = 20000;
        this.minDb = -36;
        this.maxDb = 24;
        this.lastKey = "";

        this.el = document.createElement("div");
        this.el.className = "p4v-panel p4v-filter";

        const head = document.createElement("div");
        head.className = "p4v-head";
        this.titleEl = document.createElement("span");
        this.titleEl.textContent = "RESPOSTA LPF24 (ESTÁTICA)";
        this.badgeEl = document.createElement("span");
        this.badgeEl.className = "p4v-badge";
        this.badgeEl.textContent = "—";
        head.append(this.titleEl, this.badgeEl);

        this.svg = svgEl("svg", {
            viewBox: `0 0 ${this.width} ${this.height}`,
            class: "p4v-svg",
            role: "img",
            "aria-label": "Resposta de frequência do filtro LPF24"
        });

        const defs = svgEl("defs");
        const grad = svgEl("linearGradient", {id: "p4vFilterFill", x1: "0", y1: "0", x2: "0", y2: "1"});
        grad.append(
            svgEl("stop", {offset: "0%", "stop-color": "#e86f1c", "stop-opacity": "0.34"}),
            svgEl("stop", {offset: "100%", "stop-color": "#e86f1c", "stop-opacity": "0.02"})
        );
        defs.append(grad);
        this.svg.append(defs);

        this.buildGrid();

        this.envMarkerLine = svgEl("line", {class: "p4v-env-marker", x1: 0, y1: this.padTop, x2: 0, y2: this.height - this.padBottom, visibility: "hidden"});
        this.cutoffLine = svgEl("line", {class: "p4v-cutoff-line", x1: 0, y1: this.padTop, x2: 0, y2: this.height - this.padBottom});
        this.fillPath = svgEl("path", {class: "p4v-fill", fill: "url(#p4vFilterFill)"});
        this.curvePath = svgEl("path", {class: "p4v-curve"});
        this.peakDot = svgEl("circle", {class: "p4v-peak-dot", r: 3.5, visibility: "hidden"});
        this.svg.append(this.envMarkerLine, this.fillPath, this.cutoffLine, this.curvePath, this.peakDot);

        const foot = document.createElement("div");
        foot.className = "p4v-caption";
        this.captionEl = document.createElement("span");
        this.captionEl.textContent = "Modelo estático dos coeficientes AMY (48 kHz) · antes de EG, keytrack e modulação";
        this.modChipEl = document.createElement("span");
        this.modChipEl.className = "p4v-mod-chip";
        foot.append(this.captionEl, this.modChipEl);

        this.el.append(head, this.svg, foot);
    }

    xOf(hz) {
        const innerW = this.width - this.padLeft - this.padRight;
        const clamped = clamp(hz, this.minHz, this.maxHz);
        return this.padLeft + (Math.log(clamped / this.minHz) / Math.log(this.maxHz / this.minHz)) * innerW;
    }

    yOf(db) {
        const innerH = this.height - this.padTop - this.padBottom;
        const clamped = clamp(db, this.minDb, this.maxDb);
        return this.padTop + (1 - (clamped - this.minDb) / (this.maxDb - this.minDb)) * innerH;
    }

    buildGrid() {
        const g = svgEl("g", {class: "p4v-grid"});
        const baseY = this.height - this.padBottom;
        for (const hz of [50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]) {
            const x = this.xOf(hz);
            g.append(svgEl("line", {x1: x.toFixed(1), y1: this.padTop, x2: x.toFixed(1), y2: baseY}));
            const lbl = svgEl("text", {x: x.toFixed(1), y: this.height - 8, "text-anchor": "middle"});
            lbl.textContent = hz >= 1000 ? `${hz / 1000}k` : String(hz);
            g.append(lbl);
        }
        for (const db of [-36, -24, -12, 0, 12]) {
            const y = this.yOf(db);
            g.append(svgEl("line", {
                x1: this.padLeft, y1: y.toFixed(1), x2: this.width - this.padRight, y2: y.toFixed(1),
                class: db === 0 ? "p4v-grid-zero" : ""
            }));
            const lbl = svgEl("text", {x: this.padLeft - 5, y: (y + 3).toFixed(1), "text-anchor": "end"});
            lbl.textContent = db > 0 ? `+${db}` : String(db);
            g.append(lbl);
        }
        this.svg.append(g);
    }

    update({cutoffHz, resonance, envAmt = 0, keytrack = 0, lfoToCutoff = false, modWheelToCutoff = false, available = true}) {
        const key = available
            ? `${Math.round(cutoffHz * 10)}|${Math.round(resonance * 100)}|${Math.round(envAmt * 10)}|${Math.round(keytrack)}|${Number(lfoToCutoff)}|${Number(modWheelToCutoff)}`
            : "unavail";
        if (key === this.lastKey) return false;
        this.lastKey = key;

        if (!available || !Number.isFinite(cutoffHz) || !Number.isFinite(resonance)) {
            this.curvePath.setAttribute("d", "");
            this.fillPath.setAttribute("d", "");
            this.cutoffLine.setAttribute("visibility", "hidden");
            this.envMarkerLine.setAttribute("visibility", "hidden");
            this.peakDot.setAttribute("visibility", "hidden");
            this.badgeEl.textContent = "Indisponível neste patch";
            this.modChipEl.textContent = "";
            return true;
        }

        const resp = computeLpf24Response(cutoffHz, resonance, AMY_SAMPLE_RATE_HZ);
        const baseY = this.height - this.padBottom;
        const pts = resp.points.map(p => `${this.xOf(p.freq).toFixed(1)},${this.yOf(p.db).toFixed(1)}`);
        const d = `M${pts.join(" L")}`;
        this.curvePath.setAttribute("d", d);
        this.fillPath.setAttribute("d", `${d} L${this.xOf(this.maxHz).toFixed(1)},${baseY} L${this.xOf(this.minHz).toFixed(1)},${baseY} Z`);

        const cx = this.xOf(resp.effectiveCutoffHz).toFixed(1);
        this.cutoffLine.setAttribute("x1", cx);
        this.cutoffLine.setAttribute("x2", cx);
        this.cutoffLine.setAttribute("visibility", "visible");

        if (Math.abs(envAmt) >= 0.05) {
            const peakEnvHz = clamp(cutoffHz * Math.pow(2, envAmt), 20, 18000);
            const ex = this.xOf(peakEnvHz).toFixed(1);
            this.envMarkerLine.setAttribute("x1", ex);
            this.envMarkerLine.setAttribute("x2", ex);
            this.envMarkerLine.setAttribute("visibility", "visible");
        } else {
            this.envMarkerLine.setAttribute("visibility", "hidden");
        }

        if (resp.peakDb > 0.6) {
            this.peakDot.setAttribute("cx", this.xOf(resp.peakFreqHz).toFixed(1));
            this.peakDot.setAttribute("cy", this.yOf(resp.peakDb).toFixed(1));
            this.peakDot.setAttribute("visibility", "visible");
        } else {
            this.peakDot.setAttribute("visibility", "hidden");
        }

        const fcText = cutoffHz >= 1000 ? `${(cutoffHz / 1000).toFixed(2).replace(".", ",")} kHz` : `${Math.round(cutoffHz)} Hz`;
        this.badgeEl.textContent = `${fcText} · Q ${resp.effectiveQ.toFixed(2).replace(".", ",")}`;

        const mods = [];
        if (Math.abs(envAmt) >= 0.05) mods.push(`EG ${envAmt > 0 ? "+" : ""}${envAmt.toFixed(1)} oct`);
        if (keytrack > 0) mods.push(`KT ${Math.round(keytrack)}%`);
        if (lfoToCutoff) mods.push("LFO");
        if (modWheelToCutoff) mods.push("CC1");
        this.modChipEl.textContent = mods.join(" · ");
        return true;
    }
}

// ---------------------------------------------------------------------------
// AdsrEnvelopeView — AMY ENVELOPE_NORMAL curve with draggable control handles
// ---------------------------------------------------------------------------
export class AdsrEnvelopeView {
    constructor({onEdit, onFlush}) {
        this.onEdit = onEdit;
        this.onFlush = onFlush;
        this.width = 340;
        this.height = 148;
        this.padX = 16;
        this.padTop = 18;
        this.padBottom = 26;
        this.lastKey = "";
        this.current = {attackMs: 10, decayMs: 200, sustainPct: 50, releaseMs: 200};
        this.accepting = false;
        this.dragging = null;

        this.el = document.createElement("div");
        this.el.className = "p4v-panel p4v-adsr";

        const head = document.createElement("div");
        head.className = "p4v-head";
        const title = document.createElement("span");
        title.textContent = "CURVA ADSR (ENVELOPE_NORMAL)";
        this.badgeEl = document.createElement("span");
        this.badgeEl.className = "p4v-badge";
        this.badgeEl.textContent = "—";
        head.append(title, this.badgeEl);

        this.svg = svgEl("svg", {
            viewBox: `0 0 ${this.width} ${this.height}`,
            class: "p4v-svg p4v-adsr-svg",
            role: "img",
            "aria-label": "Curva de envelope ADSR interativa"
        });

        const defs = svgEl("defs");
        const grad = svgEl("linearGradient", {id: "p4vAdsrFill", x1: "0", y1: "0", x2: "0", y2: "1"});
        grad.append(
            svgEl("stop", {offset: "0%", "stop-color": "#e86f1c", "stop-opacity": "0.32"}),
            svgEl("stop", {offset: "100%", "stop-color": "#e86f1c", "stop-opacity": "0.02"})
        );
        defs.append(grad);
        this.svg.append(defs);

        this.sustainZone = svgEl("rect", {class: "p4v-sustain-zone"});
        this.fillPath = svgEl("path", {fill: "url(#p4vAdsrFill)"});
        this.curvePath = svgEl("path", {class: "p4v-curve"});
        this.sustainLbl = svgEl("text", {class: "p4v-stage-lbl", "text-anchor": "middle"});
        this.sustainLbl.textContent = "S (nível)";
        this.segLabels = {
            a: svgEl("text", {class: "p4v-stage-lbl", y: this.height - 8, "text-anchor": "middle"}),
            d: svgEl("text", {class: "p4v-stage-lbl", y: this.height - 8, "text-anchor": "middle"}),
            s: svgEl("text", {class: "p4v-stage-lbl", y: this.height - 8, "text-anchor": "middle"}),
            r: svgEl("text", {class: "p4v-stage-lbl", y: this.height - 8, "text-anchor": "middle"})
        };
        this.segLabels.a.textContent = "A";
        this.segLabels.d.textContent = "D";
        this.segLabels.s.textContent = "SUSTAIN";
        this.segLabels.r.textContent = "R";

        this.handles = {
            attack: this.makeHandle("attack", "Ajustar Attack"),
            sustain: this.makeHandle("sustain", "Ajustar Decay e Sustain"),
            release: this.makeHandle("release", "Ajustar Release")
        };

        this.svg.append(
            this.sustainZone,
            this.fillPath,
            this.curvePath,
            this.segLabels.a, this.segLabels.d, this.segLabels.s, this.segLabels.r,
            this.handles.attack, this.handles.sustain, this.handles.release
        );

        const caption = document.createElement("div");
        caption.className = "p4v-caption";
        caption.textContent = "Curva exponencial real do AMY (EXP -4,328) · escala temporal comprimida · Sustain é nível (duração ilustrativa)";

        this.el.append(head, this.svg, caption);
    }

    makeHandle(kind, label) {
        const c = svgEl("circle", {class: "p4v-handle", r: 6, "aria-label": label, "data-handle": kind});
        c.addEventListener("pointerdown", e => {
            if (!this.accepting || e.button !== 0) return;
            e.preventDefault();
            this.dragging = {
                kind,
                startX: e.clientX,
                startY: e.clientY,
                startValues: {...this.current}
            };
            c.setPointerCapture(e.pointerId);
            c.classList.add("is-dragging");
        });
        c.addEventListener("pointermove", e => {
            if (!this.dragging || this.dragging.kind !== kind) return;
            const rect = this.svg.getBoundingClientRect();
            const scaleX = this.width / Math.max(1, rect.width);
            const scaleY = this.height / Math.max(1, rect.height);
            const dx = (e.clientX - this.dragging.startX) * scaleX;
            const dy = (this.dragging.startY - e.clientY) * scaleY;
            const factor = e.shiftKey ? 0.25 : 1.0;

            if (kind === "attack") {
                const next = Math.round(clamp(this.dragging.startValues.attackMs * Math.pow(1.03, dx * factor), 1, 8000));
                this.onEdit(2, next, {immediate: false});
            } else if (kind === "sustain") {
                const nextDecay = Math.round(clamp(this.dragging.startValues.decayMs * Math.pow(1.03, dx * factor), 1, 30000));
                const nextSus = clamp(this.dragging.startValues.sustainPct + (dy / 1.0) * factor, 0, 100);
                this.onEdit(17, nextDecay, {immediate: false});
                this.onEdit(18, Number(nextSus.toFixed(1)), {immediate: false});
            } else if (kind === "release") {
                const next = Math.round(clamp(this.dragging.startValues.releaseMs * Math.pow(1.03, dx * factor), 1, 8000));
                this.onEdit(3, next, {immediate: false});
            }
        });
        const end = () => {
            if (!this.dragging || this.dragging.kind !== kind) return;
            this.dragging = null;
            c.classList.remove("is-dragging");
            this.onFlush();
        };
        c.addEventListener("pointerup", end);
        c.addEventListener("pointercancel", end);
        c.addEventListener("lostpointercapture", end);
        return c;
    }

    update({attackMs, decayMs, sustainPct, releaseMs, available = true, accepting = false}) {
        this.accepting = Boolean(accepting && available);
        const key = available
            ? `${Math.round(attackMs)}|${Math.round(decayMs)}|${Math.round(sustainPct * 10)}|${Math.round(releaseMs)}|${Number(this.accepting)}`
            : "unavail";
        if (key === this.lastKey) return false;
        this.lastKey = key;

        if (!available) {
            this.curvePath.setAttribute("d", "");
            this.fillPath.setAttribute("d", "");
            this.sustainZone.setAttribute("visibility", "hidden");
            this.badgeEl.textContent = "Indisponível neste patch";
            Object.values(this.handles).forEach(h => h.setAttribute("visibility", "hidden"));
            return true;
        }

        this.current = {attackMs, decayMs, sustainPct, releaseMs};
        const g = computeAdsrCurvePoints(this.current, {
            width: this.width, height: this.height, padX: this.padX, padTop: this.padTop, padBottom: this.padBottom
        });
        this.curvePath.setAttribute("d", g.pathD);
        this.fillPath.setAttribute("d", g.fillD);
        this.sustainZone.setAttribute("visibility", "visible");
        this.sustainZone.setAttribute("x", g.sustainSpan.x0.toFixed(1));
        this.sustainZone.setAttribute("y", this.padTop);
        this.sustainZone.setAttribute("width", Math.max(0, g.sustainSpan.x1 - g.sustainSpan.x0).toFixed(1));
        this.sustainZone.setAttribute("height", (g.baseY - this.padTop).toFixed(1));

        this.segLabels.a.setAttribute("x", ((g.segments.x0 + g.segments.xA) / 2).toFixed(1));
        this.segLabels.d.setAttribute("x", ((g.segments.xA + g.segments.xD) / 2).toFixed(1));
        this.segLabels.s.setAttribute("x", ((g.segments.xD + g.segments.xS) / 2).toFixed(1));
        this.segLabels.r.setAttribute("x", ((g.segments.xS + g.segments.xR) / 2).toFixed(1));

        for (const [k, pt] of Object.entries(g.handles)) {
            this.handles[k].setAttribute("cx", pt.x.toFixed(1));
            this.handles[k].setAttribute("cy", pt.y.toFixed(1));
            this.handles[k].setAttribute("visibility", "visible");
            this.handles[k].classList.toggle("is-disabled", !this.accepting);
        }

        const fmtMs = v => v >= 1000 ? `${(v / 1000).toFixed(1)}s` : `${Math.round(v)}ms`;
        this.badgeEl.textContent = `A ${fmtMs(attackMs)} · D ${fmtMs(decayMs)} · S ${Math.round(sustainPct)}% · R ${fmtMs(releaseMs)}`;
        return true;
    }
}

// ---------------------------------------------------------------------------
// LfoWaveView — Static waveform shape preview (honest phase note)
// ---------------------------------------------------------------------------
export class LfoWaveView {
    constructor() {
        this.width = 210;
        this.height = 60;
        this.lastKey = "";

        this.el = document.createElement("div");
        this.el.className = "p4v-panel p4v-lfo";

        const head = document.createElement("div");
        head.className = "p4v-head";
        const t = document.createElement("span");
        t.textContent = "FORMA DE ONDA";
        this.badgeEl = document.createElement("span");
        this.badgeEl.className = "p4v-badge";
        this.badgeEl.textContent = "—";
        head.append(t, this.badgeEl);

        this.svg = svgEl("svg", {
            viewBox: `0 0 ${this.width} ${this.height}`,
            class: "p4v-svg p4v-lfo-svg",
            role: "img",
            "aria-label": "Forma de onda estática do LFO"
        });
        this.zeroLine = svgEl("line", {class: "p4v-grid-zero", x1: 6, y1: this.height / 2, x2: this.width - 6, y2: this.height / 2});
        this.wavePath = svgEl("path", {class: "p4v-curve"});
        this.svg.append(this.zeroLine, this.wavePath);

        const caption = document.createElement("div");
        caption.className = "p4v-caption";
        caption.textContent = "Estático · fase real do LFO não exposta pelo runtime";

        this.el.append(head, this.svg, caption);
    }

    update({waveIndex, waveLabel, depthPct, rateHz, available = true}) {
        const key = available ? `${Math.round(waveIndex)}|${Math.round(depthPct)}|${rateHz.toFixed(2)}` : "unavail";
        if (key === this.lastKey) return false;
        this.lastKey = key;

        if (!available) {
            this.wavePath.setAttribute("d", "");
            this.badgeEl.textContent = "N/D";
            return true;
        }
        const geom = computeLfoWavePoints(waveIndex, depthPct, rateHz, {width: this.width, height: this.height});
        this.wavePath.setAttribute("d", geom.pathD);
        this.wavePath.classList.toggle("is-ghost", geom.isZeroDepth);
        this.badgeEl.textContent = `${waveLabel} · ${formatCompactValue({type: "float", unit: "Hz", step: 0}, rateHz)} · ${Math.round(depthPct)}%`;
        return true;
    }
}
