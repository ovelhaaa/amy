#include "control.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

using namespace lab;

int main(int argc, char** argv) {
    if (argc != 11) {
        std::cerr << "grain_native PCM_IN PCM_OUT EVENTS RATE SOURCE_RATE CHANNELS ROOT POOL EMITTERS FRAMES\n";
        return 2;
    }
    unsigned args[7];
    for (unsigned i = 0; i < 7; ++i) {
        char* end;
        const auto v = std::strtoul(argv[i + 4], &end, 10);
        if (!*argv[i + 4] || *end || v > 34560000) return 2;
        args[i] = unsigned(v);
    }
    const auto [rate, source_rate, channels, root, pool, voices, total] = args;
    std::ifstream infile(argv[1], std::ios::binary | std::ios::ate), events(argv[3]);
    std::ofstream outfile(argv[2], std::ios::binary);
    const auto bytes = infile.tellg();
    if (!events || !outfile || bytes <= 0 || bytes > 11520000 ||
        (channels != 1 && channels != 2) || root > 127 || bytes % (2 * channels)) return 2;
    std::vector<int16_t> pcm(size_t(bytes) / 2);
    infile.seekg(0);
    if (!infile.read(reinterpret_cast<char*>(pcm.data()), bytes)) return 2;
    Engine engine;
    if (!engine.begin(rate, pool, voices) || !engine.bind({pcm.data(), uint32_t(pcm.size() / channels),
            source_rate, 0, uint8_t(channels), uint8_t(root)})) return 2;

    const unsigned sustain_start = total / 3, sustain_end = total * 2 / 3, sustain_window = rate / 10;
    std::vector<double> times;
    double ll = 0, rr = 0, lr = 0;
    double previous_l = 0, previous_r = 0, max_step = 0, sustain_power = 0;
    std::vector<double> sustain_rms;
    unsigned sustain_count = 0;
    unsigned position = 0;
    float output[512];
    auto advance = [&](unsigned target) {
        while (position < target) {
            const auto count = std::min(256u, target - position);
            const auto start = std::chrono::steady_clock::now();
            engine.render(output, count);
            const auto elapsed = std::chrono::steady_clock::now() - start;
            times.push_back(std::chrono::duration<double, std::micro>(elapsed).count());
            for (unsigned i = 0; i < count; ++i) {
                const double l = output[i * 2], r = output[i * 2 + 1];
                ll += l * l; rr += r * r; lr += l * r;
                if (position + i >= sustain_start && position + i < sustain_end) {
                    sustain_power += (l * l + r * r) * .5;
                    if (++sustain_count == sustain_window) {
                        sustain_rms.push_back(std::sqrt(sustain_power / sustain_count));
                        sustain_power = 0;
                        sustain_count = 0;
                    }
                }
                max_step = std::max({max_step, std::abs(l - previous_l), std::abs(r - previous_r)});
                previous_l = l; previous_r = r;
            }
            outfile.write(reinterpret_cast<const char*>(output), count * 2 * sizeof(float));
            position += count;
        }
    };
    auto checkpoint = [&] {
        double values[lab::kSnapshotSize];
        const auto count = lab::state(engine, values);
        std::cout << '[';
        for (unsigned i = 0; i < count; ++i) std::cout << (i ? "," : "") << values[i];
        std::cout << ']';
    };
    bool first = true;
    std::cout << std::setprecision(17) << "{\"checkpoints\":[";
    std::string line;
    while (std::getline(events, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream input(line);
        unsigned at, id, channel, pitch, velocity, end;
        float value;
        int bend;
        std::string command;
        if (!(input >> at >> command) || at < position || at > total) return 2;
        advance(at);
        if (command == "param" && input >> id >> value && lab::parameter(engine, id, value)) {}
        else if (command == "seed" && input >> id) engine.seed(id);
        else if (command == "on" && input >> id >> channel >> pitch >> velocity &&
                 channel < 16 && pitch < 128 && velocity < 128) engine.note(id, channel, pitch, velocity);
        else if (command == "off" && input >> id) engine.off(id);
        else if (command == "bend" && input >> id >> bend && bend >= -8192 && bend <= 8191) engine.bend(id, bend);
        else if (command == "bend_channel" && input >> channel >> bend && channel < 16 &&
                 bend >= -8192 && bend <= 8191) engine.bendChannel(channel, bend);
        else if (command == "sustain" && input >> channel >> id && channel < 16 && id < 2) engine.sustain(channel, id);
        else if (command == "region" && input >> id >> end && engine.region(id, end)) {}
        else if (command == "panic") engine.panic();
        else if (command == "state") {
            if (!first) std::cout << ',';
            first = false;
            checkpoint();
        } else {
            std::cerr << "Invalid event: " << line << '\n';
            return 2;
        }
        if (input >> command) return 2;
    }
    advance(total);
    if (!first) std::cout << ',';
    checkpoint();
    if (!outfile || !total || times.empty()) return 2;
    double mean = 0;
    for (auto us : times) mean += us / times.size();
    std::sort(times.begin(), times.end());
    auto percentile = [&](double p) { return times[size_t(std::ceil(p * times.size())) - 1]; };
    const auto active = double(engine.metrics().grain_frames) / total;
    const auto rms = std::sqrt((ll + rr) / (2 * total));
    double sustain_min = 0, sustain_max = 0;
    if (!sustain_rms.empty()) {
        const auto bounds = std::minmax_element(sustain_rms.begin(), sustain_rms.end());
        sustain_min = *bounds.first;
        sustain_max = *bounds.second;
    }
    std::cout << "],\"benchmark\":{\"mean_us\":" << mean << ",\"p95_us\":" << percentile(.95)
              << ",\"p99_us\":" << percentile(.99) << ",\"max_us\":" << times.back()
              << ",\"active_average\":" << active << ",\"us_per_active_grain\":" << (active ? mean / active : 0)
              << ",\"engine_bytes\":" << sizeof(engine) << ",\"blocks\":" << times.size()
              << ",\"stereo_rms\":" << rms
              << ",\"crest_factor\":" << (rms ? engine.metrics().peak / rms : 0)
              << ",\"sustain_rms_min\":" << sustain_min << ",\"sustain_rms_max\":" << sustain_max
              << ",\"mono_rms\":" << std::sqrt(std::max(0., (ll + rr + 2 * lr) / (4 * total)))
              << ",\"max_adjacent_delta\":" << max_step
              << ",\"lr_cosine\":" << (ll && rr ? lr / std::sqrt(ll * rr) : 0) << "}}\n";
}
