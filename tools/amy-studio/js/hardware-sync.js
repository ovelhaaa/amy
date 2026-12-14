// Legacy transport is disabled until device identification, explicit slot,
// ACK and read-back exist. The local file envelope is not an NVS payload.
const MAX_PATCH_BYTES = 65536;
class ESP32HardwareSyncManager {
  constructor() {
    this.isConnected = false;
    this.telemetry = null;
    this.flashPatches = [];
  }
  async connectSerial() { return false; }
  async sendSerialCommand() { return false; }
  async uploadPatchToFlash() { return false; }
  sendWireIfConnected() { return false; }
  noteOn() { return false; }
  noteOff() { return false; }
  pitchBend() { return false; }
  controlChange() { return false; }

  packPatchToS3P(patch) {
    const snapshot = typeof module === 'undefined' ? validate(patch) : require('./synth-state').validate(patch);
    const payload = new TextEncoder().encode(JSON.stringify(snapshot));
    return Uint8Array.of(83,51,80,1,...payload);
  }
  unpackS3P(bytes) { return this.decodeFile(bytes,true); }
  decodeFile(bytes,binary) {
    if (!(bytes instanceof Uint8Array) || !bytes.length || bytes.length > MAX_PATCH_BYTES)
      throw new Error('Tamanho inválido');
    if (binary && (bytes[0] !== 83 || bytes[1] !== 51 || bytes[2] !== 80 || bytes[3] !== 1))
      throw new Error('Cabeçalho ou versão S3P inválida');
    const text = new TextDecoder('utf-8',{fatal:true}).decode(bytes.subarray(binary ? 4 : 0));
    const decode = typeof module === 'undefined' ? decodePatch : require('./synth-state').decodePatch;
    return decode(JSON.parse(text));
  }
}
window.esp32HardwareSync = new ESP32HardwareSyncManager();
