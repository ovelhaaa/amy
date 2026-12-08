#pragma once
#include "pcm_sample.h"

namespace smk::p4::sample {

// The runtime calls beginBlock, dispatches its existing note policy, renders
// one engine, then calls finishBlock. No callback runs on the output task.
class Router {
public:
    explicit Router(Samples& bank) : bank_(bank) {}
    ~Router() { bank_.returnActive(); }
    Router(const Router&) = delete;
    Router& operator=(const Router&) = delete;

    void reset() {
        bank_.returnActive();
        view_ = {};
        player_.bind({});
        player_.clear();
        const auto generation = state_.generation;
        state_ = {};
        state_.generation = generation;
        panic();
        faded_out_ = false;
        fade_in_ = false;
    }

    bool beginBlock() {
        View next;
        if (bank_.acquire(next)) {
            view_ = next;
            player_.bind(view_);
            state_.sample = view_;
            state_.sample.pcm = nullptr;
            if (++state_.generation == 0) ++state_.generation;
            if (!view_ && state_.engine == Engine::Pcm) state_.requested = Engine::Amy;
        }
        if (!faded_out_) return false;
        faded_out_ = false;
        if (state_.requested == Engine::Pcm && !view_) state_.requested = Engine::Amy;
        state_.engine = state_.requested;
        if (++state_.generation == 0) ++state_.generation;
        fade_in_ = true;
        return true;
    }

    void command(Command c) {
        if (c.generation != state_.generation && c.action != Action::Stop) {
            ++state_.rejected;
            return;
        }
        auto p = player_.parameters();
        switch (c.action) {
            case Action::Amy: state_.requested = Engine::Amy; audition_ = false; break;
            case Action::Pcm:
            case Action::Play:
                if (!view_) { ++state_.rejected; return; }
                state_.requested = Engine::Pcm;
                audition_ = c.action == Action::Play;
                break;
            case Action::Stop: audition_ = false; player_.stop(); break;
            case Action::Reverse: p.reverse = c.value != 0; break;
            case Action::Root: p.root = c.value; break;
            case Action::Gate: p.one_shot = c.value == 0; break;
            case Action::Knob:
                switch (c.id) {
                    case 0: p.start = std::min(c.value, p.end); break;
                    case 1: p.end = std::max(c.value, p.start); break;
                    case 2: p.pitch = c.value; break;
                    case 3: p.root = c.value; break;
                    case 4: p.attack = c.value; break;
                    case 5: p.release = c.value; break;
                    case 6: p.pan = c.value; break;
                    case 7: p.gain = c.value; break;
                    default: ++state_.rejected; return;
                }
                break;
        }
        player_.parameters(p);
    }
    void playRequested() {
        if (audition_ && pcm()) {
            player_.note(kAudition, player_.parameters().root, 127, 0, true);
            audition_ = false;
        }
    }
    bool pcm() const { return state_.engine == Engine::Pcm; }
    void note(unsigned slot, uint8_t note, uint8_t velocity, int16_t bend) {
        if (velocity) player_.note(slot, note, velocity, bend);
        else player_.off(slot);
    }
    void bend(unsigned slot, int16_t value) { player_.bendTo(slot, value); }
    void panic() {
        audition_ = false;
        player_.stop();
        state_.requested = state_.engine;
        if (++state_.generation == 0) ++state_.generation;
    }
    void silenceVoice() { player_.stop(); }
    void render(int16_t* pcm, unsigned frames) { player_.render(pcm, frames); }
    void finishBlock(int16_t* pcm, unsigned frames) {
        if (fade_in_) applyRamp(pcm, frames, true);
        fade_in_ = false;
        if (state_.requested != state_.engine) {
            applyRamp(pcm, frames, false);
            faded_out_ = true;
        }
    }
    Status status() const {
        auto result = state_;
        result.parameters = player_.parameters();
        result.transitioning = faded_out_ || fade_in_;
        result.playing = player_.active();
        result.position = player_.position();
        result.ratio = player_.ratio();
        result.note_identity = result.playing ? player_.identity() : 0;
        result.midi_note = result.playing ? player_.midiNote() : 0;
        return result;
    }

private:
    static constexpr unsigned kAudition = 0xffffffffu;
    static constexpr unsigned kTransitionFrames = 128;
    static void applyRamp(int16_t* pcm, unsigned frames, bool in) {
        const unsigned count = std::min(kTransitionFrames, frames);
        if (count < 2) return;
        for (unsigned i = 0; i < count; ++i) {
            const auto frame = (in ? 0 : frames - count) + i;
            const auto gain = int32_t(in ? i : count - 1 - i);
            for (unsigned ch = 0; ch < 2; ++ch)
                pcm[frame * 2 + ch] = int16_t(int32_t(pcm[frame * 2 + ch]) * gain / int32_t(count - 1));
        }
    }

    Samples& bank_;
    Player player_;
    View view_{};
    Status state_{};
    bool faded_out_ = false, fade_in_ = false, audition_ = false;
};

} // namespace smk::p4::sample
