#pragma once
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#include "commands.h"
#include "midi_control_events.h"
#include <cstddef>
#ifdef SMKP4_SOUND_EDITOR
#include "arpeggiator.h"
#endif
namespace smk::p4::amy {
// USB client task is the sole producer. The AMY owner consumes this mailbox;
// the UI retains its own SPSC Commands. Never share a producer endpoint.
class UsbInput {
public:
    struct Trace { uint32_t timestamp_ms=0; uint8_t packet[4]{}; uint8_t valid_bytes=0; };
    void enableTrace() { trace_enabled_=true; } // Before starting the USB task.
    void enableControls() { controls_enabled_=true; } // Before starting the USB task.
    void setLegacyProfile(bool enabled) {
        legacy_profile_.store(enabled, std::memory_order_release);
        commands.panic();
    }
#ifdef CONFIG_SMKP4_GRANULAR_G3
    void setGrainActive(bool active) { grain_active_.store(active, std::memory_order_release); }
    void setGrainPads(bool controls) { grain_profile_.store(controls, std::memory_order_release); }
#endif
    void identifyDevice(uint16_t vendor, uint16_t product) {
        // Called by the USB producer after claiming the interface, before receiving packets.
        smk25_.store(vendor==0x4353 && product==0x4b4d,std::memory_order_release);
        musical_pads_=control_pads_=0;
#ifdef CONFIG_SMKP4_GRANULAR_G3
        grain_pads_ = 0;
#endif
        stop_pressed_=false;
#ifdef SMKP4_SOUND_EDITOR
        play_pressed_=false;
#endif
    }
    bool isSmk25() const { return smk25_.load(std::memory_order_acquire); }
    bool popControl(MidiControlEvent& event) { return controls_.pop(event); }
    uint32_t controlDrops() const { return controls_.dropped(); }
    uint32_t deviceGeneration() const { return device_generation_.load(std::memory_order_acquire); }
    bool currentControl(const MidiControlEvent& event) const {
        return event.device_generation==deviceGeneration() &&
            event.command_generation==commands.generation();
    }
    bool popTrace(Trace& t) { // Diagnostics/UI is the only reader.
        const auto r=trace_read_.load(std::memory_order_relaxed);
        if(r==trace_write_.load(std::memory_order_acquire)) return false;
        t=trace_[r%kCommandCapacity]; trace_read_.store(r+1,std::memory_order_release); return true;
    }
    CommandQueue<kUsbCommandCapacity> commands;
    bool packet(const uint8_t* p,uint32_t now_ms) {
        if(p[0]>>4) return true; // This application routes only virtual cable 0.
        const unsigned cin=p[0]&15, status=p[1]>>4;
        if(cin>=8 && cin<=14 && (cin!=status || p[2]>=128 ||
            (cin!=12 && cin!=13 && p[3]>=128))) return false;
        if(cin==15 && p[1]<0xf8) return false;
        Command c{}; c.channel=p[1]&15; c.timestamp_ms=now_ms;
        if(cin==8 || cin==9) {
            c.type=cin==8 || !p[3]?CommandType::NoteOff:CommandType::NoteOn;
            c.id=p[2]; c.value=p[3];
            if (c.channel==9 && c.id>=36 && c.id<=51 && isSmk25()) {
                const auto mask=uint16_t(1u<<(c.id-36));
                const bool on=c.type==CommandType::NoteOn;
                bool legacy = legacyEnabled();
#ifdef CONFIG_SMKP4_GRANULAR_G3
                const bool grain_active = grain_active_.load(std::memory_order_acquire);
                const bool grain_control = controls_enabled_ && grain_active && c.id >= 44 &&
                    grain_profile_.load(std::memory_order_acquire);
                if ((grain_pads_ & mask) || (on && grain_control && !((musical_pads_ | control_pads_) & mask))) {
                    if (on && !(grain_pads_ & mask)) {
                        grain_pads_ |= mask;
                        publishControl(c, MidiControlKind::GrainPadOn);
                    } else if (!on) {
                        grain_pads_ &= uint16_t(~mask);
                        publishControl(c, MidiControlKind::GrainPadOff);
                    }
                    ++events;
                    return true;
                }
                legacy = legacy && !grain_active;
#endif
                const bool control=(control_pads_&mask) ||
                    (!(musical_pads_&mask) && legacy);
                if (control) {
#ifdef SMKP4_SOUND_EDITOR
                    if(on && c.id==47 && !(control_pads_&mask) && legacy)
                        publishArp(c,arp::Action::Toggle);
#endif
                    if (on) control_pads_|=mask;
                    else control_pads_&=uint16_t(~mask);
                    publishControl(c, on ? MidiControlKind::PadOn : MidiControlKind::PadOff);
                    ++events;
                    return true;
                }
                if (on) musical_pads_|=mask;
                else musical_pads_&=uint16_t(~mask);
            }
        } else if(cin==11) {
            c.id=p[2]; c.value=p[3];
            if (legacyEnabled() && c.channel==0 && (c.id==114 || c.id==115 || c.id==117)) {
                if (c.id==115) {
                    const bool pressed=c.value!=0;
                    if (pressed && !stop_pressed_) {
                        commands.panic();
#ifdef SMKP4_SOUND_EDITOR
                        publishArp(c,arp::Action::Stop);
#endif
                    }
                    stop_pressed_=pressed;
                }
#ifdef SMKP4_SOUND_EDITOR
                if(c.id==114) {
                    const bool pressed=c.value!=0;
                    if(pressed && !play_pressed_) publishArp(c,arp::Action::Play);
                    play_pressed_=pressed;
                }
#endif
                publishControl(c,MidiControlKind::Transport);
            } else if (observableController(p[2])) {
                publishControl(c,MidiControlKind::CC);
            }
            if(!musicalController(p[2])) { ++events; return true; }
            c.type=CommandType::Control; c.id=p[2]; c.value=p[3];
        } else if(cin==14) {
            c.type=CommandType::Bend; c.id=uint16_t(p[2])|(uint16_t(p[3])<<7);
        } else if(cin==15 && p[1]==0xff) { commands.panic(); return true; }
        else return true; // Unsupported pressure/program/SysEx/clock: no routing.
        // On a lost release/pedal edge invalidate the USB source, including
        // older queued gates, without affecting Touch. Continuous controls
        // and new gates may be dropped safely without canceling held notes.
        if(c.type==CommandType::NoteOn) note_on_events.fetch_add(1,std::memory_order_relaxed);
        if(!commands.push(c)) {
            if(c.type==CommandType::NoteOff || (c.type==CommandType::NoteOn && !c.value) ||
               (c.type==CommandType::Control && (c.id==64 || c.id==120 || c.id==123))) commands.panic();
            ++dropped;
        }
        ++events; return true;
    }
    bool transfer(const uint8_t* data,size_t size,uint32_t now_ms) {
        if(!data && size) { ++parse_errors; commands.panic(); return false; }
        // The Host bounds transfers to its allocated buffer (at most 512 B).
        // Capture before filtering, including a trailing partial packet, so
        // rejected real traffic is visible without publishing any of its notes.
        if(trace_enabled_) for(size_t i=0;i<size;i+=4) {
            const auto w=trace_write_.load(std::memory_order_relaxed);
            if(w-trace_read_.load(std::memory_order_acquire)<kCommandCapacity) {
                auto& t=trace_[w%kCommandCapacity]; t.timestamp_ms=now_ms;
                t.valid_bytes=static_cast<uint8_t>(size-i<4?size-i:4);
                for(unsigned j=0;j<4;++j) t.packet[j]=j<t.valid_bytes?data[i+j]:0;
                trace_write_.store(w+1,std::memory_order_release);
            } else ++trace_dropped;
        }
        if(size%4) { ++parse_errors; commands.panic(); return false; }
        // Reject a malformed transfer before publishing any of its notes.
        for(size_t i=0;i<size;i+=4) {
            const auto* p=data+i; const unsigned cin=p[0]&15;
            // Valid multiport devices may duplicate keyboard traffic on other
            // virtual cables. Keep their identities separate: trace/count and
            // ignore unselected cables, without canceling cable 0 or reopening
            // the device. Never merge them into the musical voice ownership.
            if(p[0]>>4) { ++ignored_cable_packets; continue; }
            if((cin>=8 && cin<=14 &&
                ((p[1]>>4)!=cin || p[2]>=128 || (cin!=12 && cin!=13 && p[3]>=128))) ||
                (cin==15 && p[1]<0xf8)) {
                ++parse_errors; commands.panic(); return false;
            }
        }
        for(size_t i=0;i<size;i+=4) {
            packet(data+i,now_ms);
        }
        return true;
    }
    void disconnect() {
        smk25_.store(false,std::memory_order_release);
        device_generation_.fetch_add(1,std::memory_order_acq_rel);
        commands.panic();
    }
    std::atomic<uint32_t> events{0},dropped{0},parse_errors{0},ignored_cable_packets{0};
    std::atomic<uint32_t> note_on_events{0};
    std::atomic<uint32_t> trace_dropped{0};
private:
#ifdef SMKP4_SOUND_EDITOR
    void publishArp(Command c,arp::Action action) {
        const auto generation=commands.generation();
        c.type=CommandType::Arp;c.id=uint16_t(action);c.token=commands.nextToken();
        c.version=arp::kProtocolVersion;
        if(!commands.pushForGeneration(c,generation)) ++dropped;
    }
    bool play_pressed_=false;
#endif
    bool legacyEnabled() const {
        return controls_enabled_ && legacy_profile_.load(std::memory_order_acquire) && isSmk25();
    }
    void publishControl(const Command& c, MidiControlKind kind) {
        if(controls_enabled_)
            controls_.push({c.timestamp_ms,deviceGeneration(),commands.generation(),0,
                            c.channel,uint8_t(c.id),uint8_t(c.value),kind});
    }
    std::atomic<bool> smk25_{false}, legacy_profile_{false};
    uint16_t musical_pads_=0, control_pads_=0; // USB producer only.
#ifdef CONFIG_SMKP4_GRANULAR_G3
    std::atomic<bool> grain_active_{false}, grain_profile_{false};
    uint16_t grain_pads_ = 0; // USB producer only; latch each pad until its release.
#endif
    bool stop_pressed_=false;
    bool trace_enabled_=false;
    bool controls_enabled_=false;
    MidiControlEvents controls_;
    std::atomic<uint32_t> device_generation_{1};
    Trace trace_[kCommandCapacity]{};
    std::atomic<uint32_t> trace_read_{0},trace_write_{0};
};
}
