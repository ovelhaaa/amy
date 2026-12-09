#include "recording_sd.h"
#include "capture_reference.h"
#include "wave_export.h"

#include <cerrno>
#include <initializer_list>
#include <sys/stat.h>
#include "driver/sdmmc_host.h"
#include "esp_vfs_fat.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"

#ifndef CONFIG_FATFS_LFN_HEAP
#error "The reference capture profile needs FATFS_LFN_HEAP for /P4my/recordings"
#endif

namespace smk::p4::capture {
namespace {

constexpr char kMount[] = "/sdcard";
constexpr char kRecordings[] = "/sdcard/P4my/recordings";

int ensureDirectory(const char* path) {
    if (mkdir(path, 0775) == 0) return 0;
    if (errno != EEXIST) return errno;
    struct stat info{};
    if (stat(path, &info) != 0) return errno;
    return S_ISDIR(info.st_mode) ? 0 : ENOTDIR;
}

} // namespace

SdResult accessRecordingCard(const SampleStore* store, SdVisit visit, void* context) {
    using namespace reference;
    SdResult result;
    sd_pwr_ctrl_ldo_config_t ldo{};
    ldo.ldo_chan_id = kSdLdo;
    sd_pwr_ctrl_handle_t power = nullptr;
    result.mount = sd_pwr_ctrl_new_on_chip_ldo(&ldo, &power);
    if (result.mount != ESP_OK) return result;

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.flags &= ~(SDMMC_HOST_FLAG_8BIT | SDMMC_HOST_FLAG_DDR);
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;
    host.pwr_ctrl_handle = power;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk = kSdClk;
    slot.cmd = kSdCmd;
    slot.d0 = kSdD0;
    slot.d1 = kSdD1;
    slot.d2 = kSdD2;
    slot.d3 = kSdD3;
    slot.width = kSdWidth;
    esp_vfs_fat_mount_config_t config{};
    config.max_files = 2;
    config.format_if_mount_failed = false;
    sdmmc_card_t* card = nullptr;
    result.mount = esp_vfs_fat_sdmmc_mount(kMount, &host, &slot, &config, &card);
    if (result.mount == ESP_OK) {
        if (store) {
            for (const char* path : {"/sdcard/P4my", "/sdcard/P4my/samples",
                                     kRecordings, "/sdcard/P4my/presets"}) {
                result.file_error = ensureDirectory(path);
                if (result.file_error) break;
            }
            if (!result.file_error)
                result.file_error = exportWave(kRecordings, *store, result.number);
        }
        if (visit && !result.file_error) result.file_error = visit(kMount, context);
        result.cleanup = esp_vfs_fat_sdcard_unmount(kMount, card);
    }
    const auto power_status = sd_pwr_ctrl_del_on_chip_ldo(power);
    if (result.cleanup == ESP_OK) result.cleanup = power_status;
    return result;
}

} // namespace smk::p4::capture
