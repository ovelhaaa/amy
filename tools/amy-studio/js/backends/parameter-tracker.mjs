// Tracks parameter request lifecycle explicitly per ID so stale ACKs from
// earlier in-flight requests can never confirm, overwrite, or reject a newer
// user intent waiting in the coalescer or sent later.
//
// Five distinct states are kept separate:
//   1. latestIntent: most recent edit/clear intent from the user
//   2. queued:       intent waiting inside ControlCoalescer (no seq yet)
//   3. inFlight:     command dispatched to Engine with (seq, epoch, intentId)
//   4. applied:      sourced strictly from engine.parameterSnapshot (outside this class)
//   5. lastAck:      most recent ACK received for an in-flight command

export class ParameterRequestTracker {
    constructor() {
        this.entries = new Map();
        this.nextIntentId = 1;
        this.resetRequest = null;
    }

    get map() {
        return this.entries;
    }

    get(id) {
        return this.entries.get(Number(id)) ?? null;
    }

    toView(entry) {
        const hasQueued = Boolean(entry.queued);
        const hasInFlight = Boolean(entry.inFlight);
        let status = "";
        let error = null;

        if (hasQueued) {
            status = "Aguardando envio";
        } else if (hasInFlight) {
            status = "Aguardando confirmação";
        } else if (entry.lastAck) {
            status = entry.lastAck.status;
            error = entry.lastAck.ok ? null : String(entry.lastAck.error ?? entry.lastAck.status);
        }

        entry.requested = entry.latestIntent ? entry.latestIntent.value : null;
        entry.seq = entry.inFlight?.seq ?? undefined;
        entry.pending = hasQueued || hasInFlight;
        entry.status = status;
        entry.error = error;
        return entry;
    }

    ensure(id) {
        const numericId = Number(id);
        let entry = this.entries.get(numericId);
        if (!entry) {
            entry = {
                latestIntent: null,
                queued: null,
                inFlight: null,
                lastAck: null,
                coalescedCount: 0,
                requested: null,
                seq: undefined,
                pending: false,
                status: "",
                error: null
            };
            this.entries.set(numericId, entry);
        }
        return entry;
    }

    queueEdit(id, value, at = Date.now()) {
        const entry = this.ensure(id);
        const intentId = this.nextIntentId++;
        const numericValue = Number(value);
        entry.latestIntent = {kind: "edit", value: numericValue, intentId, at};
        entry.queued = {kind: "edit", value: numericValue, intentId};
        // Intentionally preserve entry.inFlight untouched — the queued intent
        // NEVER inherits the sequence number of an earlier in-flight command.
        return this.toView(entry);
    }

    markCoalesced(id) {
        const entry = this.entries.get(Number(id));
        if (entry) entry.coalescedCount = (entry.coalescedCount ?? 0) + 1;
    }

    markDispatched(id, kind, value, seq, epoch = undefined, at = Date.now()) {
        const entry = this.ensure(id);
        let intentId;
        if (entry.queued && entry.queued.kind === kind && entry.queued.value === value) {
            intentId = entry.queued.intentId;
            entry.queued = null;
        } else {
            intentId = this.nextIntentId++;
            entry.latestIntent = {kind, value, intentId, at};
            entry.queued = null;
        }

        if (!seq) {
            entry.inFlight = null;
            entry.lastAck = {
                seq: undefined,
                epoch,
                intentId,
                ok: false,
                status: "Comando recusado pelo transporte",
                error: "Comando recusado pelo transporte"
            };
        } else {
            entry.inFlight = {kind, value, seq, epoch, intentId};
        }
        return this.toView(entry);
    }

    markUnknown(id, value) {
        const entry = this.ensure(id);
        const intentId = this.nextIntentId++;
        entry.latestIntent = {kind: "edit", value, intentId, at: Date.now()};
        entry.queued = null;
        entry.inFlight = null;
        entry.lastAck = {
            seq: undefined,
            epoch: undefined,
            intentId,
            ok: false,
            status: "ID de parâmetro desconhecido",
            error: "ID desconhecido"
        };
        return this.toView(entry);
    }

    invalidateQueued(id, reason = "Substituído") {
        const entry = this.entries.get(Number(id));
        if (!entry || !entry.queued) return null;
        const invalidatedIntent = entry.queued;
        entry.queued = null;
        if (!entry.inFlight && entry.latestIntent?.intentId === invalidatedIntent.intentId) {
            if (reason === "Geração invalidada") {
                this.entries.delete(Number(id));
                return null;
            }
            entry.lastAck = {
                seq: undefined,
                epoch: undefined,
                intentId: invalidatedIntent.intentId,
                ok: false,
                status: reason,
                error: null
            };
        }
        return this.toView(entry);
    }

    beginBulkReset(seq, epoch = undefined) {
        if (!seq) {
            this.resetRequest = null;
            return null;
        }
        // Any intent allocated strictly AFTER this watermark must survive clearAll ACK.
        this.resetRequest = {seq, epoch, intentWatermark: this.nextIntentId - 1};
        return this.resetRequest;
    }

    handleResult(result, currentEpoch, patchParamIds) {
        const {seq, epoch, status} = result ?? {};
        const outcome = {bulkStatus: null, changedIds: []};

        // Reject ACKs from older transport generations explicitly.
        if (epoch !== undefined && currentEpoch !== undefined && epoch !== currentEpoch) {
            return outcome;
        }

        if (seq !== undefined && this.resetRequest && seq === this.resetRequest.seq) {
            const {intentWatermark} = this.resetRequest;
            this.resetRequest = null;
            if (!status) {
                for (const id of patchParamIds) {
                    const entry = this.entries.get(id);
                    if (!entry) continue;
                    // Never discard a newer queued or in-flight edit made after clearAll.
                    if (!entry.queued && !entry.inFlight && (entry.latestIntent?.intentId ?? 0) <= intentWatermark) {
                        this.entries.delete(id);
                        outcome.changedIds.push(id);
                    }
                }
            }
            outcome.bulkStatus = status || "Overrides do patch restaurados";
        }

        if (seq !== undefined) {
            for (const [id, entry] of this.entries) {
                // Only match the currently tracked in-flight request sequence.
                // Older superseded sequences are ignored and cannot alter newer state.
                if (entry.inFlight?.seq !== seq) continue;
                const matched = entry.inFlight;
                entry.inFlight = null;
                entry.lastAck = {
                    seq,
                    epoch,
                    intentId: matched.intentId,
                    ok: !status,
                    status: status || "Confirmado pelo runtime",
                    error: status ? String(status) : null
                };
                // If entry.queued exists or latestIntent moved ahead, toView() keeps
                // status = "Aguardando envio" and error = null so the stale ACK cannot
                // falsely confirm or reject the newer user intent.
                this.toView(entry);
                outcome.changedIds.push(id);
            }
        }
        return outcome;
    }

    clearAll() {
        this.entries.clear();
        this.resetRequest = null;
    }
}
