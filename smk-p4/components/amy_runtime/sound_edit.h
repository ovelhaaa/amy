#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <string_view>
#include "performance_macros.h"
namespace smk::p4::edit {
using Mask = uint64_t;
constexpr Mask bit(unsigned p) { return Mask(1) << p; }

// Stable persisted IDs. Operator IDs follow materialized algo_source order (OP1..OP6).
// IDs 0..28 are frozen for V1 (0..16) and legacy V2 (0..28) compatibility.
enum Param : uint8_t {
#define P4MY_PARAMETER(symbol, id, ...) symbol = id,
#include "parameter_contract.inc"
#undef P4MY_PARAMETER
    Count = 58
};
static_assert(Count <= 64, "Widen edit::Mask before admitting more than 64 fields");
constexpr unsigned kSlots = 16;

struct State {
    uint16_t patch = 128;
    uint8_t family = 0;
    Mask available = 0, mask = 0;
    uint32_t revision = 0, request = 0, errors = 0, epoch = 0, apply_max_us = 0;
    uint8_t macros[3]{64, 64, 64};
    performance::Positions performance_macros = performance::kNeutral;
    performance::RouteConfiguration performance_routes;
    Mask performance_mask = 0, legacy_mask = 0;
    uint8_t performance_sources[Count]{};
    float original[Count]{}, manual[Count]{}, applied[Count]{};
    bool compare = false, dirty = false;
    int8_t user_slot = -1;
};

struct Domain {
    float minimum = 0;
    float maximum = 0;
    constexpr bool continuous() const { return minimum < maximum; }
};

enum class ParamType : uint8_t { Float, Enum, Bool };
enum class ParamFamily : uint8_t { fm, juno, shared };
constexpr uint32_t kParameterContractVersion = 1;

struct Parameter {
    unsigned id;
    const char *key, *label, *description;
    ParamFamily family;
    const char* group;
    ParamType type;
    const char* unit;
    Domain domain;
    float step;
    const char *curve, *policy;
    uint32_t options;
    const char* option_labels;
};

inline constexpr Parameter kParameters[] = {
#define P4MY_PARAMETER(symbol, id, key, label, desc, family, group, type, unit, lo, hi, step, curve, policy, options, labels) \
    {id, key, label, desc, ParamFamily::family, group, ParamType::type, unit, {lo, hi}, step, curve, policy, options, labels},
#include "parameter_contract.inc"
#undef P4MY_PARAMETER
};

constexpr bool registryValid() {
    if (sizeof(kParameters) / sizeof(*kParameters) != Count) return false;
    for (unsigned p = 0; p < Count; ++p) {
        if (kParameters[p].id != p || !kParameters[p].domain.continuous()) return false;
        for (unsigned q = 0; q < p; ++q)
            if (std::string_view(kParameters[p].key) == kParameters[q].key) return false;
    }
    return true;
}
static_assert(registryValid(), "Parameter registry has a missing or duplicate ID");

constexpr Domain continuousDomain(unsigned p) {
    return p < Count && kParameters[p].type == ParamType::Float ? kParameters[p].domain : Domain{};
}

inline bool valid(unsigned p, float v) {
    if (p >= Count || !std::isfinite(v)) return false;
    const auto& descriptor = kParameters[p];
    const auto& domain = descriptor.domain;
    if (v < domain.minimum || v > domain.maximum) return false;
    if (descriptor.type == ParamType::Float) return true;
    return std::floor(v) == v && (descriptor.options & (uint32_t(1) << unsigned(v - domain.minimum)));
}

constexpr Mask familyParameterMask(uint8_t family) {
    const auto requested = family == 1 ? ParamFamily::juno : ParamFamily::fm;
    Mask mask = 0;
    for (const auto& p : kParameters)
        if (p.family == requested || p.family == ParamFamily::shared) mask |= bit(p.id);
    return mask;
}

struct Request {
    uint16_t patch = 0;
    uint32_t generation = 0, request = 0;
    Mask mask = 0;
    uint8_t macros[3]{64, 64, 64};
    performance::Positions performance_macros = performance::kNeutral;
    performance::RouteConfiguration performance_routes;
    float values[Count]{};
    bool compare = false;
    int8_t slot = -1;
    uint32_t recall_started_ms = 0;
    bool preset_recall = false;
};

// Single UI producer, AMY owner consumer. One request in flight; producer keeps
// latest desired complete state locally until space opens. Independent of notes.
class Mailbox {
public:
    bool push(const Request& r) {
        if (full_.load(std::memory_order_acquire)) return false;
        request_ = r;
        full_.store(true, std::memory_order_release);
        return true;
    }
    bool pop(Request& r) {
        if (!full_.load(std::memory_order_acquire)) return false;
        r = request_;
        full_.store(false, std::memory_order_release);
        return true;
    }
    void clear() {
        full_.store(false, std::memory_order_release);
    }
private:
    Request request_{};
    std::atomic<bool> full_{false};
};
}
