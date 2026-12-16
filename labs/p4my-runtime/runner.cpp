#include "api.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {
bool ok(P4myStatus result) {
    if (result == P4MY_OK) return true;
    std::cerr << "P4my status " << result << '\n';
    return false;
}

bool manifest() {
    if (!ok(p4my_begin())) return false;
    char info[2048];
    if (!ok(p4my_build_info(info, sizeof(info)))) return false;
    std::string json(info);
    json.pop_back();
    std::cout << json << ",\"profile\":[";
    for (int key = P4MY_RATE; key <= P4MY_V2_BYTES; ++key)
        std::cout << (key ? "," : "") << p4my_profile(P4myProfile(key));
    std::cout << "],\"patches\":[";
    for (uint32_t i = 0; i < p4my_profile(P4MY_PATCH_COUNT); ++i) {
        uint32_t id = p4my_patch_id(i);
        std::cout << (i ? "," : "") << "{\"id\":" << id << ",\"family\":" << p4my_patch_family(id)
                  << ",\"parameters\":[";
        const char* comma = "";
        for (uint32_t p = 0; p < p4my_profile(P4MY_PARAM_COUNT); ++p) {
            if (p4my_patch_editable(id, p) == 1) {
                std::cout << comma << p;
                comma = ",";
            }
        }
        std::cout << "]}";
    }
    std::cout << "]}\n";
    return std::cout && ok(p4my_end());
}

bool command(std::istringstream& row, const std::string& name) {
    int channel, note, value;
    unsigned id;
    float a, b, c;
    if (name == "load") return (row >> id) && ok(p4my_load(id));
    if (name == "on") return (row >> channel >> note >> value) && ok(p4my_event(P4MY_ON, channel, note, value));
    if (name == "off") return (row >> channel >> note) && ok(p4my_event(P4MY_OFF, channel, note, 0));
    if (name == "sustain") return (row >> channel >> value) && ok(p4my_event(P4MY_PEDAL, channel, 0, value));
    if (name == "bend") return (row >> channel >> value) && ok(p4my_event(P4MY_BEND, channel, 0, value));
    if (name == "panic") return ok(p4my_event(P4MY_PANIC, 0, 0, 0));
    if (name == "edit") return (row >> id >> a) && ok(p4my_override(P4myParam(id), a));
    if (name == "echo") return (row >> a >> b >> c) && ok(p4my_echo(a, b, c));
    return false;
}

int render(const char* input, const char* output) {
    std::ifstream events(input);
    std::ofstream audio(output, std::ios::binary);
    unsigned blocks;
    if (!(events >> blocks) || blocks == 0 || blocks > 10000 || !audio || !ok(p4my_begin())) return 1;
    std::string line;
    std::getline(events, line);
    auto read_event = [&]() {
        while (std::getline(events, line)) if (!line.empty()) return true;
        line.clear();
        return false;
    };
    const auto count = p4my_profile(P4MY_FRAMES) * p4my_profile(P4MY_CHANNELS);
    std::vector<int16_t> pcm(count);
    std::vector<char> bytes(count * 2);
    read_event();
    std::cout.precision(9);
    for (unsigned block = 0; block < blocks; ++block) {
        while (!line.empty()) {
            std::istringstream row(line);
            unsigned when;
            std::string name, extra;
            if (!(row >> when >> name) || when < block || when >= blocks) return 1;
            if (when > block) break;
            if (!command(row, name) || row >> extra) {
                std::cerr << "Invalid event " << line << '\n';
                return 1;
            }
            read_event();
        }
        if (!ok(p4my_render(pcm.data(), count))) return 1;
        for (size_t i = 0; i < count; ++i) {
            const uint16_t s = uint16_t(pcm[i]);
            bytes[2 * i] = char(s & 0xff);
            bytes[2 * i + 1] = char(s >> 8);
        }
        if (!audio.write(bytes.data(), bytes.size())) return 1;
        std::cout << "{\"state\":[";
        for (int key = P4MY_ID; key <= P4MY_OOM; ++key)
            std::cout << (key ? "," : "") << p4my_state(P4myState(key));
        std::cout << "],\"effective\":[";
        const char* comma = "";
        for (const auto id : {P4MY_CUTOFF, P4MY_OP_LEVEL_1, P4MY_OP_RATIO_1}) {
            float value;
            std::cout << comma;
            if (p4my_effective(id, &value) == P4MY_OK) std::cout << value;
            else std::cout << "null";
            comma = ",";
        }
        std::cout << "]}\n";
    }
    audio.flush();
    audio.close();
    const bool ended = ok(p4my_end());
    return !(audio && std::cout && ended);
}

bool lifecycle_check() {
    int16_t sample;
    return p4my_render(&sample, 1) == P4MY_STATE && p4my_end() == P4MY_STATE &&
        p4my_begin() == P4MY_OK && p4my_begin() == P4MY_STATE &&
        p4my_patch_id(p4my_profile(P4MY_PATCH_COUNT)) == -1 &&
        p4my_load(65536) == P4MY_UNAVAILABLE && p4my_render(nullptr, 0) == P4MY_ARGUMENT &&
        p4my_event(P4MY_ON, 16, 60, 100) == P4MY_ARGUMENT &&
        p4my_event(P4MY_BEND, 0, 0, 8192) == P4MY_ARGUMENT &&
        p4my_override(P4MY_CUTOFF, 0) == P4MY_ARGUMENT &&
        p4my_override(P4MY_CUTOFF, 500) == P4MY_UNAVAILABLE &&
        p4my_load(0) == P4MY_OK && p4my_event(P4MY_ON, 0, 60, 100) == P4MY_OK &&
        p4my_end() == P4MY_OK && p4my_begin() == P4MY_OK &&
        p4my_state(P4MY_ACTIVE) == 0 && p4my_state(P4MY_ID) == 128 && p4my_end() == P4MY_OK;
}
} // namespace

int main(int argc, char** argv) {
    const std::string action = argc >= 2 ? argv[1] : "";
    if (argc == 2 && action == "manifest") {
        return !manifest();
    }
    if (argc == 2 && action == "check") return !lifecycle_check();
    if (argc == 4 && action == "render") return render(argv[2], argv[3]);
    if (argc == 4 && (action == "encode" || action == "decode")) {
        const std::string type = argv[2];
        if (type != "juno" && type != "fm") return 1;
        const unsigned family = type == "juno" ? 1 : 0;
        std::vector<uint8_t> record(p4my_profile(P4MY_V2_BYTES));
        const auto size = std::streamsize(record.size());
        if (action == "encode") {
            if (!ok(p4my_encode_probe(family, record.data(), record.size()))) return 1;
            std::ofstream out(argv[3], std::ios::binary);
            out.write(reinterpret_cast<const char*>(record.data()), size);
            out.close();
            return !out;
        }
        std::ifstream in(argv[3], std::ios::binary);
        if (!in.read(reinterpret_cast<char*>(record.data()), size) || in.peek() != EOF) return 1;
        const auto result = p4my_decode_probe(family, record.data(), record.size());
        return result == P4MY_RECORD ? 2 : !ok(result);
    }
    std::cerr << "Usage: p4my_offline manifest | check | render EVENTS PCM | encode/decode juno/fm RECORD\n";
    return 1;
}
