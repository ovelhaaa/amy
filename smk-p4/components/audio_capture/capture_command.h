#pragma once

#include <cstdint>
#include <string_view>

namespace smk::p4::capture {

enum class Action : uint8_t { Init, Status, Start, Arm, Stop, Cancel, Discard, Save, Card, Length, Gain, Root };

struct Command {
    Action action = Action::Status;
    unsigned value = 0;
};

bool parseCaptureCommand(std::string_view line, Command& command);

} // namespace smk::p4::capture
