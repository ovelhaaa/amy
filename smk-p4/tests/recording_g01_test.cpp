#include "capture_command.h"
#include "recording_session.h"
#include "wave_export.h"

#include <array>
#include <cassert>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

using namespace smk::p4::capture;

namespace {

constexpr size_t kBlockFrames = 32;
unsigned allocated = 0;
bool refuse_memory = false;

struct Input : Source {
    enum class Signal { Silence, Dc, Spike, Voice };
    Signal signal = Signal::Silence;
    RxStatus next = RxStatus::Data;
    bool present = true;
    bool running = false;

    bool available() const override { return present; }
    bool start() override { return running = true; }
    bool stop() override { running = false; return true; }
    RxBlock read(int16_t* pcm, size_t frames) override {
        assert(running && frames <= kBlockFrames);
        if (next != RxStatus::Data) return {next, 0};
        for (size_t i = 0; i < frames; ++i) {
            switch (signal) {
                case Signal::Silence: pcm[i] = 0; break;
                case Signal::Dc: pcm[i] = 18000; break;
                case Signal::Spike: pcm[i] = i == 0 ? INT16_MAX : 0; break;
                case Signal::Voice: pcm[i] = i % 2 ? INT16_MAX : INT16_MIN; break;
            }
        }
        return {RxStatus::Data, frames};
    }
};

uint64_t clockUs() { return 0; }

int16_t* allocate(size_t frames) {
    assert(!allocated);
    if (refuse_memory) return nullptr;
    auto* pcm = static_cast<int16_t*>(std::malloc(frames * sizeof(int16_t)));
    if (pcm) ++allocated;
    return pcm;
}

void release(int16_t* pcm) {
    assert(allocated == 1);
    --allocated;
    std::free(pcm);
}

size_t incompleteRead(void*, size_t, int16_t*, size_t) { return 0; }
size_t silentRead(void*, size_t, int16_t* pcm, size_t frames) {
    for (size_t i = 0; i < frames; ++i) pcm[i] = 0;
    return frames;
}
bool failWrite(void* context, const uint8_t*, size_t) {
    auto& calls = *static_cast<unsigned*>(context);
    return ++calls < 2;
}

void checkParser() {
    Command command;
    assert(parseCaptureCommand("rec arm 3200", command) && command.action == Action::Arm && command.value == 3200);
    assert(parseCaptureCommand("rec discard", command) && command.action == Action::Discard);
    assert(parseCaptureCommand("rec save", command) && command.action == Action::Save);
    for (auto invalid : {"rec arm -1", "rec arm 9999999999999999", "rec root 128", "rec start 1",
                         "rec gain ", "rec arm 2 3", "start", "rec saveX"}) {
        assert(!parseCaptureCommand(invalid, command));
    }
}

void checkExport(const SampleStore& samples, const std::filesystem::path& directory) {
    assert(std::filesystem::create_directories(directory));
    const auto absent = (directory / "missing").string();
    unsigned number = 123;
    assert(exportWave(absent.c_str(), samples, number) == ENOENT && number == 0);
    std::ofstream(directory / "REC_0001.WAV") << "existing recording";
    std::ofstream(directory / "REC_0002.TMP") << "interrupted export";
    assert(exportWave(directory.string().c_str(), samples, number) == 0 && number == 3);
    assert(exportWave(directory.string().c_str(), samples, number) == 0 && number == 4);
    assert(!std::filesystem::exists(directory / "REC_0003.TMP"));
    auto take = samples.info();
    unsigned calls = 0;
    assert(!writeWave(take, incompleteRead, nullptr, failWrite, &calls) && calls == 1);
    calls = 0;
    assert(!writeWave(take, silentRead, nullptr, failWrite, &calls) && calls == 2);
    take.frames = UINT32_MAX;
    calls = 0;
    assert(!writeWave(take, silentRead, nullptr, failWrite, &calls) && calls == 0);
}

void checkSession(const std::filesystem::path& directory) {
    Input input;
    RecordingSession session({allocate, release}, clockUs, 48000, kBlockFrames, 30);
    assert(session.begin(nullptr) == Error::Unavailable);
    assert(session.record(5, 0, 60) == Error::Unavailable);
    assert(session.begin(&input) == Error::None && session.recorder().error() == Error::None);
    refuse_memory = true;
    assert(session.record(30, 0, 48) == Error::NoMemory && !input.running);
    refuse_memory = false;
    assert(session.record(30, 300, 48) == Error::None && session.active());
    assert(session.recorder().telemetry().buffer_bytes == 2880000);
    assert(session.begin(&input) == Error::InvalidState);
    assert(session.recorder().state() == State::Armed);

    for (auto signal : {Input::Signal::Silence, Input::Signal::Dc, Input::Signal::Spike}) {
        input.signal = signal;
        for (unsigned i = 0; i < 3; ++i) assert(session.service() == Error::None);
        assert(session.recorder().state() == State::Armed);
        assert(session.recorder().telemetry().frames == 0);
    }
    input.signal = Input::Signal::Voice;
    assert(session.service() == Error::None && session.recorder().state() == State::Armed);
    assert(session.service() == Error::None && session.recorder().state() == State::Recording);
    assert(session.service() == Error::None && session.stop() == Error::None && !input.running);
    const auto take = session.samples().info();
    assert(take.valid && take.handle.id == 1 && take.root_note == 48 && take.bits_per_sample == 16);
    assert(take.frames == 64 && take.duration_us == 1333 && take.peak == 32768);
    assert(session.record(1, 0, 60) == Error::InvalidState);
    checkExport(session.samples(), directory);
    assert(session.samples().info().valid);
    assert(session.discard() == Error::None && !allocated);

    std::array<int16_t, 1> pcm{};
    assert(session.samples().read(take.handle, 0, pcm.data(), pcm.size()) == 0);
    assert(session.record(2, 0, 60) == Error::None);
    assert(session.service() == Error::None && session.stop() == Error::None);
    auto newer = session.samples().info();
    assert(newer.handle.generation != take.handle.generation);
    assert(session.samples().read(take.handle, 0, pcm.data(), pcm.size()) == 0);
    assert(session.samples().read(newer.handle, 0, pcm.data(), pcm.size()) == 1 && pcm[0] == INT16_MIN);
    assert(session.discard() == Error::None);

    assert(session.record(1, 300, 60) == Error::None);
    assert(session.stop() == Error::None && !session.samples().info().valid);
    for (auto failure : {RxStatus::Timeout, RxStatus::Overrun}) {
        input.next = failure;
        assert(session.record(1, 300, 60) == Error::None);
        assert(session.service() == (failure == RxStatus::Timeout ? Error::Timeout : Error::Overrun));
        assert(!session.samples().info().valid && session.recorder().state() == State::Failed);
        assert(!input.running && !allocated);
    }
    assert(session.begin(&input) == Error::None && session.recorder().error() == Error::None);
}

} // namespace

int main(int argc, char** argv) {
    assert(argc == 2);
    checkParser();
    checkSession(argv[1]);
    assert(!allocated);
}
