const policyLabels = {
    block: "Fronteira de bloco", envelope: "Atualiza o envelope, depende da fase da nota",
    note: "Afeta a resposta à velocidade da nota", topology: "Reconfigura o roteamento FM",
    delay: "Atualiza o delay, aplicado em amostras inteiras"
};

export class ParameterInspector {
    constructor(root, engine, format) {
        this.root = root;
        this.engine = engine;
        this.format = format;
        this.requests = new Map();
        this.controls = Object.fromEntries([...root.querySelectorAll("[data-control]")]
            .map(node => [node.dataset.control, node]));
    }

    build(contract) {
        this.contract = contract;
        const {family, group, parameter, restore, clear, exportJson} = this.controls;
        group.append(...[...new Set(contract.descriptors.map(p => p.group))].sort().map(name => new Option(name, name)));
        family.onchange = group.onchange = () => this.filter();
        parameter.onchange = () => this.select();
        restore.onclick = () => this.request("clear", "Original");
        clear.onclick = () => {
            this.resetRequest = this.engine.command("clearAll");
            this.controls.status.textContent = this.resetRequest ? "Restauração pendente" : "Restauração recusada";
        };
        exportJson.onclick = () => this.export();
        this.filter();
    }

    filter() {
        const {family, group, parameter} = this.controls;
        const last = parameter.value;
        const descriptors = this.contract.descriptors.filter(p =>
            (!family.value || p.family === family.value) && (!group.value || p.group === group.value));
        parameter.replaceChildren(...descriptors.map(p => new Option(p.label, p.numericId)));
        if (descriptors.some(p => String(p.numericId) === last)) parameter.value = last;
        this.select();
    }

    select() {
        const {parameter, editor, description} = this.controls;
        this.selection = this.contract.descriptors.findIndex(p => String(p.numericId) === parameter.value);
        const p = this.contract.descriptors[this.selection];
        editor.replaceChildren();
        this.input = this.exactInput = null;
        this.lastOptions = null;
        description.textContent = p ? [
            p.id, p.description, policyLabels[p.policy],
            p.type === "float" ? `${p.min}–${p.max} ${p.unit}`.trim() : null,
            p.default !== null ? `Padrão ${this.format(p.default)}` : null
        ].filter(Boolean).join(" · ") : "Nenhum parâmetro neste filtro";
        if (p) {
            const input = this.input = document.createElement(p.type === "enum" ? "select" : "input");
            input.setAttribute("aria-label", p.label);
            if (p.type === "boolean") input.type = "checkbox";
            if (p.type === "float") {
                input.type = p.curve === "logarithmic" ? "range" : "number";
                if (input.type === "range") {
                    input.min = 0;
                    input.max = 1;
                    input.step = "0.001";
                    const exactInput = this.exactInput = document.createElement("input");
                    exactInput.type = "number";
                    exactInput.min = p.min;
                    exactInput.max = p.max;
                    exactInput.step = p.step || "any";
                    exactInput.setAttribute("aria-label", p.label + " (valor exato)");
                    exactInput.onchange = () => {
                        if (exactInput.value !== "") this.request("edit", exactInput.valueAsNumber);
                    };
                } else {
                    input.min = p.min;
                    input.max = p.max;
                    input.step = p.step || "any";
                }
            }
            const edit = () => {
                if (p.type === "boolean") this.request("edit", Number(input.checked));
                else if (input.value !== "") this.request("edit", input.type === "range" ?
                    p.min * (p.max / p.min) ** input.value : Number(input.value));
            };
            if (input.type === "range") input.oninput = edit;
            else input.onchange = edit;
            editor.append(input);
            if (this.exactInput) editor.append(this.exactInput);
        }
        this.draw();
    }

    request(type, requested) {
        const p = this.contract.descriptors[this.selection];
        const id = p.numericId;
        const seq = type === "clear" ? this.engine.command(type, id) : this.engine.command(type, id, requested);
        this.requests.set(id, {requested, seq, status: seq ? "Aguardando confirmação" : "Comando recusado pelo transporte"});
        this.draw();
    }

    result({seq, status}) {
        if (seq === this.resetRequest && seq !== undefined) {
            this.resetRequest = undefined;
            if (!status) {
                for (const p of this.contract.descriptors)
                    if (p.scope === "patch" && (this.requests.get(p.numericId)?.seq ?? 0) <= seq)
                        this.requests.delete(p.numericId);
            }
            this.controls.status.textContent = status || "Overrides do patch restaurados";
        }
        for (const request of this.requests.values()) {
            if (seq !== undefined && request.seq === seq) {
                request.seq = undefined;
                request.status = status || "Confirmado pelo runtime";
            }
        }
        this.draw();
    }

    reset() {
        this.snapshot = null;
        this.revisions = null;
        this.requests.clear();
        this.resetRequest = undefined;
        this.controls.status.textContent = "";
        this.draw();
    }

    update(state) {
        if (state.parameters) this.snapshot = state.parameters;
        const {patch, generation, patchRevision, editRevision, fxRevision} = state;
        this.revisions = {patch, generation, patchRevision, editRevision, fxRevision};
    }

    draw() {
        if (!this.contract) return;
        const {availability, readback, restore, clear} = this.controls;
        const p = this.contract.descriptors[this.selection];
        const value = this.snapshot?.[this.selection];
        const request = this.requests.get(p?.numericId);
        const enabled = p?.writable && value && this.engine.accepting;
        if (this.input) {
            const input = this.input;
            input.disabled = !enabled;
            if (this.exactInput) this.exactInput.disabled = !enabled;
            const options = value?.options ?? p.options;
            if (p.type === "enum" && options !== this.lastOptions) {
                const labels = p.optionLabels.split("|");
                const items = [];
                for (let n = p.min; n <= p.max; n++) {
                    if ((options >>> (n - p.min)) & 1) items.push(new Option(labels[n - p.min] || n, n));
                }
                input.replaceChildren(...items);
                this.lastOptions = options;
            }
            if (!request?.seq && document.activeElement !== input) {
                if (p.type === "boolean") input.checked = Boolean(value?.applied);
                else if (input.type === "range") input.value = value ?
                    Math.log(Math.max(p.min, value.applied) / p.min) / Math.log(p.max / p.min) : 0;
                else input.value = value?.applied ?? "";
            }
            if (this.exactInput && document.activeElement !== this.exactInput && !request?.seq)
                this.exactInput.value = value?.applied ?? "";
        }
        restore.disabled = !enabled || (!value.overridden && !request?.seq);
        clear.disabled = !this.engine.accepting || !this.snapshot?.some((value, i) =>
            value?.overridden && this.contract.descriptors[i].scope === "patch");
        availability.textContent = p ? (this.snapshot ? (value ? "Disponível" : "Indisponível neste patch") : "Aguardando runtime") : "";
        const requested = typeof request?.requested === "string" ? request.requested : this.format(request?.requested);
        const originalLabel = p?.scope === "session" ? "Padrão da sessão" : "Original";
        readback.textContent = p ? [
            `${originalLabel} ${this.format(value?.original)}`, `Solicitado ${requested}`,
            `Aplicado ${this.format(value?.applied)}`, value?.overridden ? "Override ativo" : null,
            request?.status
        ].filter(Boolean).join(" · ") : "";
    }

    export() {
        const data = {
            version: this.contract.version, ...this.revisions, transportEpoch: this.engine.epoch,
            parameters: this.contract.descriptors.map((descriptor, i) => {
                const request = this.requests.get(descriptor.numericId);
                return {descriptor, available: this.snapshot ? Boolean(this.snapshot[i]) : null,
                    state: this.snapshot?.[i] ?? null, requested: request?.requested ?? null,
                    result: request?.status ?? null};
            })
        };
        const url = URL.createObjectURL(new Blob([JSON.stringify(data, null, 2)], {type: "application/json"}));
        const link = Object.assign(document.createElement("a"), {href: url, download: "p4my-parameters.json"});
        link.click();
        setTimeout(() => URL.revokeObjectURL(url), 1000);
    }
}
