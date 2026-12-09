#include "recording_worker.h"
#include "capture_command.h"
#include "capture_idf.h"
#include "capture_reference.h"
#include "es8311_control.h"
#include "recording_sd.h"
#include "recording_session.h"
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
#include "sample_library.h"
#include <charconv>
#include <cstring>
#include <cerrno>
#endif

#include <cinttypes>
#include <fcntl.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#ifdef CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#endif

namespace smk::p4::capture {
namespace {

constexpr char kTag[] = "capture_worker";
constexpr unsigned kStackBytes = 6144;
constexpr unsigned kPriority = 3; // Below USB/AMY (4) and PCM output (6).
constexpr unsigned kQueueDepth = 8;
constexpr size_t kRxInternalAllowance = 12 * 1024;
constexpr size_t kSdInternalAllowance = 12 * 1024;
constexpr size_t kTaskOverheadAllowance = 1024;
constexpr size_t kPsramReserve = 4 * 1024 * 1024;
constexpr unsigned kDefaultSeconds = 5;
#ifdef CONFIG_SMKP4_CAPTURE_LONG_TAKES
constexpr unsigned kMaxSeconds = 30;
#else
constexpr unsigned kMaxSeconds = 5;
#endif
#ifdef CONFIG_SMKP4_CAPTURE_ADC_RIGHT_SLOT
constexpr Slot kSlot = Slot::Right;
#else
constexpr Slot kSlot = Slot::Left;
#endif

enum class SdState { Unchecked, Ready, Busy, Failed };

struct Status {
    State state = State::Unavailable;
    Telemetry audio{};
    TakeInfo take{};
    Error error = Error::None;
    Error command_error = Error::None;
    esp_err_t codec = ESP_ERR_INVALID_STATE;
    esp_err_t rx = ESP_ERR_INVALID_STATE;
    SdResult sd{};
    SdState card = SdState::Unchecked;
    bool saving = false;
    unsigned seconds = kDefaultSeconds;
    unsigned gain_db = 18;
    unsigned storage_errors = 0;
    unsigned card_requests = 0;
    unsigned stack_free = 0;
    unsigned responses = 0;
    i2s_port_t rx_port = I2S_NUM_AUTO;
};

StaticQueue_t commands_control, status_control;
uint8_t commands_buffer[kQueueDepth * sizeof(Command)];
uint8_t status_buffer[sizeof(Status)];
QueueHandle_t commands = nullptr, status_queue = nullptr;
bool console_ready = false; // Standalone control task only.

bool startConsole() {
#ifdef CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    // ESP-IDF nonblocking VFS reads count bytes in the driver's RX ring.
    if (!usb_serial_jtag_is_driver_installed()) {
        usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
        const auto error = usb_serial_jtag_driver_install(&config);
        if (error != ESP_OK) {
            ESP_LOGW(kTag, "USB Serial/JTAG console unavailable: %s", esp_err_to_name(error));
            return false;
        }
    }
    usb_serial_jtag_vfs_use_driver();
#endif
    const auto flags = fcntl(STDIN_FILENO, F_GETFL);
    if (flags < 0 || fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK) < 0) {
        ESP_LOGW(kTag, "Capture console could not enable nonblocking input");
        return false;
    }
    return true;
}

#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
struct LibraryCommand { LibraryAction action; unsigned index, revision; };
StaticQueue_t library_control, catalog_control;
uint8_t library_buffer[kQueueDepth * sizeof(LibraryCommand)], catalog_buffer[sizeof(Catalog)];
#ifdef CONFIG_SMKP4_SAMPLE_G2
StaticQueue_t waveform_control;
uint8_t waveform_buffer[sizeof(sample::Waveform)];
QueueHandle_t waveform_queue;
sample::Waveform waveform_work; // Capture worker only.
#endif
QueueHandle_t library_queue = nullptr, catalog_queue = nullptr;
#endif

struct Inputs {
    i2c_master_bus_handle_t bus = nullptr;
    i2s_port_t tx = I2S_NUM_AUTO;
    size_t internal_reserve = 0;
    size_t largest_reserve = 0;
};
Inputs inputs;

bool enoughInternalMemory(const Inputs& input, size_t allowance) {
    constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    return heap_caps_get_free_size(caps) >= input.internal_reserve + allowance &&
           heap_caps_get_largest_free_block(caps) >= input.largest_reserve + allowance;
}

int16_t* allocateTake(size_t frames) {
    const size_t bytes = frames * sizeof(int16_t);
    const size_t free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (free < kPsramReserve || bytes > free - kPsramReserve) return nullptr;
    return psramMemory().allocate(frames);
}

class Worker {
public:
    explicit Worker(Inputs input)
        : input_(input),
          recording_({allocateTake, psramMemory().release}, clockUs, reference::kRateHz,
                     I2sRx::kBlockFrames, kMaxSeconds) {}
    void run();

private:
    void bind();
    void handle(Command command);
    void publish();
    void card(bool save);
    void start(uint16_t threshold);

    Inputs input_;
    Es8311 codec_;
    I2sRx rx_;
    RecordingSession recording_;
    Status status_{};
    uint8_t root_note_ = 60;
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
    Catalog catalog_{}, scan_{};
    void library(LibraryCommand command);
#endif
};

void Worker::bind() {
    using namespace reference;
    if (recording_.active() || recording_.samples().info().valid) {
        status_.command_error = Error::InvalidState;
        return;
    }
    // Retry a failed stop while the source is still owned by this task.
    if (recording_.discard() == Error::Stop) {
        status_.command_error = Error::Stop;
        return;
    }
    recording_.begin(nullptr);
    status_.rx = rx_.end();
    status_.codec = codec_.end();
    status_.rx_port = I2S_NUM_AUTO;
    if (status_.rx != ESP_OK || status_.codec != ESP_OK) return;

    if (conflictsWithReference(CONFIG_SMKP4_PCM_BCLK) ||
        conflictsWithReference(CONFIG_SMKP4_PCM_WS) ||
        conflictsWithReference(CONFIG_SMKP4_PCM_DATA)) {
        status_.codec = ESP_ERR_INVALID_STATE;
        status_.rx = ESP_ERR_INVALID_ARG;
        return;
    }
    status_.codec = gpio_set_level(kPa, 0);
    if (status_.codec == ESP_OK) status_.codec = gpio_set_direction(kPa, GPIO_MODE_OUTPUT);
    if (status_.codec != ESP_OK) return;
    status_.codec = ESP_ERR_INVALID_STATE;
    if (input_.tx < I2S_NUM_0 || input_.tx >= I2S_NUM_AUTO) {
        status_.rx = ESP_ERR_NOT_FOUND;
        return;
    }

    if (!enoughInternalMemory(input_, kRxInternalAllowance)) {
        status_.rx = ESP_ERR_NO_MEM;
        return;
    }
    i2s_std_config_t config{};
    config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(kRateHz);
    config.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    config.slot_cfg = I2S_STD_PHILIP_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    config.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_16BIT;
    config.gpio_cfg.mclk = kMclk;
    config.gpio_cfg.bclk = kBclk;
    config.gpio_cfg.ws = kWs;
    config.gpio_cfg.din = kAdcData;
    config.gpio_cfg.dout = I2S_GPIO_UNUSED;
    for (int port = I2S_NUM_0; port < I2S_NUM_AUTO; ++port) {
        if (port == input_.tx) continue;
        status_.rx = rx_.begin(static_cast<i2s_port_t>(port), input_.tx, config, kSlot);
        if (status_.rx == ESP_OK) {
            status_.rx_port = static_cast<i2s_port_t>(port);
            break;
        }
        if (status_.rx != ESP_ERR_NOT_FOUND) break;
    }
    if (status_.rx != ESP_OK) return;

    status_.codec = codec_.begin(input_.bus, kCodecAddress, kRateHz,
                                 kMclkMultiple, status_.gain_db);
    if (status_.codec == ESP_OK && !enoughInternalMemory(input_, 0)) {
        codec_.end();
        status_.codec = ESP_ERR_NO_MEM;
    }
    if (status_.codec != ESP_OK) {
        status_.rx = rx_.end();
        status_.rx_port = I2S_NUM_AUTO;
        return;
    }
    status_.command_error = recording_.begin(&rx_);
}

void Worker::start(uint16_t threshold) {
    if (status_.codec != ESP_OK || status_.rx_port == I2S_NUM_AUTO) {
        status_.command_error = Error::Unavailable;
        return;
    }
    status_.command_error = recording_.record(status_.seconds, threshold, root_note_);
}

void Worker::card(bool save) {
    if (recording_.active() || (save && !recording_.samples().info().valid)) {
        status_.command_error = Error::InvalidState;
        return;
    }
    status_.card = SdState::Busy;
    status_.saving = save;
    publish();
    status_.sd = {};
    if (enoughInternalMemory(input_, kSdInternalAllowance))
        status_.sd = accessRecordingCard(save ? &recording_.samples() : nullptr);
    else
        status_.sd.mount = ESP_ERR_NO_MEM;
    const bool success = status_.sd.mount == ESP_OK && status_.sd.cleanup == ESP_OK &&
                         status_.sd.file_error == 0;
    status_.card = success ? SdState::Ready : SdState::Failed;
    if (!success) ++status_.storage_errors;
    status_.saving = false;
    ++status_.card_requests;
}

void Worker::handle(Command command) {
    status_.command_error = Error::None;
    switch (command.action) {
        case Action::Init: bind(); break;
        case Action::Status: break;
        case Action::Start: start(0); break;
        case Action::Arm:
            if (command.value == 0) status_.command_error = Error::InvalidArgument;
            else start(uint16_t(command.value));
            break;
        case Action::Stop: status_.command_error = recording_.stop(); break;
        case Action::Cancel:
            if (recording_.active() || recording_.recorder().state() == State::Failed)
                status_.command_error = recording_.discard();
            else status_.command_error = Error::InvalidState;
            break;
        case Action::Discard:
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
            if (sample::samples.pins(recording_.recorder().completedData())) {
                status_.command_error = Error::InvalidState;
                break;
            }
#endif
            if (recording_.active()) status_.command_error = Error::InvalidState;
            else status_.command_error = recording_.discard();
            break;
        case Action::Save: card(true); break;
        case Action::Card: card(false); break;
        case Action::Length:
            if (recording_.active()) status_.command_error = Error::InvalidState;
            else if (command.value > kMaxSeconds ||
                     (command.value != 1 && command.value != 2 && command.value != 5 &&
                      command.value != 10 && command.value != 30))
                status_.command_error = Error::InvalidArgument;
            else status_.seconds = command.value;
            break;
        case Action::Gain:
            if (recording_.active()) status_.command_error = Error::InvalidState;
            else if (command.value % 6 != 0) status_.command_error = Error::InvalidArgument;
            else {
                status_.gain_db = command.value;
                if (status_.codec == ESP_OK) status_.codec = codec_.setGain(status_.gain_db);
                if (status_.codec != ESP_OK) status_.command_error = Error::Unavailable;
            }
            break;
        case Action::Root:
            if (recording_.active()) status_.command_error = Error::InvalidState;
            else root_note_ = uint8_t(command.value);
            break;
    }
    ++status_.responses;
}

void Worker::publish() {
    const auto& recorder = recording_.recorder();
    status_.state = recorder.state();
    if (status_.state == State::Idle && status_.codec != ESP_OK) status_.state = State::Unavailable;
    status_.audio = recorder.telemetry();
    status_.take = recording_.samples().info();
    status_.error = recorder.error();
    if (rx_.driverError() != ESP_OK) status_.rx = rx_.driverError();
    else if (status_.rx_port != I2S_NUM_AUTO) status_.rx = ESP_OK;
    status_.stack_free = uxTaskGetStackHighWaterMark(nullptr);
    xQueueOverwrite(status_queue, &status_);
}

#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
void Worker::library(LibraryCommand command) {
    const auto started_us = clockUs();
    auto& bank = sample::samples;
    sample::View view;
    bool publish_view = false, owned = false;
    int error = 0;
    switch (command.action) {
        case LibraryAction::Fixture:
            view = diagnosticFixture();
            error = view ? 0 : ENOMEM;
            owned = true;
            publish_view = !error;
            break;
        case LibraryAction::Recording: {
            const auto take = recording_.samples().info();
            if (!take.valid) { error = ENOENT; break; }
            view = {recording_.recorder().completedData(), uint32_t(take.frames), take.rate_hz};
            view.origin = sample::Origin::Recording;
            view.root = take.root_note;
            view.peak = take.peak;
            view.rms = float(take.rms);
            std::strcpy(view.name, "Last recording");
            publish_view = true;
            break;
        }
        case LibraryAction::Unload: publish_view = true; break;
        case LibraryAction::List:
        case LibraryAction::Load: {
            if (recording_.active()) { error = EBUSY; break; }
            if (!enoughInternalMemory(input_, kSdInternalAllowance)) { error = ENOMEM; break; }
            if (command.action == LibraryAction::Load &&
                (command.revision != catalog_.revision || command.index >= catalog_.count)) {
                error = EINVAL;
                break;
            }
            catalog_.busy = true;
            xQueueOverwrite(catalog_queue, &catalog_);
            SdResult sd;
            if (command.action == LibraryAction::List) {
                scan_ = {};
                sd = accessRecordingCard(nullptr, [](const char* mount, void* context) {
                    return listSamples(mount, *static_cast<Catalog*>(context));
                }, &scan_);
                if (sd.mount == ESP_OK && sd.cleanup == ESP_OK && !sd.file_error) {
                    ++catalog_.revision;
                    catalog_.count = scan_.count;
                    catalog_.limited = scan_.limited;
                    std::copy_n(scan_.files, scan_.count, catalog_.files);
                }
            } else {
                struct Import { const SampleFile& file; sample::View& view; };
                Import work{catalog_.files[command.index], view};
                sd = accessRecordingCard(nullptr, [](const char* mount, void* context) {
                    const auto& work = *static_cast<Import*>(context);
                    return importSample(mount, work.file, work.view);
                }, &work);
                owned = true;
            }
            catalog_.busy = false;
            catalog_.checked = true;
            catalog_.available = sd.mount == ESP_OK && sd.cleanup == ESP_OK;
            error = !catalog_.available ? EIO : sd.file_error;
            publish_view = owned && !error;
            break;
        }
    }
    if (publish_view) {
#ifdef CONFIG_SMKP4_SAMPLE_G2
        sample::summarize(view, waveform_work);
        if (bank.offer(view, owned ? freeSample : nullptr, &waveform_work.generation))
            xQueueOverwrite(waveform_queue, &waveform_work);
        else error = EBUSY;
#else
        if (!bank.offer(view, owned ? freeSample : nullptr)) error = EBUSY;
#endif
    }
    if (error && owned && view.pcm) freeSample(view.pcm);
    catalog_.error = error;
    catalog_.operation_us = clockUs() - started_us;
    if (error) ++catalog_.errors;
    xQueueOverwrite(catalog_queue, &catalog_);
}
#endif

void Worker::run() {
    bind();
    publish();
    uint64_t last_update = clockUs();
    for (;;) {
        Command command;
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
        const auto wait = recording_.active() ? 0 : pdMS_TO_TICKS(20);
#else
        const auto wait = recording_.active() ? 0 : portMAX_DELAY;
#endif
        if (xQueueReceive(commands, &command, wait) == pdTRUE) {
            handle(command);
            publish();
        }
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
        sample::samples.reap();
        if (!recording_.active()) {
            LibraryCommand request;
            if (xQueueReceive(library_queue, &request, 0) == pdTRUE) library(request);
        }
#endif
        if (!recording_.active()) continue;
        const auto before = recording_.recorder().state();
        recording_.service();
        const auto now = clockUs();
        if (before != recording_.recorder().state() || now - last_update >= 250000) {
            publish();
            last_update = now;
        }
    }
}

void runWorker(void*) {
    // Keep this object's ISR context and buffers in internal memory for its
    // entire lifetime. No task other than this one calls the drivers.
    static Worker worker(inputs);
    worker.run();
}

const char* name(State state) {
    switch (state) {
        case State::Unavailable: return "UNAVAILABLE";
        case State::Idle: return "IDLE";
        case State::Armed: return "ARMED";
        case State::Recording: return "RECORDING";
        case State::Complete: return "COMPLETE";
        case State::Failed: return "ERROR";
    }
    return "?";
}

const char* name(SdState state) {
    switch (state) {
        case SdState::Unchecked: return "unchecked";
        case SdState::Ready: return "ready";
        case SdState::Busy: return "busy";
        case SdState::Failed: return "failed";
    }
    return "?";
}

void show(const Status& s, unsigned dropped, bool card_finished) {
    ESP_LOGI(kTag, "CAPTURE state=%s codec=%s rx=%s error=%u command_error=%u tx=%d rx_port=%d slot=%s"
             " rate=%u bclk=%u mclk=%u dma=%ux%zu gain_db=%u seconds=%u"
             " frames=%zu buffer=%zu input_peak=%" PRIu32 " input_rms=%.1f peak=%" PRIu32
             " rms=%.1f input_clipped=%" PRIu32 " clipped=%" PRIu32 " timeout=%" PRIu32 " overrun=%" PRIu32
             " max_block_us=%" PRIu32 " stack_free=%u queue_drops=%u",
             name(s.state), esp_err_to_name(s.codec), esp_err_to_name(s.rx), unsigned(s.error),
             unsigned(s.command_error), int(inputs.tx), int(s.rx_port), kSlot == Slot::Left ? "left" : "right",
             reference::kRateHz, reference::kRateHz * 32, reference::kRateHz * reference::kMclkMultiple,
             I2sRx::kDmaDescriptors, I2sRx::kBlockFrames, s.gain_db, s.seconds, s.audio.frames,
             s.audio.buffer_bytes, s.audio.input_peak, s.audio.input_rms, s.audio.peak, s.audio.rms,
             s.audio.input_clipped, s.audio.clipped, s.audio.timeouts, s.audio.overruns, s.audio.max_block_us, s.stack_free, dropped);
    ESP_LOGI(kTag, "CAPTURE_SD state=%s saving=%d mount=%s errno=%d cleanup=%s storage_errors=%u"
             " take_id=%" PRIu32 " generation=%" PRIu64 " duration_us=%" PRIu64 " root=%u",
             name(s.card), s.saving, esp_err_to_name(s.sd.mount), s.sd.file_error,
             esp_err_to_name(s.sd.cleanup), s.storage_errors, s.take.valid ? s.take.handle.id : 0,
             s.take.handle.generation, s.take.duration_us, unsigned(s.take.root_note));
    if (card_finished && s.card == SdState::Ready && s.sd.number)
        ESP_LOGI(kTag, "CAPTURE_SAVED /P4my/recordings/REC_%04u.WAV", s.sd.number);
}

} // namespace

esp_err_t startWorker(i2c_master_bus_handle_t bus, i2s_port_t tx_port,
                      size_t internal_reserve, size_t largest_reserve) {
    if (commands) return ESP_ERR_INVALID_STATE;
    inputs = {bus, tx_port, internal_reserve, largest_reserve};
    if (!enoughInternalMemory(inputs, kStackBytes + kTaskOverheadAllowance)) return ESP_ERR_NO_MEM;
    commands = xQueueCreateStatic(kQueueDepth, sizeof(Command), commands_buffer, &commands_control);
    status_queue = xQueueCreateStatic(1, sizeof(Status), status_buffer, &status_control);
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
    library_queue = xQueueCreateStatic(kQueueDepth, sizeof(LibraryCommand), library_buffer, &library_control);
    catalog_queue = xQueueCreateStatic(1, sizeof(Catalog), catalog_buffer, &catalog_control);
#ifdef CONFIG_SMKP4_SAMPLE_G2
    waveform_queue = xQueueCreateStatic(1, sizeof(sample::Waveform), waveform_buffer, &waveform_control);
#endif
    if (!library_queue || !catalog_queue
#ifdef CONFIG_SMKP4_SAMPLE_G2
        || !waveform_queue
#endif
    ) {
        commands = nullptr;
        return ESP_ERR_NO_MEM;
    }
#endif
    if (!commands || !status_queue || xTaskCreate(runWorker, "capture", kStackBytes, nullptr,
                                                  kPriority, nullptr) != pdPASS) {
        commands = nullptr;
        return ESP_ERR_NO_MEM;
    }
    console_ready = startConsole();
    if (console_ready) ESP_LOGI(kTag, "Console: rec status|init|start|arm <rms>|stop|cancel|discard|save|sd|"
                   "length <seconds>|gain <dB>|root <MIDI note>");
    return ESP_OK;
}

void serviceCaptureConsole() {
    if (!commands) return;
    static char line[48];
    static size_t used = 0;
    static bool oversized = false;
    static unsigned dropped = 0;
    static bool shown = false;
    static Status last;

    char input[32];
    const auto size = console_ready ? read(STDIN_FILENO, input, sizeof(input)) : 0;
    for (int i = 0; i < size; ++i) {
        const char byte = input[i];
        if (byte == '\r' || byte == '\n') {
            Command command;
            if (used && !oversized && parseCaptureCommand({line, used}, command)) {
                if (xQueueSend(commands, &command, 0) != pdTRUE) {
                    ++dropped;
                    ESP_LOGW(kTag, "Capture command queue full, retry command");
                }
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
            } else if (used && !oversized && sampleConsole(line, used)) {
                // Sample commands share the existing nonblocking console.
#endif
            } else if (used || oversized) {
                ESP_LOGW(kTag, "Invalid capture command");
            }
            used = 0;
            oversized = false;
        } else if (byte == '\b' || byte == '\x7f') {
            if (used && !oversized) --used;
        } else if (used < sizeof(line)) {
            line[used++] = byte;
        } else {
            oversized = true;
        }
    }

    Status current;
    if (xQueuePeek(status_queue, &current, 0) == pdTRUE &&
        (!shown || current.state != last.state || current.card != last.card ||
         current.responses != last.responses)) {
        show(current, dropped, current.card_requests != last.card_requests);
        last = current;
        shown = true;
    }
}

#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
bool readRecordingControls(RecordingControls& result) {
    Status current;
    if (!status_queue || xQueuePeek(status_queue, &current, 0) != pdTRUE) return false;
    const bool pinned = sample::confirmed.sample.frames && sample::confirmed.sample.origin == sample::Origin::Recording;
    const bool card_failed = current.card == SdState::Failed;
    const int card_error = !card_failed ? 0 : current.sd.file_error ? current.sd.file_error :
        current.sd.mount != ESP_OK ? current.sd.mount : current.sd.cleanup;
    result = {current.seconds, kMaxSeconds, current.codec, current.rx,
              int(current.command_error != Error::None ? current.command_error : current.error), card_error,
              current.codec == ESP_OK && current.rx == ESP_OK,
              current.state == State::Recording || current.state == State::Armed,
              current.take.valid, pinned, current.saving};
    return true;
}

bool requestRecording(Command command) {
    if (commands && xQueueSend(commands, &command, 0) == pdTRUE) return true;
    ++sample::command_drops;
    return false;
}

bool requestLibrary(LibraryAction action, unsigned index, unsigned revision) {
    const LibraryCommand request{action, index, revision};
    if (commands && library_queue && xQueueSend(library_queue, &request, 0) == pdTRUE) return true;
    ++sample::command_drops;
    return false;
}

bool readCatalog(Catalog& catalog) {
    return commands && catalog_queue && xQueuePeek(catalog_queue, &catalog, 0) == pdTRUE;
}

#ifdef CONFIG_SMKP4_SAMPLE_G2
bool readWaveform(sample::Waveform& waveform) {
    return commands && waveform_queue && xQueuePeek(waveform_queue, &waveform, 0) == pdTRUE;
}
#endif

bool sampleConsole(const char* line, size_t size) {
    using sample::Action;
    std::string_view text(line, size);
    const auto query = [&](std::string_view prefix, unsigned max, unsigned& value) {
        if (text.substr(0, prefix.size()) != prefix) return false;
        const auto* end = text.data() + text.size();
        const auto result = std::from_chars(text.data() + prefix.size(), end, value);
        return result.ec == std::errc{} && result.ptr == end && value <= max;
    };
    unsigned value = 0;
    static Catalog current;
    bool accepted = true;
    if (text == "engine amy") accepted = sample::request(Action::Amy);
    else if (text == "engine pcm") accepted = sample::request(Action::Pcm);
#ifdef CONFIG_SMKP4_GRANULAR_G3
    else if (text == "engine granular") accepted = sample::request(Action::Granular);
    else if (query("grain freeze ", 1, value)) accepted = sample::request(Action::GrainFreeze, uint8_t(value));
    else if (text.substr(0, 11) == "grain knob ") {
        const auto* end = text.data() + text.size();
        unsigned id = 0;
        const auto index = std::from_chars(text.data() + 11, end, id);
        accepted = index.ec == std::errc{} && index.ptr != end && *index.ptr == ' ' && id >= 1 && id <= 8;
        if (accepted) {
            const auto control = std::from_chars(index.ptr + 1, end, value);
            accepted = control.ec == std::errc{} && control.ptr == end && value <= 127 &&
                       sample::request(Action::GrainKnob, uint8_t(value), uint8_t(id - 1));
        }
    }
#endif
    else if (text == "sample play") accepted = sample::request(Action::Play);
    else if (text == "sample stop") accepted = sample::request(Action::Stop);
    else if (text == "sample fixture") accepted = requestLibrary(LibraryAction::Fixture);
    else if (text == "sample recording") accepted = requestLibrary(LibraryAction::Recording);
    else if (text == "sample unload") accepted = requestLibrary(LibraryAction::Unload);
    else if (query("sample load ", Catalog::kCapacity, value) && value && readCatalog(current))
        accepted = requestLibrary(LibraryAction::Load, value - 1, current.revision);
    else if (query("sample reverse ", 1, value)) accepted = sample::request(Action::Reverse, uint8_t(value));
    else if (query("sample root ", 127, value)) accepted = sample::request(Action::Root, uint8_t(value));
    else if (query("sample gate ", 1, value)) accepted = sample::request(Action::Gate, uint8_t(value));
#ifdef CONFIG_SMKP4_SAMPLE_G2
    else if (query("sample loop ", 2, value)) accepted = sample::request(Action::Loop, uint8_t(value));
    else if (query("sample sk ", 1, value)) accepted = sample::request(Action::Vintage, uint8_t(value));
    else if (query("sample cubic ", 1, value)) accepted = sample::request(Action::Cubic, uint8_t(value));
    else if (query("sample curve ", 1, value)) accepted = sample::request(Action::Curve, uint8_t(value));
    else if (query("sample dither ", 1, value)) accepted = sample::request(Action::Dither, uint8_t(value));
    else if (query("sample saturation ", 1, value)) accepted = sample::request(Action::Saturation, uint8_t(value));
    else if (text.substr(0, 12) == "sample knob ") {
        const auto* end = text.data() + text.size();
        unsigned id = 0;
        const auto index = std::from_chars(text.data() + 12, end, id);
        accepted = index.ec == std::errc{} && index.ptr != end && *index.ptr == ' ' &&
                   id >= 1 && id <= 16;
        if (accepted) {
            const auto control = std::from_chars(index.ptr + 1, end, value);
            accepted = control.ec == std::errc{} && control.ptr == end && value <= 127 &&
                       sample::request(Action::Knob, uint8_t(value), uint8_t(id - 1));
        }
    }
#endif
    else if (text == "sample list") accepted = requestLibrary(LibraryAction::List);
    else if (text == "sample files") {
        if (readCatalog(current)) {
            ESP_LOGI(kTag, "SAMPLE_SD ready=%u busy=%u errno=%d entries=%u limited=%u errors=%u elapsed_us=%llu",
                     current.available, current.busy, current.error, current.count,
                     current.limited, current.errors, (unsigned long long)current.operation_us);
            for (unsigned n = 0; n < current.count; ++n)
                ESP_LOGI(kTag, "%u %s/%s", n + 1, current.files[n].recording ? "recordings" : "samples",
                         current.files[n].name);
        }
    } else if (text == "engine status" || text == "sample info") {
        const auto& s = sample::confirmed;
        ESP_LOGI(kTag, "ENGINE active=%u requested=%u generation=%lu transition=%u playing=%u"
                 " name=%s id=%lu sample_generation=%lu channels=%u root=%u frames=%lu rate=%lu"
                 " position=%.2f ratio=%.5f voice_identity=%llu note=%u refs=%u bytes=%lu rejected=%lu dropped=%u",
                 unsigned(s.engine), unsigned(s.requested), (unsigned long)s.generation,
                 s.transitioning, s.playing, s.sample.name, (unsigned long)s.sample.id,
                 (unsigned long)s.sample.generation, s.sample.channels, s.parameters.root,
                 (unsigned long)s.sample.frames, (unsigned long)s.sample.rate, s.position,
                 s.ratio, (unsigned long long)s.note_identity, unsigned(s.midi_note), sample::samples.references(),
                 (unsigned long)(s.sample.frames * s.sample.channels * 2),
                 (unsigned long)s.rejected, sample::command_drops);
#ifdef CONFIG_SMKP4_SAMPLE_G2
        ESP_LOGI(kTag, "SAMPLER voices=%u capacity=%u steals=%u mode=%s loop=%u",
                 s.active_voices, s.capacity, s.steals, s.parameters.vintage ? "SK" : "CLASSIC",
                 unsigned(s.parameters.loop));
#endif
#ifdef CONFIG_SMKP4_GRANULAR_G3
        ESP_LOGI(kTag, "GRAIN emitters=%u grains=%u/%u peak_grains=%u fired=%llu dropped=%llu saturated=%llu"
                 " clip=%llu rms=%.5f peak=%.5f gain=%.3f freeze=%u render_mean_us=%.2f render_max_us=%lu",
                 s.engine == sample::Engine::Granular ? s.active_voices : 0, s.grains, s.grain_pool, s.grain_peak,
                 (unsigned long long)s.grain_fired, (unsigned long long)s.grain_dropped, (unsigned long long)s.grain_saturated,
                 (unsigned long long)s.grain_clipped, s.grain_rms, s.grain_pcm_peak, s.grain_gain, s.frozen,
                 s.grain_render_mean_us, (unsigned long)s.grain_render_max_us);
        ESP_LOGI(kTag, "GRAIN admission capacity=%llu fairness=%llu first_max_frames=%lu",
                 (unsigned long long)s.grain_capacity_drops, (unsigned long long)s.grain_fairness_drops,
                 (unsigned long)s.grain_first_max_frames);
#endif
    } else return false;
    if (!accepted) ESP_LOGW(kTag, "Sample request could not be queued");
    return true;
}
#endif

} // namespace smk::p4::capture
