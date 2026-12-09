#pragma once
#include "granular_engine.h"

namespace lab {
using namespace smk::p4::grain;

// Numeric wire IDs shared by the web controls, offline scenarios and tests.
inline bool parameter(Engine& e, unsigned id, float v) {
    auto p = e.parameters();
    const auto option = v >= 0 && v <= 255 ? uint8_t(v) : uint8_t(255);
    switch (id) {
        case 0: p.position = v; break;
        case 1: p.size_ms = v; break;
        case 2: p.density_hz = v; break;
        case 3: p.spray = v; break;
        case 4: p.pitch = v; break;
        case 5: p.pitch_spread = v; break;
        case 6: p.scan = v; break;
        case 7: p.stereo_spread = v; break;
        case 8: p.jitter = v; break;
        case 9: p.reverse = v; break;
        case 10: p.size_spread = v; break;
        case 11: p.window = Window(option); break;
        case 12: p.attack_ms = v; break;
        case 13: p.release_ms = v; break;
        case 14: p.gain = v; break;
        case 15: p.cubic = option == 1; break;
        case 16: p.schedule = Schedule(option); break;
        case 17: p.edge = Edge(option); break;
        case 18: p.spread = PitchSpread(option); break;
        case 19: p.energy = Energy(option); break;
        case 20: p.freeze = option == 1; break;
        case 21: p.distribution = Distribution(option); break;
        case 22: p.allocation = Allocation(option); break;
        case 23: p.legacy_position = option == 1; break;
        case 24: p.continuous_pitch = option == 1; break;
        default: return false;
    }
    e.parameters(p);
    return true;
}

inline constexpr unsigned kDiagnosticsSize = 13;
inline constexpr unsigned kVoiceSize = 15;
inline constexpr unsigned kSnapshotSize = 16 + Engine::kMaxGrains * 7 + Engine::kMaxEmitters * kVoiceSize + kDiagnosticsSize;

inline unsigned state(const Engine& e, double* output) {
    const auto& m = e.metrics();
    const double values[] = {double(m.frames), double(m.fired), double(m.ended), double(m.dropped),
        double(m.clipped), double(m.saturated), double(m.rejected_notes), double(m.active),
        double(m.peak_active), double(m.emitters), m.peak, m.power, m.compensation,
        e.scanPosition(), double(e.capacity()), double(e.parameters().freeze)};
    std::copy(std::begin(values), std::end(values), output);
    unsigned size = 16;
    GrainState grains[Engine::kMaxGrains];
    const auto count = e.snapshot(grains, Engine::kMaxGrains);
    for (unsigned i = 0; i < count; ++i) {
        const auto& g = grains[i];
        const double entry[] = {g.start, g.cursor, g.distance, double(g.direction), double(g.age),
            double(g.duration), double(g.emitter)};
        std::copy(std::begin(entry), std::end(entry), output + size);
        size += 7;
    }
    EmitterState emitters[Engine::kMaxEmitters];
    const auto active = e.emitterSnapshot(emitters, Engine::kMaxEmitters);
    for (unsigned i = 0; i < active; ++i) {
        const auto& voice = emitters[i];
        const double entry[] = {double(voice.identity), double(voice.slot), double(voice.midi),
            double(voice.channel), double(voice.stage), double(voice.held), voice.envelope, voice.bend,
            double(voice.grains), double(voice.fired), double(voice.grain_frames), double(voice.age_frames),
            double(voice.first_grain_frames), double(voice.first_audible_frames), double(voice.audible)};
        std::copy(std::begin(entry), std::end(entry), output + size);
        size += kVoiceSize;
    }
    const double diagnostics[kDiagnosticsSize] = {double(m.dropped_capacity), double(m.dropped_fairness),
        double(m.grain_frames), double(m.guard_frames), double(m.eligible), double(m.first_grain_max_frames),
        double(m.first_audible_max_frames), m.peak_guard, m.minimum_guard, m.estimated_energy, m.observed_energy,
        e.parameters().density_hz, double(e.parameters().allocation)};
    std::copy(std::begin(diagnostics), std::end(diagnostics), output + size);
    return size + kDiagnosticsSize;
}
}
