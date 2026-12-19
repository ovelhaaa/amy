// Separate metadata lookup for Juno factory patches (IDs 0..127).
// Derived from smk-p4/components/amy_runtime/factory_catalog.inc for browsing ergonomics.
// Runtime manifest patch IDs, names, and catalog remain completely unmodified.

export const EDITORIAL_METADATA_NOTICE = "Categorias espelhadas de factory_catalog.inc em tabela local separada (não altera IDs da ROM).";

export const JUNO_EDITORIAL_CATEGORIES = [
    "Brass",
    "Strings",
    "Pads",
    "Bass",
    "Leads",
    "Piano",
    "ElectricPiano",
    "Organ",
    "Plucks",
    "Percussion",
    "FX"
];

// Immutable ROM patch ID -> category from factory_catalog.inc
const JUNO_CATEGORY_BY_ID = Object.freeze({
    // JUNO A (0..63)
    0: "Brass", 1: "Brass", 2: "Brass", 3: "FX", 4: "Strings", 5: "Brass", 6: "Strings", 7: "Piano",
    8: "Organ", 9: "Organ", 10: "Organ", 11: "Organ", 12: "Plucks", 13: "Percussion", 14: "ElectricPiano", 15: "ElectricPiano",
    16: "Percussion", 17: "Percussion", 18: "Percussion", 19: "Brass", 20: "Brass", 21: "Strings", 22: "Plucks", 23: "Strings",
    24: "Bass", 25: "Brass", 26: "Brass", 27: "Plucks", 28: "Plucks", 29: "Plucks", 30: "FX", 31: "Bass",
    32: "Leads", 33: "Leads", 34: "Leads", 35: "FX", 36: "Bass", 37: "FX", 38: "FX", 39: "FX",
    40: "Piano", 41: "Plucks", 42: "Organ", 43: "Percussion", 44: "FX", 45: "Percussion", 46: "FX", 47: "Pads",
    48: "FX", 49: "Plucks", 50: "FX", 51: "FX", 52: "Plucks", 53: "Piano", 54: "FX", 55: "FX",
    56: "Percussion", 57: "FX", 58: "Percussion", 59: "FX", 60: "FX", 61: "FX", 62: "FX", 63: "FX",
    // JUNO B (64..127)
    64: "Strings", 65: "Strings", 66: "Percussion", 67: "Organ", 68: "Plucks", 69: "FX", 70: "Plucks", 71: "FX",
    72: "Percussion", 73: "Plucks", 74: "Pads", 75: "Plucks", 76: "Organ", 77: "FX", 78: "FX", 79: "FX",
    80: "Brass", 81: "FX", 82: "FX", 83: "FX", 84: "FX", 85: "FX", 86: "Plucks", 87: "Bass",
    88: "FX", 89: "Plucks", 90: "FX", 91: "FX", 92: "FX", 93: "FX", 94: "FX", 95: "Percussion",
    96: "Plucks", 97: "Organ", 98: "Bass", 99: "FX", 100: "Brass", 101: "FX", 102: "Percussion", 103: "FX",
    104: "Piano", 105: "FX", 106: "FX", 107: "Organ", 108: "Brass", 109: "FX", 110: "FX", 111: "Bass",
    112: "FX", 113: "FX", 114: "Brass", 115: "Strings", 116: "Percussion", 117: "FX", 118: "Percussion", 119: "Organ",
    120: "Strings", 121: "Brass", 122: "Strings", 123: "Strings", 124: "FX", 125: "FX", 126: "FX", 127: "Organ"
});

export function getJunoEditorialMeta(patchId) {
    const id = Number(patchId);
    if (!Number.isInteger(id) || id < 0 || id > 127) return null;
    return {
        bank: id < 64 ? "JUNO A" : "JUNO B",
        category: JUNO_CATEGORY_BY_ID[id] ?? null,
        source: "factory_catalog.inc"
    };
}
