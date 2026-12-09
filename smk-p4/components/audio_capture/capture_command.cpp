#include "capture_command.h"

#include <charconv>

namespace smk::p4::capture {
namespace {
struct Verb {
    std::string_view name;
    Action action;
    unsigned max;
};

constexpr Verb kVerbs[] = {
    {"init", Action::Init, 0}, {"status", Action::Status, 0},
    {"start", Action::Start, 0}, {"arm", Action::Arm, 32767},
    {"stop", Action::Stop, 0}, {"cancel", Action::Cancel, 0},
    {"discard", Action::Discard, 0}, {"save", Action::Save, 0},
    {"sd", Action::Card, 0}, {"length", Action::Length, 30},
    {"gain", Action::Gain, 42}, {"root", Action::Root, 127},
};
} // namespace

bool parseCaptureCommand(std::string_view line, Command& result) {
    constexpr std::string_view prefix = "rec ";
    if (line.substr(0, prefix.size()) != prefix) return false;
    line.remove_prefix(prefix.size());
    const auto separator = line.find(' ');
    const auto name = line.substr(0, separator);
    for (const auto& verb : kVerbs) {
        if (name != verb.name) continue;
        unsigned value = 0;
        if (verb.max) {
            if (separator == std::string_view::npos || separator + 1 == line.size()) return false;
            line.remove_prefix(separator + 1);
            const auto last = line.data() + line.size();
            const auto parsed = std::from_chars(line.data(), last, value);
            if (parsed.ec != std::errc{} || parsed.ptr != last || value > verb.max) return false;
        } else if (separator != std::string_view::npos) {
            return false;
        }
        result = {verb.action, value};
        return true;
    }
    return false;
}

} // namespace smk::p4::capture
