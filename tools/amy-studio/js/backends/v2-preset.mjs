// P4my 160-byte V2 preset inspector & envelope helper.
// Mirrors smk-p4/components/amy_runtime/user_presets_v2.h without changing the binary format.

export const V2_RECORD_BYTES = 160;
export const V2_MAGIC = 0x31314553; // "SE11" little-endian
export const V2_VERSION = 2;
export const V2_ENVELOPE_FORMAT = "p4my-v2-snapshot";
export const V2_MAX_FILE_BYTES = 65536;

export const V2_LIMITATIONS = Object.freeze([
    "Formato V2 de 160 bytes: armazena apenas overrides do patch (IDs 0–57) e 3 macros legadas.",
    "Modo denso (>25 overrides) quantiza tempos de envelope OP em 1/16 ms e demais escalares em 0,01; ratios, depth e LFO rate mantêm float IEEE-754.",
    "Parâmetros de delay da sessão (IDs 64–66), chorus, reverb e EQ ficam fora do registro V2.",
    "Macros de performance estendidas (V3) e rotas customizadas (V4) têm contratos separados.",
    "A restauração exige o mesmo patch factory materializado, mesma família e mesma identidade ROM."
]);

export class IncompatibilityError extends Error {
    constructor(message, code = "INCOMPATIBLE_PRESET") {
        super(message);
        this.name = "IncompatibilityError";
        this.code = code;
    }
}

export function crc32(bytes) {
    let crc = 0xffffffff;
    for (let i = 0; i < bytes.length; i++) {
        crc ^= bytes[i];
        for (let bit = 0; bit < 8; bit++) {
            crc = (crc >>> 1) ^ (0xedb88320 & -(crc & 1));
        }
    }
    return (~crc) >>> 0;
}

function popcount32(v) {
    let x = v >>> 0;
    let c = 0;
    while (x) {
        x &= x - 1;
        c++;
    }
    return c;
}

function readAscii(bytes, start, maxLen) {
    let end = start;
    while (end < start + maxLen && bytes[end] !== 0) end++;
    let out = "";
    for (let i = start; i < end; i++) {
        const ch = bytes[i];
        out += ch >= 32 && ch <= 126 ? String.fromCharCode(ch) : "";
    }
    return out;
}

export function parseV2Header(input) {
    const bytes = input instanceof Uint8Array ? input : new Uint8Array(input);
    if (bytes.byteLength !== V2_RECORD_BYTES) {
        throw new IncompatibilityError(`Tamanho inválido para V2: ${bytes.byteLength} bytes (esperado ${V2_RECORD_BYTES}).`, "V2_SIZE");
    }
    const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    const magic = view.getUint32(0, true);
    const version = view.getUint32(4, true);
    if (magic !== V2_MAGIC || version !== V2_VERSION) {
        throw new IncompatibilityError("Cabeçalho não corresponde a um registro P4my V2 (SE11 v2).", "V2_MAGIC");
    }
    const sequence = view.getUint32(8, true);
    const patchId = bytes[12] | (bytes[13] << 8);
    const mode = bytes[15];
    const family = bytes[16];
    const maskLo = view.getUint32(20, true);
    const maskHi = (bytes[17] | (bytes[18] << 8) | (bytes[19] << 16) | (bytes[14] << 24)) >>> 0;
    const overrideCount = popcount32(maskLo) + popcount32(maskHi);
    const maskHex = `0x${maskHi.toString(16).padStart(8, "0")}${maskLo.toString(16).padStart(8, "0")}`;
    const name = readAscii(bytes, 24, 25);
    const macros = [bytes[49], bytes[50], bytes[51]];
    const romCompatibility = view.getUint32(152, true);
    const storedCrc = view.getUint32(156, true);
    const computedCrc = crc32(bytes.subarray(0, 156));
    const crcValid = storedCrc === computedCrc;
    const modeLabel = mode === 0 ? "sparse-float (<=20)" : mode === 1 ? "packed-float (21–25)" : mode === 2 ? "dense-quantized (>25)" : "unknown";
    return {
        bytes: bytes.slice(),
        magic,
        version,
        sequence,
        patchId,
        family,
        familyName: family === 0 ? "FM" : family === 1 ? "Juno" : "Unknown",
        mode,
        modeLabel,
        quantized: mode === 2,
        maskLo,
        maskHi,
        maskHex,
        overrideCount,
        name,
        macros,
        romCompatibility,
        romHex: romCompatibility.toString(16).padStart(8, "0"),
        crc32: storedCrc,
        computedCrc,
        crcValid
    };
}

export function validateV2Compatibility(header, {patchId, family, romCompatibility} = {}) {
    const errors = [];
    if (!header.crcValid) errors.push("CRC32 inválido.");
    if (header.family > 1) errors.push(`Família inválida: ${header.family}.`);
    if (header.mode > 2) errors.push(`Modo de codificação inválido: ${header.mode}.`);
    if (romCompatibility !== undefined && header.romCompatibility !== romCompatibility) {
        errors.push(`Identidade ROM divergente (arquivo 0x${header.romHex}, runtime 0x${romCompatibility.toString(16).padStart(8, "0")}).`);
    }
    if (patchId !== undefined && header.patchId !== patchId) {
        errors.push(`Patch factory divergente (arquivo #${header.patchId}, carregado #${patchId}). Carregue o patch #${header.patchId} antes de restaurar.`);
    }
    if (family !== undefined && header.family !== family) {
        errors.push(`Família divergente (arquivo ${header.familyName}, carregada ${family === 0 ? "FM" : "Juno"}).`);
    }
    return {ok: errors.length === 0, errors};
}

function bytesToBase64(bytes) {
    let bin = "";
    for (let i = 0; i < bytes.length; i++) bin += String.fromCharCode(bytes[i]);
    return btoa(bin);
}

function base64ToBytes(text) {
    const bin = atob(text);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
}

export function packV2Envelope(recordBytes, {patchName = "", romSha256 = "", revision = ""} = {}) {
    const header = parseV2Header(recordBytes);
    if (!header.crcValid) throw new IncompatibilityError("Não é possível empacotar V2 com CRC inválido.", "V2_CRC");
    return {
        format: V2_ENVELOPE_FORMAT,
        version: 1,
        v2Bytes: V2_RECORD_BYTES,
        patchId: header.patchId,
        patchName,
        family: header.family,
        familyName: header.familyName,
        mode: header.mode,
        overrideCount: header.overrideCount,
        romCompatibility: header.romCompatibility,
        romSha256,
        revision,
        crc32: header.crc32,
        recordBase64: bytesToBase64(header.bytes),
        limitations: [...V2_LIMITATIONS]
    };
}

export function isLegacyS3p(bytes) {
    return bytes.byteLength >= 3 && bytes[0] === 0x53 && bytes[1] === 0x33 && bytes[2] === 0x50; // "S3P"
}

export function unpackV2Input(input, filename = "") {
    const bytes = input instanceof Uint8Array ? input : new Uint8Array(input);
    if (bytes.byteLength === 0 || bytes.byteLength > V2_MAX_FILE_BYTES) {
        throw new IncompatibilityError("Tamanho de arquivo inválido para snapshot P4my V2.", "V2_SIZE");
    }
    if (/\.s3p$/i.test(filename) || isLegacyS3p(bytes)) {
        throw new IncompatibilityError(
            "Arquivo legado .s3p do AMY Studio não pode ser traduzido silenciosamente para P4my V2. Use o modo AMY Studio Legacy para abrir este arquivo.",
            "LEGACY_S3P"
        );
    }
    if (bytes.byteLength === V2_RECORD_BYTES && bytes[0] === 0x53 && bytes[1] === 0x45 && bytes[2] === 0x31 && bytes[3] === 0x31) {
        return {source: "binary", header: parseV2Header(bytes), metadata: null};
    }
    const text = new TextDecoder().decode(bytes).trim();
    if (text.startsWith("{")) {
        let parsed;
        try {
            parsed = JSON.parse(text);
        } catch {
            throw new IncompatibilityError("JSON malformado ao importar snapshot V2.", "INVALID_JSON");
        }
        if (parsed?.format === "amy-studio" || Object.hasOwn(parsed || {}, "wireCommand") || Object.hasOwn(parsed || {}, "basePatch")) {
            throw new IncompatibilityError(
                "Preset legado do AMY Studio (JSON/wire) não é compatível com o formato P4my V2 e não é convertido silenciosamente. Use o modo AMY Studio Legacy.",
                "LEGACY_JSON"
            );
        }
        if (parsed?.format !== V2_ENVELOPE_FORMAT || parsed?.version !== 1 || typeof parsed.recordBase64 !== "string") {
            throw new IncompatibilityError("JSON não reconhecido como snapshot P4my V2 (formato esperado: p4my-v2-snapshot v1).", "UNKNOWN_JSON");
        }
        let raw;
        try {
            raw = base64ToBytes(parsed.recordBase64);
        } catch {
            throw new IncompatibilityError("Campo recordBase64 inválido no snapshot V2.", "V2_BASE64");
        }
        const header = parseV2Header(raw);
        if (parsed.romCompatibility !== undefined && parsed.romCompatibility !== header.romCompatibility) {
            throw new IncompatibilityError("Identidade ROM do envelope diverge dos 160 bytes V2.", "V2_ROM_MISMATCH");
        }
        if (parsed.crc32 !== undefined && parsed.crc32 !== header.crc32) {
            throw new IncompatibilityError("CRC32 do envelope diverge dos 160 bytes V2.", "V2_CRC_MISMATCH");
        }
        return {source: "json-envelope", header, metadata: parsed};
    }
    throw new IncompatibilityError("Formato de arquivo não suportado. Use .p4v2 (160 bytes) ou .p4v2.json.", "UNKNOWN_FORMAT");
}
