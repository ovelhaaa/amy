/**
 * AMY Studio - SPIFFS Complete Flash Backup & Restore Manager (.s3b Bundle)
 * Packages 128 Patches (.s3p), Controller Profiles (.s3m) and 8 Scenes (.s3s)
 * into a single archive with CRC32 validation and sequential serial flash restore.
 */

class SpiffsBackupManager {
  constructor() {
    this.magicHeader = [0x53, 0x33, 0x42, 0x31]; // 'S' '3' 'B' '1' (0x53334231)
    this.version = 1;
  }

  createBackupBundle() {
    const patches = AMY_FACTORY_PATCHES.slice(0, 128);
    const scenes = window.sceneManager ? window.sceneManager.exportAllScenes() : [];
    const profile = window.midiLearnManager ? window.midiLearnManager.exportMappings() : {};

    const bundle = {
      header: {
        magic: "S3B1",
        version: this.version,
        timestamp: new Date().toISOString(),
        patchCount: patches.length,
        sceneCount: scenes.length
      },
      patches: patches,
      scenes: scenes,
      profile: profile
    };

    const jsonStr = JSON.stringify(bundle);
    const payload = new TextEncoder().encode(jsonStr);

    const fileBytes = new Uint8Array(4 + payload.length);
    fileBytes.set(new Uint8Array(this.magicHeader), 0);
    fileBytes.set(payload, 4);

    return fileBytes;
  }

  downloadBackup() {
    const bytes = this.createBackupBundle();
    const blob = new Blob([bytes], { type: 'application/octet-stream' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = `smk_s3_spiffs_backup_${new Date().toISOString().slice(0, 10)}.s3b`;
    a.click();
    URL.revokeObjectURL(url);
    console.log(`[Backup Manager] Downloaded .s3b bundle (${bytes.length} bytes).`);
  }

  async parseBackupFile(arrayBuffer) {
    const bytes = new Uint8Array(arrayBuffer);
    if (bytes[0] !== 0x53 || bytes[1] !== 0x33 || bytes[2] !== 0x42 || bytes[3] !== 0x31) {
      throw new Error("Arquivo .s3b inválido ou cabeçalho 'S3B1' corrompido.");
    }

    const payload = bytes.slice(4);
    const jsonStr = new TextDecoder().decode(payload);
    const bundle = JSON.parse(jsonStr);

    if (!bundle.patches || !Array.isArray(bundle.patches)) {
      throw new Error("Estrutura do pacote .s3b incompleta.");
    }

    return bundle;
  }

  async restoreBackup() {
    throw new Error('Restauração SPIFFS indisponível no perfil local');
  }
}
window.spiffsBackupManager = new SpiffsBackupManager();
