#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
#include "sample_midi.h"
#if defined(CONFIG_SMKP4_GRANULAR_G3) && defined(CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W)
#include "sample_library.h"
#endif
#endif
#include "ui_blueprint_performance_adapter.h"
#include "performance_factory_routes.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace smk::p4 {
using namespace ui;
namespace {
constexpr const char* kArpIds[]{"arp.enable","arp.direction","arp.rate","arp.octaves",
    "arp.gate_pct","arp.swing_pct","arp.latch","perf.bpm"};
int arpIndex(const char* id) {
    if(id && std::strcmp(id,"arp.bpm")==0) return int(arp::Action::Bpm);
    if(id) for(unsigned i=0;i<8;++i) if(std::strcmp(id,kArpIds[i])==0) return int(i);
    return -1;
}
constexpr const char* kHarmonyIds[]={"harmony.scale_enable","harmony.chord_enable","harmony.apply_touch",
    "harmony.root_note","harmony.scale_type","harmony.quant_mode","harmony.chord_type",
    "harmony.inversion","harmony.voicing","harmony.spread","harmony.usb_channel","harmony.preset"};
int harmonyIndex(const char* id){if(id)for(unsigned i=0;i<12;++i)if(std::strcmp(id,kHarmonyIds[i])==0)return int(i);return -1;}
bool eq(const char* a,const char* b) { return a && std::strcmp(a,b)==0; }
bool isFxId(const char* id) {
    return eq(id,"fx.chorus.mode") || eq(id,"fx.chorus.depth") ||
           eq(id,"fx.delay.time_ms") || eq(id,"fx.delay.mode") || eq(id,"fx.delay.division") ||
           eq(id,"fx.delay.feedback") || eq(id,"fx.delay.mix") ||
           eq(id,"fx.reverb.size") || eq(id,"fx.reverb.mix") || eq(id,"fx.master_tone") || eq(id,"fx.eq.low_db") ||
           eq(id,"fx.eq.mid_db") || eq(id,"fx.eq.high_db") || eq(id,"fx.bypass_all");
}
}
UiBlueprintPerformanceAdapter::UiBlueprintPerformanceAdapter(PerformanceBackend& backend):backend_(backend) {
    meters_.is_simulated=false; // No amplitude measurement available: meters stay zero/N/A.
    auto& d=model_.diagnostics();
    d={}; d.is_demo_mode=false; d.firmware_version="SMK-P4 LIBRARY 0.7"; d.max_voices=backend_.voiceCapacity();
#if defined(SMKP4_UNIFIED_ENGINE) || defined(CONFIG_SMKP4_UNIFIED_ENGINE)
    d.firmware_version="SMK-P4 UNIFIED 0.8 CANDIDATE";
#if defined(SMKP4_HARMONY) || defined(CONFIG_SMKP4_HARMONY)
    d.firmware_version="SMK-P4 HARMONY 0.9 EXPERIMENTAL";
#if defined(SMKP4_FULL_FACTORY_LIBRARY) || defined(CONFIG_SMKP4_FULL_FACTORY_LIBRARY)
    d.firmware_version="SMK-P4 FACTORY 0.10 EXPERIMENTAL";
#endif
#endif
#endif
#if defined(SMKP4_SOUND_EDITOR) || defined(CONFIG_SMKP4_SOUND_EDITOR)
    d.firmware_version="SMK-P4 PERFORMANCE 0.15.1";
#endif
    d.amy_status="WAIT SNAPSHOT"; d.i2s_status="NOT LIVE"; d.usb_status="DISCONNECTED";
    model_.setBool("harmony.scale_enable",false);
    model_.setBool("harmony.chord_enable",false);
    syncHarmony({});
    model_.setInt("fx.chorus.mode",0);
    model_.setFloat("fx.chorus.depth",0.0f);
    model_.setFloat("fx.delay.time_ms",350.0f);
    model_.setFloat("fx.delay.feedback",40.0f);
    model_.setFloat("fx.delay.mix",0.0f);
    model_.setFloat("fx.reverb.size",70.0f);
    model_.setFloat("fx.reverb.mix",0.0f);
    model_.setFloat("fx.master_tone",0.0f);
    model_.setFloat("fx.eq.low_db",0.0f);
    model_.setFloat("fx.eq.mid_db",0.0f);
    model_.setFloat("fx.eq.high_db",0.0f);
    model_.setBool("fx.bypass_all",false);
    model_.setNotice("WAIT OWNER SNAPSHOT; TOUCH LEASE 10s");
}
UiCommandResult UiBlueprintPerformanceAdapter::result(UiCommandState state,const char* id,const char* notice,uint32_t token) {
    if(state==UiCommandState::Requested && id) resetPickup(id);
    last_state_=state;
    last_token_=token;
    // Retain canonical/static IDs, never a caller-owned temporary string.
    const auto* desc=ParameterRegistry::findById(id);
    last_id_=desc?desc->id:(eq(id,"panic")?"panic":"command");
    model_.setNotice(notice); model_.bumpRevision();
    return {state,token,notice};
}
void UiBlueprintPerformanceAdapter::syncHarmony(harmony::Config c) {
    const int values[]={c.scale_on,c.chord_on,c.touch,c.root,c.scale,c.quant,c.chord,c.inversion,c.open,c.spread,int(c.channel)+1};
    for(unsigned i=0;i<11;++i)model_.setInt(kHarmonyIds[i],values[i]);
}
int UiBlueprintPerformanceAdapter::editIndex(const char* id) const {
    if(eq(id,"filter.cutoff_hz"))return edit::Cutoff;
    if(eq(id,"filter.resonance"))return edit::Resonance;
    if(eq(id,"filter.env_amount"))return edit::FilterEnv;
    if(eq(id,"filter.keytrack"))return edit::FilterKeytrack;
    if(eq(id,"env.amp.attack_ms"))return edit::Attack;
    if(eq(id,"env.amp.release_ms"))return edit::Release;
    if(eq(id,"env.amp.decay_ms"))return edit::Decay;
    if(eq(id,"env.amp.sustain"))return edit::Sustain;
    if(eq(id,"osc.1.level"))return edit::OscLevel;
    if(eq(id,"osc.sub_level"))return edit::SubLevel;
    if(eq(id,"osc.noise_level"))return edit::NoiseLevel;
    if(eq(id,"osc.1.pulse_width"))return edit::PulseWidth;
    if(eq(id,"osc.1.detune_ct"))return edit::Detune;
    if(eq(id,"amp.level"))return edit::PatchLevel;
    if(eq(id,"amp.pan"))return edit::Pan;
    if(eq(id,"amp.vel_sens"))return edit::Velocity;
    if(eq(id,"fm.depth"))return edit::Depth;
    if(eq(id,"fm.algo"))return edit::FmAlgorithm;
    if(eq(id,"fm.feedback"))return edit::FmFeedback;
    if(eq(id,"fm.op.level"))return edit::OpLevel0+int(selected_op_);
    if(eq(id,"fm.op.ratio"))return edit::OpRatio0+int(selected_op_);
    if(eq(id,"fm.op.attack"))return edit::OpAttack0+int(selected_op_);
    if(eq(id,"fm.op.decay"))return edit::OpDecay0+int(selected_op_);
    if(eq(id,"fm.op.vel_sens"))return edit::OpVel0+int(selected_op_);
    if(eq(id,"lfo.1.rate_hz"))return edit::LfoRate;
    if(eq(id,"lfo.1.depth"))return edit::LfoDepth;
    if(eq(id,"lfo.1.wave"))return edit::LfoWave;
    if(eq(id,"lfo.1.dest"))return edit::LfoDest;
    if(eq(id,"mod.slot1.enable"))return edit::ModEnable;
    if(eq(id,"mod.slot1.source"))return edit::ModSource;
    if(eq(id,"mod.slot1.dest"))return edit::ModDest;
    if(eq(id,"mod.slot1.amount"))return edit::ModAmount;
    if(eq(id,"mod.slot1.polarity"))return edit::ModPolarity;
    return -1;
}
UiCommandResult UiBlueprintPerformanceAdapter::requestSoundAction(unsigned action,unsigned slot,const char* name){
    if(pending_edit_.active && pending_edit_.param==edit::FmAlgorithm)
        return result(UiCommandState::Rejected,"editor","ALGORITHM CHANGE PENDING");
    if(!backend_.editAction(action,slot,name)){
        const char* notice = backend_.presetRejectNotice();
        return result(UiCommandState::Rejected,"editor",(notice && notice[0])?notice:"COMMAND REJECTED");
    }
    edit_requested_=true;edit_errors_=backend_.soundEdit()?backend_.soundEdit()->errors:0;edit_id_="editor";
    if(action<=1)resetPickup();
    return result(UiCommandState::Requested,"editor",backend_.editNotice());
}
bool UiBlueprintPerformanceAdapter::routingValues(unsigned id, RoutingValues& values) const {
    using namespace performance;
    if (!routingDestination(id).available) return false;
    const auto* state = backend_.soundEdit();
    values.compare = state->compare;
    if (id < edit::Count) {
        values.manual = state->manual[id];
        values.applied = state->applied[id];
        values.sources = state->performance_sources[id];
        values.legacy = (state->legacy_mask & edit::bit(id)) != 0;
        return true;
    }
    const auto* fx_state = backend_.fxState();
    if (!fx_state) return false;
    using Config = fx::FxConfig;
    static constexpr float Config::* fields[]{
        &Config::chorus_depth, &Config::delay_mix, &Config::delay_feedback, &Config::reverb_mix, &Config::reverb_size,
        &Config::master_tone, &Config::delay_time_ms, &Config::eq_low_db, &Config::eq_mid_db, &Config::eq_high_db
    };
    static_assert(sizeof(fields) / sizeof(*fields) == EqHigh - ChorusDepth + 1);
    const unsigned index = id - ChorusDepth;
    values.manual = backend_.manualFx()->*fields[index];
    values.applied = fx_state->applied.*fields[index];
    values.sources = fx_state->performance_sources[index];
    values.bypass = fx_state->applied.bypass_all;
    values.suspended=id==DelayTime && fx_state->config.delay_mode==fx::DelayMode::Sync;
    if(values.suspended) values.applied=fx_state->delay_dsp_ms;
    return true;
}

bool UiBlueprintPerformanceAdapter::routingSnapshot(RoutingSnapshot& snapshot) const {
    const auto* state = backend_.soundEdit();
    if (!state || !state->available) return false;
    snapshot.routes = performance::activeRoutes(state->performance_routes);
    snapshot.positions = state->performance_macros;
    snapshot.epoch = state->epoch;
    snapshot.generation = backend_.editSnapshotGeneration();
    snapshot.patch = state->patch;
    snapshot.compare = state->compare;
    return true;
}

UiBlueprintPerformanceAdapter::RoutingDestination UiBlueprintPerformanceAdapter::routingDestination(unsigned id) const {
    using namespace performance;
    const auto domain = destinationDomain(id);
    const auto* state = backend_.soundEdit();
    if (!state || !domain.continuous()) return {};
    static constexpr const char* names[]{
        "FILTER / Cutoff", "FILTER / Resonance", "ENV / Attack", "ENV / Release",
        "FM / OP1 Level", "FM / OP2 Level", "FM / OP3 Level", "FM / OP4 Level", "FM / OP5 Level", "FM / OP6 Level",
        "FM / OP1 Ratio", "FM / OP2 Ratio", "FM / OP3 Ratio", "FM / OP4 Ratio", "FM / OP5 Ratio", "FM / OP6 Ratio",
        "FM / Depth", "ENV / Decay", "ENV / Sustain", "FILTER / Envelope", "FILTER / Keytrack",
        "OSC / Main Level", "OSC / Sub Level", "OSC / Noise Level", "OSC / Pulse Width", "OSC / Detune",
        "AMP / Patch Level", "AMP / Pan", "AMP / Velocity", "FM / Feedback",
        "FM / OP1 Attack", "FM / OP2 Attack", "FM / OP3 Attack", "FM / OP4 Attack", "FM / OP5 Attack", "FM / OP6 Attack",
        "FM / OP1 Decay", "FM / OP2 Decay", "FM / OP3 Decay", "FM / OP4 Decay", "FM / OP5 Decay", "FM / OP6 Decay",
        "FM / OP1 Velocity", "FM / OP2 Velocity", "FM / OP3 Velocity", "FM / OP4 Velocity", "FM / OP5 Velocity", "FM / OP6 Velocity",
        "LFO / Rate", "LFO / Depth", "", "", "", "", "", "MOD / Amount", "", "",
        "FX / Chorus Depth", "FX / Delay Mix", "FX / Delay Feedback", "FX / Reverb Mix", "FX / Reverb Size", "FX / Master Tone",
        "FX / Delay Time", "FX / Low EQ", "FX / Mid EQ", "FX / High EQ"
    };
    static_assert(sizeof(names) / sizeof(*names) == EqHigh + 1);
    const char* unit = "native";
    if (id == edit::Cutoff || id == edit::LfoRate) unit = "Hz";
    else if (id == edit::Attack || id == edit::Release || id == edit::Decay || id == DelayTime ||
             (id >= edit::OpAttack0 && id <= edit::OpDecay5)) unit = "ms";
    else if (id == edit::Detune) unit = "cents";
    else if (id >= EqLow) unit = "dB";
    else if (id >= ChorusDepth || id == edit::Depth) unit = "normalized";
    else if (id == edit::Sustain || id == edit::FilterKeytrack || id == edit::FmFeedback ||
             (id >= edit::OscLevel && id <= edit::Velocity && id != edit::Detune && id != edit::Pan) ||
             (id >= edit::OpLevel0 && id <= edit::OpLevel5) ||
             (id >= edit::OpVel0 && id <= edit::OpVel5) || id == edit::LfoDepth || id == edit::ModAmount) unit = "%";
    const auto families = destinationFamilies(id);
    const bool available = (families & familyMask(state->family)) &&
        (id >= edit::Count || (state->available & edit::bit(id)));
    return {names[id], unit, domain.minimum, domain.maximum, families, available};
}

performance::Route UiBlueprintPerformanceAdapter::factoryRoute(unsigned macro, unsigned slot) const {
    if (macro >= performance::kMacroCount || slot >= performance::kRoutesPerMacro) return {};
    return performance::kFactoryRoutes[macro][slot];
}

UiCommandResult UiBlueprintPerformanceAdapter::requestRouting(const RoutingSnapshot& expected,
                                                              const performance::Routes& routes, uint8_t reset_positions) {
    RoutingSnapshot current;
    if (!usable() || !routingSnapshot(current) || current.patch != expected.patch ||
        current.epoch != expected.epoch || current.generation != expected.generation ||
        current.routes != expected.routes || current.compare)
        return result(UiCommandState::Rejected, "routing", "PATCH OR ROUTES CHANGED. REOPEN EDITOR.");
    performance::RouteConfiguration configuration;
    configuration.custom = routes != performance::kFactoryRoutes;
    if (configuration.custom) configuration.routes = routes;
    if (!backend_.setPerformanceRoutes(configuration, reset_positions))
        return result(UiCommandState::Rejected, "routing", "INVALID ROUTES OR OWNER BUSY");
    routing_epoch_ = current.epoch;
    routing_generation_ = current.generation;
    routing_errors_ = backend_.soundEdit()->errors;
    return routing_result_ = result(UiCommandState::Requested, "routing", "WAITING FOR OWNER", backend_.editToken());
}

bool UiBlueprintPerformanceAdapter::legacyOffsets(LegacyOffsets& offsets) const {
    const auto* state = backend_.soundEdit();
    if (!state || !state->available) return false;
    for (unsigned i = 0; i < 3; ++i) offsets.positions[i] = state->macros[i];
    offsets.patch = state->patch;
    offsets.epoch = state->epoch;
    offsets.fm = state->family == 0;
    offsets.compare = state->compare;
    return true;
}
UiCommandResult UiBlueprintPerformanceAdapter::resetLegacyOffsets(const LegacyOffsets& expected) {
    LegacyOffsets current;
    if (!legacyOffsets(current) || current.patch != expected.patch || current.epoch != expected.epoch ||
        std::memcmp(current.positions, expected.positions, sizeof(current.positions)) != 0 ||
        !backend_.resetLegacyOffsets())
        return result(UiCommandState::Rejected, "editor", "LEGACY RESET REJECTED");
    edit_requested_ = true;
    edit_errors_ = backend_.soundEdit()->errors;
    edit_id_ = "editor";
    return result(UiCommandState::Requested, "editor", "LEGACY RESET REQUESTED");
}
ui::PresetOperationStatus UiBlueprintPerformanceAdapter::presetOperationStatus() const {
    const auto s = backend_.presetOperationStatus();
    return { static_cast<ui::PresetOperationState>(s.state), s.action, s.slot, s.message, s.revision };
}
FeatureStatus UiBlueprintPerformanceAdapter::parameterStatus(const char* id) const {
    if(const auto* state=backend_.soundEdit()){
        if(id && std::strncmp(id,"perf.macro.",11)==0 && id[11]>='1' && id[11]<='8' && !id[12])
            return performance::available(unsigned(id[11]-'1'),*state)?FeatureStatus::Available:FeatureStatus::Unavailable;
        if(eq(id,"fm.selected_op"))return state->family==0?FeatureStatus::Available:FeatureStatus::Unavailable;
        const int p=editIndex(id);
        if(p>=0)return (state->available&edit::bit(unsigned(p)))?FeatureStatus::Available:FeatureStatus::Unavailable;
    }
    if(backend_.arpStatus() && (arpIndex(id)>=0 || eq(id,"arp.restart"))) return FeatureStatus::Available;
    if(backend_.harmonyState() && harmonyIndex(id)>=0)return FeatureStatus::Available;
    if(backend_.fxState() && isFxId(id)) {
        if(eq(id,"fx.delay.mode") || eq(id,"fx.delay.division"))
            return backend_.arpStatus()?FeatureStatus::Available:FeatureStatus::Unavailable;
        return FeatureStatus::Available;
    }
    return eq(id,"perf.master_volume") || eq(id,"perf.octave_shift") || eq(id,"perf.patch_id")
        ? FeatureStatus::Available : FeatureStatus::Planned;
}
bool UiBlueprintPerformanceAdapter::isParameterValueSupported(const char* id,int32_t value) const {
    if(eq(id,"fx.chorus.mode"))return value>=0 && value<=5;
    if(eq(id,"fm.algo"))return value>=1 && value<=32;
    if(const auto* state=backend_.soundEdit()){
        if(eq(id,"lfo.1.wave"))return value>=0 && value<=4;
        if(eq(id,"lfo.1.dest"))return value>=0 && value<=3 && (value!=2 || state->family==1);
        if(eq(id,"mod.slot1.source"))return value==0 || value==1;
        if(eq(id,"mod.slot1.dest"))return value==0 || value==1 || (value==3 && state->family==1);
        if(eq(id,"mod.slot1.polarity"))return value>=0 && value<=2;
    }
    if(!backend_.harmonyState())return true;
    if(eq(id,"harmony.chord_type"))return value!=10 && value!=11;
    if(eq(id,"harmony.voicing"))return value<=1;
    if(eq(id,"harmony.inversion") && value==3){const auto c=backend_.harmonyState()->configuration;return c.chord==7 || c.chord==8 || c.chord==9 || c.chord==13;}
    return true;
}
bool UiBlueprintPerformanceAdapter::isParameterEditable(const char* id) const {
    if(const auto* fx=backend_.fxState()) {
        const bool sync=fx->config.delay_mode==fx::DelayMode::Sync;
        if((sync && eq(id,"fx.delay.time_ms")) || (!sync && eq(id,"fx.delay.division"))) return false;
        if(fx->config.chorus_mode==uint8_t(fx::ChorusMode::Off) && eq(id,"fx.chorus.depth")) return false;
    }
    return parameterStatus(id)==FeatureStatus::Available && usable();
}
bool UiBlueprintPerformanceAdapter::isPatchSelectable(uint16_t id) const {
    size_t count=0; const auto* entries=UiModel::catalog(count);
    bool represented=false;
    for(size_t i=0;i<count;++i) if(entries[i].id==id && entries[i].status!=FeatureStatus::Demo) represented=true;
    if(!represented) return false;
    for(uint16_t i=0;i<backend_.patchCount();++i) if(backend_.patchAt(i)==id) {
        PatchInfo info;
        return backend_.patchInfo(i,info,now_ms_) && info.id==id && info.available;
    }
    return false;
}
FeatureStatus UiBlueprintPerformanceAdapter::patchStatus(uint16_t id) const {
#if defined(SMKP4_FULL_FACTORY_LIBRARY) || defined(CONFIG_SMKP4_FULL_FACTORY_LIBRARY)
    return isPatchSelectable(id)?FeatureStatus::Available:FeatureStatus::Unavailable;
#else
    return isPatchSelectable(id)?FeatureStatus::Available:FeatureStatus::Planned;
#endif
}
UiCommandResult UiBlueprintPerformanceAdapter::requestParameterValue(const char* id,const ParameterValue& v) {
    if(v.type==ParameterValueType::String) return result(UiCommandState::Rejected,id,"INVALID VALUE TYPE");
    return requestParameterFloat(id,v.asFloat());
}
UiCommandResult UiBlueprintPerformanceAdapter::requestParameterFloat(const char* id,float v) {
    if(backend_.soundEdit() && editIndex(id)>=0){
        if(pending_edit_.active && pending_edit_.param==edit::FmAlgorithm)
            return result(UiCommandState::Rejected,id,"ALGORITHM CHANGE PENDING");
        const uint32_t generation=backend_.editGeneration();
        if(!usable() || !backend_.editParameter(unsigned(editIndex(id)),v)) {
            const char* notice = backend_.editNotice();
            return result(UiCommandState::Rejected,id,(notice && notice[0])?notice:"EDIT REJECTED; SEE CONFIRMED VALUE");
        }
        edit_requested_=true;edit_errors_=backend_.soundEdit()->errors;edit_id_=ParameterRegistry::findById(id)->id;
        pending_edit_.active = true;
        pending_edit_.param = unsigned(editIndex(id));
        pending_edit_.requested_value = v;
        pending_edit_.token = backend_.editToken();
        pending_edit_.patch_id = static_cast<uint16_t>(model_.getInt("perf.patch_id", 0));
        pending_edit_.requested_ms = now_ms_;
        pending_edit_.initial_errors = backend_.soundEdit()->errors;
        pending_edit_.generation = generation;
        const char* req_notice = (pending_edit_.param == edit::FmAlgorithm) ? "ALGORITHM REQUESTED; WAIT OWNER" : "EDIT REQUESTED; WAIT OWNER";
        const auto request=result(UiCommandState::Requested,id,req_notice,pending_edit_.token);
        if(pending_edit_.param==edit::FmAlgorithm) fm_algorithm_result_=request;
        return request;
    }
    if(backend_.fxState() && isFxId(id)){
        if(!usable())return result(UiCommandState::Rejected,id,"ENGINE/SNAPSHOT UNAVAILABLE");
        const auto* initial = backend_.fxState();
        fx_initial_errors_ = initial ? initial->errors : 0;
        fx_initial_rejected_ = initial ? initial->rejected : 0;
        if(!backend_.setFxParameter(id,v,now_ms_))return result(UiCommandState::Rejected,id,"FX REJECTED; SEE CONFIRMED VALUE");
        fx_requested_=true;
        fx_requested_ms_=now_ms_;
        fx_pending_token_=backend_.fxToken();
        const auto* desc=ParameterRegistry::findById(id);
        fx_id_=desc?desc->id:"fx";
        return result(UiCommandState::Requested,id,"FX REQUESTED; WAIT OWNER",fx_pending_token_);
    }
    if(!std::isfinite(v) || v < -32768 || v > 65535) return result(UiCommandState::Rejected,id,"INVALID VALUE");
    return requestParameterInt(id,static_cast<int32_t>(std::lround(v)));
}
UiCommandResult UiBlueprintPerformanceAdapter::requestParameterBool(const char* id,bool v) {
    return requestParameterInt(id,v?1:0);
}
UiCommandResult UiBlueprintPerformanceAdapter::requestParameterInt(const char* id,int32_t v) {
    if(backend_.soundEdit() && editIndex(id)>=0){
        if(!isParameterValueSupported(id,v))return result(UiCommandState::Rejected,id,"EDIT REJECTED; UNSUPPORTED VALUE");
        return requestParameterFloat(id,float(v));
    }
    if(backend_.fxState() && isFxId(id)){
        if(!isParameterValueSupported(id,v))return result(UiCommandState::Rejected,id,"FX REJECTED; UNSUPPORTED VALUE");
        return requestParameterFloat(id,float(v));
    }
    if(backend_.soundEdit() && eq(id,"fm.selected_op")){
        if(v<1 || v>6 || backend_.soundEdit()->family!=0)return result(UiCommandState::Rejected,id,"OPERATOR UNAVAILABLE");
        selected_op_=unsigned(v-1);model_.setInt(id,v);
        resetPickup();
        const auto* edit=backend_.soundEdit();
        model_.setFloat("fm.op.level",edit->applied[edit::OpLevel0+selected_op_]);
        model_.setFloat("fm.op.ratio",edit->applied[edit::OpRatio0+selected_op_]);
        model_.setFloat("fm.op.attack",edit->applied[edit::OpAttack0+selected_op_]);
        model_.setFloat("fm.op.decay",edit->applied[edit::OpDecay0+selected_op_]);
        model_.setFloat("fm.op.vel_sens",edit->applied[edit::OpVel0+selected_op_]);
        return result(UiCommandState::Confirmed,id,"OPERATOR SELECTED; LOCAL MAP VERIFIED");
    }
    if(parameterStatus(id)!=FeatureStatus::Available) return result(UiCommandState::Unsupported,id,"PLANNED; NO DSP COMMAND");
    if(!usable()) return result(UiCommandState::Rejected,id,"ENGINE/SNAPSHOT UNAVAILABLE");
    if(backend_.soundEdit() && std::strncmp(id,"perf.macro.",11)==0){
        if(pending_edit_.active && pending_edit_.param==edit::FmAlgorithm)
            return result(UiCommandState::Rejected,id,"ALGORITHM CHANGE PENDING");
        const unsigned m=unsigned(id[11]-'1');
        if(v<0 || v>127 || !backend_.setMacro(uint8_t(m),uint8_t(v),now_ms_))return result(UiCommandState::Rejected,id,"MACRO REJECTED");
        edit_requested_=true;edit_errors_=backend_.soundEdit()->errors;edit_id_=ParameterRegistry::findById(id)->id;
        pending_edit_={};
        pending_edit_.active=true;
        pending_edit_.param=edit::Count;
        pending_edit_.patch_id=backend_.state().patch_id;
        pending_edit_.token=backend_.editToken();
        pending_edit_.generation=backend_.editGeneration();
        pending_edit_.requested_ms=now_ms_;
        return result(UiCommandState::Requested,id,"MACRO REQUESTED; WAIT OWNER",pending_edit_.token);
    }
    if(eq(id,"arp.restart") && backend_.arpStatus() && (v==0 || v==1))
        return submitArp(arp::Action::Restart,uint8_t(v),"arp.restart");
    const int ai=arpIndex(id);
    if(ai>=0 && backend_.arpStatus()) {
        const auto* desc=ParameterRegistry::findById(id);
        if(v<desc->minimum || v>desc->maximum) {
            arp_notice_="ARP VALUE OUT OF RANGE";
            return result(UiCommandState::Rejected,id,arp_notice_);
        }
        return submitArp(arp::Action(ai),uint8_t(v),kArpIds[ai]);
    }
    const int hi=harmonyIndex(id);
    if(hi>=0 && backend_.harmonyState()) {
        if(harmony_pending_)return result(UiCommandState::Rejected,id,"HARMONY WAIT OWNER");
        auto c=backend_.harmonyState()->configuration;
        if(v<0 || v>127)return result(UiCommandState::Rejected,id,"HARMONY OUT OF RANGE");
        switch(hi){
            case 0:if(v>1)break;c.scale_on=v;goto submit;
            case 1:if(v>1)break;c.chord_on=v;goto submit;
            case 2:if(v>1)break;c.touch=v;goto submit;
            case 3:if(v>11)break;c.root=v;goto submit;
            case 4:if(v>10)break;c.scale=v;goto submit;
            case 5:if(v>5)break;c.quant=v;goto submit;
            case 6:if(v>13)break;c.chord=v;goto submit;
            case 7:if(v>3)break;c.inversion=v;goto submit;
            case 8:if(v>1)break;c.open=v;goto submit;
            case 9:if(v>2)break;c.spread=v;goto submit;
            case 10:if(v<1 || v>16)break;c.channel=v-1;goto submit;
            case 11:if(v>4)break;c=harmony::preset(v,c);goto submit;
        }
        return result(UiCommandState::Rejected,id,"HARMONY VALUE PLANNED/INVALID");
submit:
        if(!harmony::valid(c) || !backend_.setHarmony(c,now_ms_))return result(UiCommandState::Rejected,id,"HARMONY INCOMPATIBLE/REJECTED");
        harmony_id_=kHarmonyIds[hi];
        if(hi==11)harmony_preset_=v;
        requested_harmony_=c;harmony_pending_=true;harmony_requested_ms_=now_ms_;
        harmony_revision_=backend_.harmonyState()->revision;
        return result(UiCommandState::Requested,id,"HARMONY REQUESTED; WAIT OWNER");
    }
    if(eq(id,"perf.octave_shift")) {
        if(v < -2 || v > 2) return result(UiCommandState::Rejected,id,"OCTAVE OUT OF RANGE");
        releaseAllUiNotes(); // Old releases cannot terminate the next octave generation.
        model_.setInt(id,v);
        return result(UiCommandState::Confirmed,id,"OCTAVE INPUT UPDATED; TOUCH RELEASED");
    }
    if(eq(id,"perf.patch_id")) {
        if(v<0 || v>65535) return result(UiCommandState::Rejected,id,"PATCH OUT OF RANGE");
        return requestSelectPatch(static_cast<uint16_t>(v));
    }
    if(v<0 || v>127) return result(UiCommandState::Rejected,id,"MASTER OUT OF RANGE");
    if(!backend_.setMaster(static_cast<uint8_t>(v),now_ms_)) return result(UiCommandState::Rejected,id,"MASTER REJECTED");
    master_={true,static_cast<uint16_t>(v),backend_.stateRevision(),now_ms_};
    return result(UiCommandState::Requested,id,"MASTER REQUESTED; WAIT SNAPSHOT");
}
UiCommandResult UiBlueprintPerformanceAdapter::requestSelectPatch(uint16_t id,uint8_t layer) {
    return requestSelectPatch(id, layer, perf_lock::kDefaultLockMask);
}
UiCommandResult UiBlueprintPerformanceAdapter::requestSelectPatch(uint16_t id,uint8_t layer,uint8_t preserve_mask) {
    if(layer || !isPatchSelectable(id)) return result(UiCommandState::Unsupported,"perf.patch_id","PATCH/LAYER UNAVAILABLE");
    if(!usable()) return result(UiCommandState::Rejected,"perf.patch_id","ENGINE/SNAPSHOT UNAVAILABLE");
    if (isBusy()) return result(UiCommandState::Rejected,"perf.patch_id","PATCH REJECTED; ENGINE BUSY");
    if (patchNeedsDiscardConfirmation())
        return result(UiCommandState::Rejected,"perf.patch_id","UNSAVED CHANGES. CONFIRM DISCARD IN PATCH SELECTOR.");
    releaseAllUiNotes();
    if(!backend_.setPatch(id,now_ms_,preserve_mask)) return result(UiCommandState::Rejected,"perf.patch_id","PATCH REJECTED; NOTES CANCELED");
    patch_={true,id,backend_.patchRevision(),now_ms_};
    patch_failure_revision_=backend_.patchFailureRevision();
    return patch_result_=result(UiCommandState::Requested,"perf.patch_id","PATCH REQUESTED; WAIT SNAPSHOT");
}
UiCommandResult UiBlueprintPerformanceAdapter::confirmPatchDiscard(uint16_t id, uint8_t layer) {
    return confirmPatchDiscard(id, layer, 0);
}
UiCommandResult UiBlueprintPerformanceAdapter::confirmPatchDiscard(uint16_t id, uint8_t layer, uint8_t preserve_mask) {
    if (layer || !usable() || !isPatchSelectable(id))
        return result(UiCommandState::Rejected, "perf.patch_id", "PATCH CHANGE UNAVAILABLE. TRY AGAIN.");
    if (isBusy())
        return result(UiCommandState::Rejected, "perf.patch_id", "PATCH REJECTED; ENGINE BUSY");
    if (!backend_.discardEditsAndSetPatch(id, now_ms_, preserve_mask))
        return result(UiCommandState::Rejected, "perf.patch_id", "PATCH CHANGE UNAVAILABLE. TRY AGAIN.");
    releaseAllUiNotes();
    patch_ = {true, id, backend_.patchRevision(), now_ms_};
    patch_failure_revision_=backend_.patchFailureRevision();
    return patch_result_=result(UiCommandState::Requested, "perf.patch_id", "PATCH REQUESTED; WAIT SNAPSHOT");
}
bool UiBlueprintPerformanceAdapter::isNoteHeld(uint8_t note) const {
    for(const auto& g:gestures_) if(g.token && g.note==note) return true;
    return false;
}
UiCommandResult UiBlueprintPerformanceAdapter::requestNoteOn(uint8_t note,uint8_t velocity) {
    if(!usable() || note>127 || velocity==0 || velocity>127 || next_token_==UINT32_MAX)
        return result(UiCommandState::Rejected,"note","NOTE REJECTED");
    Gesture* free=nullptr;
    for(auto& g:gestures_) if(!g.token) { free=&g; break; }
    if(!free) return result(UiCommandState::Rejected,"note","GESTURE LEDGER FULL");
    if(!isNoteHeld(note) && !backend_.noteOn(note,velocity,now_ms_)) return result(UiCommandState::Rejected,"note","NOTE REJECTED");
    uint32_t start=now_ms_;
    for(const auto& g:gestures_) if(g.token && g.note==note) { start=g.start_ms; break; }
    *free={++next_token_,start,note};
    model_.bumpRevision();
    return result(UiCommandState::Requested,"note","TOUCH REQUESTED; MAX 10s",free->token);
}
UiCommandResult UiBlueprintPerformanceAdapter::requestNoteOff(uint8_t note,uint32_t token) {
    for(auto& g:gestures_) if(token && g.token==token && g.note==note) {
        g.token=0;
        if(!isNoteHeld(note)) backend_.noteOff(note);
        model_.bumpRevision();
        return result(UiCommandState::Requested,"note","TOUCH RELEASE REQUESTED");
    }
    return result(UiCommandState::Rejected,"note","STALE/UNKNOWN RELEASE IGNORED");
}
void UiBlueprintPerformanceAdapter::releaseAllUiNotes() {
    bool released=false;
    for(auto& g:gestures_) if(g.token) {
        const uint8_t note=g.note; g.token=0;
        if(!isNoteHeld(note)) backend_.noteOff(note);
        released=true;
    }
    if(released) model_.bumpRevision();
}
UiCommandResult UiBlueprintPerformanceAdapter::requestPanic() {
    releaseAllUiNotes(); backend_.panic();
    replace_scene_=false;
    if(scene_write_slot_!=seq::kNoSlot) finishSceneWrite("CANCELLED BEFORE WRITE");
    if(patch_.active) patch_result_={UiCommandState::Rejected,0,"PATCH LOAD INTERRUPTED BY PANIC."};
    patch_.active=master_.active=false;
    return result(UiCommandState::Requested,"panic","PANIC REQUESTED; OWNER CANCELS ALL SOURCES");
}
const char* UiBlueprintPerformanceAdapter::midiBankName() const {
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (sample::confirmed.engine == sample::Engine::Granular) return sample::kGrainPageNames[sample::grain_midi_page];
#endif
    static constexpr const char* names[]{"VIRTUAL A / MACROS", "VIRTUAL B / OSC-FM", "VIRTUAL C / ENVELOPES", "VIRTUAL D / FX"};
    return midi_legacy_ ? (midi_view_b_ ? "KNOBS B / FX" : "KNOBS A / MACROS") : names[midi_bank_];
}

void UiBlueprintPerformanceAdapter::setControllerProfileStore(performance::ControllerProfileStore& store) {
    midi_store_=&store;
    performance::ControllerProfile profile;
    if(!store.load(profile) || !performance::validProfile(profile))
        profile=performance::smk25Defaults();
    applyMidiProfile(profile);
}

void UiBlueprintPerformanceAdapter::applyMidiProfile(const performance::ControllerProfile& profile) {
    midi_legacy_=profile.legacy;
    midi_view_b_=false;
    midi_knob_bank_=midi_pad_bank_='?';
    midi_has_last_input_=false;
    for(auto& velocity:midi_pad_velocity_) velocity=0;
    resetMidiGesture();
    if(midi_input_) midi_input_->setLegacyProfile(profile.legacy);
    midi_bank_=profile.bank;
    midi_destinations_=profile.destinations;
    midi_physical_b_destinations_=profile.physical_b_destinations;
    for(unsigned i=0;i<16;++i){
        midi_knobs_[i]={};
        midi_knobs_[i].source=profile.knobs[i];
    }
    midi_learn_.cancel();
}

const char* UiBlueprintPerformanceAdapter::midiTargetName(unsigned target) const {
    if (!target) return "FACTORY DESTINATION";
    if (target >= performance::kMidiTargetCount) return nullptr;
    const auto* id = performance::kMidiTargets[target];
    const auto* descriptor = ParameterRegistry::findById(id);
    return descriptor && parameterStatus(id) == FeatureStatus::Available ? descriptor->name : nullptr;
}

unsigned UiBlueprintPerformanceAdapter::midiCustomTarget(unsigned knob) const {
    const unsigned source=knob+(midi_legacy_ && midi_view_b_ && knob<8 ? 8 : 0);
    return source<8 ? midi_destinations_[midi_bank_][source] :
        source<16 && midi_legacy_ ? midi_physical_b_destinations_[source-8] : 0;
}

bool UiBlueprintPerformanceAdapter::setMidiCustomTarget(unsigned knob, unsigned target) {
    if (!hasMidiPerformance() || midi_save_pending_ || knob >= 8 || !midiTargetName(target)) return false;
    const unsigned source=knob+(midi_legacy_ && midi_view_b_ ? 8 : 0);
    auto& targets=source<8 ? midi_destinations_[midi_bank_] : midi_physical_b_destinations_;
    targets[source%8]=uint8_t(target);
    midi_knobs_[source].pickup.reset();
    midi_learn_.cancel();
    std::snprintf(midi_status_, sizeof(midi_status_), "K%u DESTINATION UPDATED. SAVE PROFILE TO KEEP.", knob + 1);
    model_.bumpRevision();
    return true;
}

const char* UiBlueprintPerformanceAdapter::midiDestination(unsigned knob) const {
    const auto* state=backend_.soundEdit();
    if(!state || knob>=midiKnobCount()) return nullptr;
    const unsigned custom = knob<8 ? midi_destinations_[midi_bank_][knob] : midi_physical_b_destinations_[knob-8];
    if (custom) return performance::kMidiTargets[custom];
    static constexpr const char* destinations[6][8]{
        {"perf.macro.1","perf.macro.2","perf.macro.3","perf.macro.4","perf.macro.5","perf.macro.6","perf.macro.7","perf.macro.8"},
        {"osc.1.level","osc.sub_level","osc.noise_level","osc.1.pulse_width","osc.1.detune_ct","amp.level","amp.pan","amp.vel_sens"},
        {"fm.depth","fm.feedback","fm.op.level","fm.op.ratio","amp.level",nullptr,nullptr,nullptr},
        {"filter.cutoff_hz","filter.resonance","filter.env_amount","env.amp.attack_ms","env.amp.decay_ms","env.amp.sustain","env.amp.release_ms","filter.keytrack"},
        {"fm.op.attack","fm.op.decay","fm.op.vel_sens","lfo.1.rate_hz","lfo.1.depth",nullptr,nullptr,nullptr},
        {"fx.chorus.depth","fx.delay.time_ms","fx.delay.feedback","fx.delay.mix","fx.reverb.size","fx.reverb.mix","fx.master_tone","fx.eq.low_db"}
    };
    if(midi_legacy_ && knob==9) {
        const auto* state=backend_.fxState();
        if(state && state->config.delay_mode==fx::DelayMode::Sync) return "fx.delay.division";
    }
    if (midi_legacy_) return destinations[knob<8 ? 0 : 5][knob%8];
    if (midi_bank_==3 && knob==7) return nullptr;
    const bool fm=state->family==0;
    const unsigned row=midi_bank_==0?0:midi_bank_==1?1+fm:midi_bank_==2?3+fm:5;
    return destinations[row][knob];
}

bool UiBlueprintPerformanceAdapter::midiTarget(unsigned knob,uint8_t& target) const {
    const char* id=midiDestination(knob);
    const auto* desc=id?ParameterRegistry::findById(id):nullptr;
    if(!desc || parameterStatus(id)!=FeatureStatus::Available) return false;
    if(eq(id,"fx.delay.division")) {
        const unsigned first=firstDelayDivision();
        const unsigned last=unsigned(tempo::Division::Count)-1;
        const unsigned selected=std::max(first,unsigned(backend_.fxState()->config.delay_division));
        target=uint8_t(((selected-first)*127+(last-first)/2)/(last-first));
        return true;
    }
    if(eq(id,"fx.delay.time_ms") && backend_.fxState()->config.delay_mode==fx::DelayMode::Sync) return false;
    const int p=editIndex(id);
    const float manual=p>=0?backend_.soundEdit()->manual[p]:model_.getFloat(id,desc->default_value);
    if(!std::isfinite(manual) || desc->maximum<=desc->minimum) return false;
    const float bounded=std::clamp(manual,desc->minimum,desc->maximum);
    const bool logarithmic=desc->scale==ParameterScale::Logarithmic && desc->minimum>0;
    const float position=logarithmic?std::log(bounded/desc->minimum)/std::log(desc->maximum/desc->minimum):
        (bounded-desc->minimum)/(desc->maximum-desc->minimum);
    target=uint8_t(std::lround(127*std::clamp(position,0.0f,1.0f)));
    return true;
}

unsigned UiBlueprintPerformanceAdapter::firstDelayDivision() const {
    const auto* status=backend_.arpStatus();
    const unsigned bpm=status?status->tempo.bpm:tempo::kDefaultBpm;
    // Only quarter and dotted eighth can exceed 1000 ms in the supported range.
    if(bpm>=60) return 0;
    return bpm>=45?1:2;
}

void UiBlueprintPerformanceAdapter::resetPickup(const char* id) {
    if(midi_dispatch_) return;
    for(unsigned i=0;i<midiKnobCount();++i){
        const auto* destination=midiDestination(i);
        if(!id || (destination && eq(id,destination))) midi_knobs_[i].pickup.reset();
    }
}

void UiBlueprintPerformanceAdapter::midiKnobText(unsigned knob,char* text,unsigned size) const {
    if(!size || knob>=8) return;
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (sample::confirmed.engine == sample::Engine::Granular) {
        const unsigned id = sample::grain_midi_page * sample::kGrainKnobs + knob;
        const auto state = sample::grain_midi.state(knob);
        const char* pickup = state == performance::PickupState::Captured ? "PICKUP OK" :
            state == performance::PickupState::ApproachingFromBelow ? "TURN RIGHT" :
            state == performance::PickupState::ApproachingFromAbove ? "TURN LEFT" : "WAITING";
        if (state == performance::PickupState::Waiting)
            std::snprintf(text, size, "K%u %s | %u %s", knob + 1,
                          sample::kGrainControlNames[id], sample::confirmed.grain_controls[id], pickup);
        else
            std::snprintf(text, size, "K%u %s | %u / %u %s", knob + 1, sample::kGrainControlNames[id],
                          sample::confirmed.grain_controls[id], sample::grain_midi.physical(knob), pickup);
        return;
    }
#endif
    if (sample::confirmed.engine == sample::Engine::Pcm) {
        const unsigned id = knob + (midi_view_b_ ? 8 : 0);
        const auto& parameters = sample::confirmed.parameters;
        if (sample::knobAvailable(parameters, id))
            std::snprintf(text, size, "K%u %s | CH1 CC%u | %u", knob + 1,
                          sample::kKnobNames[id], id + 21, sample::knobValue(parameters, id));
        else if (id < sample::kKnobCount)
            std::snprintf(text, size, "K%u %s | SK", knob + 1, sample::kKnobNames[id]);
        else std::snprintf(text, size, "K%u  N/A", knob + 1);
        return;
    }
#endif
    if(midi_legacy_ && midi_view_b_) knob+=8;
    const char* id=midiDestination(knob);
    const auto* desc=id?ParameterRegistry::findById(id):nullptr;
    uint8_t target=0;
    if(!desc || !midiTarget(knob,target)){
        std::snprintf(text,size,"K%u  N/A",knob%8+1);
        return;
    }
    const auto& k=midi_knobs_[knob];
    if(k.source.channel>=16){
        std::snprintf(text,size,"K%u  %s | UNBOUND",knob%8+1,desc->name);
        return;
    }
    const auto state=k.pickup.state();
    const char* pickup=state==performance::PickupState::Captured?"PICKED UP":
        state==performance::PickupState::ApproachingFromBelow?"TURN RIGHT":
        state==performance::PickupState::ApproachingFromAbove?"TURN LEFT":"WAITING";
    if(k.observed) std::snprintf(text,size,"K%u %s | CH%u CC%u | %u / %u %s",knob%8+1,desc->name,
                                 k.source.channel+1,k.source.controller,target,k.physical,pickup);
    else std::snprintf(text,size,"K%u %s | CH%u CC%u | %u %s",knob%8+1,desc->name,
                       k.source.channel+1,k.source.controller,target,pickup);
}

void UiBlueprintPerformanceAdapter::midiPerformanceAction(MidiAction action,unsigned knob) {
    if(!hasMidiPerformance() || knob>=8) return;
    const auto generation=midi_input_->deviceGeneration();
    if(action!=MidiAction::RestoreLegacy) midi_restore_pending_=false;
    switch(action){
        case MidiAction::RestoreLegacy:
            if(midi_save_pending_) break;
            if(!midi_restore_pending_){
                midi_restore_pending_=true;
                std::snprintf(midi_status_,sizeof(midi_status_),"PRESS RESTORE SMK25 DEFAULTS AGAIN TO CONFIRM");
                break;
            }
            midi_restore_pending_=false;
            applyMidiProfile(performance::smk25Defaults());
            std::snprintf(midi_status_,sizeof(midi_status_),"SMK25 DEFAULTS LOADED. SAVE PROFILE TO KEEP.");
            break;
        case MidiAction::ReloadProfile: {
            if(midi_save_pending_) break;
            performance::ControllerProfile profile;
            if(midi_store_ && midi_store_->load(profile) && performance::validProfile(profile)){
                applyMidiProfile(profile);
                std::snprintf(midi_status_,sizeof(midi_status_),"SAVED PROFILE LOADED");
            } else std::snprintf(midi_status_,sizeof(midi_status_),"NO VALID SAVED PROFILE");
            break;
        }
        case MidiAction::UseGeneric:
            if(midi_save_pending_ || !midi_legacy_) break;
            applyMidiProfile(performance::ControllerProfile{});
            std::snprintf(midi_status_,sizeof(midi_status_),"P4 CUSTOM PROFILE. SAVE PROFILE TO KEEP.");
            break;
        case MidiAction::NextBank:
            if(midi_legacy_){
                midi_view_b_=!midi_view_b_;
                midi_learn_.cancel();
                break;
            }
            midi_bank_=(midi_bank_+1)%4;
            resetPickup();
            midi_learn_.cancel();
            std::snprintf(midi_status_,sizeof(midi_status_),"%s",midiBankName());
            break;
        case MidiAction::Learn:
        case MidiAction::LearnModWheel:
            if(!model_.diagnostics().midi_connected){
                std::snprintf(midi_status_,sizeof(midi_status_),"CONNECT A USB MIDI CONTROLLER");
                break;
            }
            midi_learn_knob_=knob+(midi_legacy_ && midi_view_b_ ? 8 : 0);
            midi_learn_.arm(now_ms_,generation,16,action==MidiAction::LearnModWheel);
            std::snprintf(midi_status_,sizeof(midi_status_),"K%u: MOVE A MIDI CONTROL",knob+1);
            break;
        case MidiAction::Confirm:
        case MidiAction::Replace: {
            if(!midi_learn_.confirm(now_ms_,generation)) break;
            const auto source=midi_learn_.candidate();
            int conflict=-1;
            for(unsigned i=0;i<midiKnobCount();++i) if(i!=midi_learn_knob_ && midi_knobs_[i].source==source) conflict=int(i);
            if(conflict>=0 && action!=MidiAction::Replace){
                midi_learn_.resolve(false,now_ms_,generation);
                std::snprintf(midi_status_,sizeof(midi_status_),"CH%u CC%u IN USE BY K%d. REPLACE OR CANCEL",
                              source.channel+1,source.controller,conflict+1);
                break;
            }
            if(conflict>=0) midi_knobs_[conflict]={};
            midi_knobs_[midi_learn_knob_]={};
            midi_knobs_[midi_learn_knob_].source=source;
            midi_learn_.resolve(true,now_ms_,generation);
            std::snprintf(midi_status_,sizeof(midi_status_),"K%u BOUND TO CH%u CC%u",midi_learn_knob_+1,
                          source.channel+1,source.controller);
            break;
        }
        case MidiAction::Cancel:
            midi_learn_.cancel();
            std::snprintf(midi_status_,sizeof(midi_status_),"LEARN CANCELLED");
            break;
        case MidiAction::SaveProfile:
            if(midi_save_pending_) break;
            if(!midi_store_ || fx_requested_ || !backend_.requestStorageQuiet()){
                std::snprintf(midi_status_,sizeof(midi_status_),"PROFILE SAVE UNAVAILABLE OR ENGINE BUSY");
                break;
            }
            midi_learn_.cancel();
            midi_saved_profile_.bank=uint8_t(midi_bank_);
            midi_saved_profile_.destinations=midi_destinations_;
            midi_saved_profile_.legacy=midi_legacy_;
            midi_saved_profile_.physical_b_destinations=midi_physical_b_destinations_;
            for(unsigned i=0;i<16;++i) midi_saved_profile_.knobs[i]=midi_knobs_[i].source;
            midi_save_started_ms_=now_ms_;
            midi_save_pending_=true;
            std::snprintf(midi_status_,sizeof(midi_status_),"WAITING FOR QUIET TO SAVE PROFILE");
            break;
    }
    model_.bumpRevision();
}

const char* UiBlueprintPerformanceAdapter::midiProfileName() const {
    return midi_legacy_ ? "SMK25 V2 â€” LEGACY S3" : "P4 CUSTOM PROFILE";
}

void UiBlueprintPerformanceAdapter::resetMidiGesture() {
    midi_pads_held_=0;
    midi_save_pad_armed_=false;
    midi_shortcut_=MidiShortcut::None;
}

UiBlueprintPerformanceAdapter::MidiShortcut UiBlueprintPerformanceAdapter::takeMidiShortcut() {
    const auto action=midi_shortcut_;
    midi_shortcut_=MidiShortcut::None;
    if(action==MidiShortcut::None || !midi_input_ || midi_input_->controlDrops()!=midi_control_drops_ ||
       !midi_input_->currentControl(midi_last_input_) || backend_.editGeneration()!=midi_owner_generation_)
        return MidiShortcut::None;
    return action;
}

void UiBlueprintPerformanceAdapter::midiObservationText(char* text,unsigned size) const {
    if(!midi_has_last_input_){
        std::snprintf(text,size,"PHYSICAL KNOBS %c  |  PHYSICAL PADS %c",midi_knob_bank_,midi_pad_bank_);
        return;
    }
    const auto& e=midi_last_input_;
    const bool note = e.kind == amy::MidiControlKind::PadOn || e.kind == amy::MidiControlKind::PadOff ||
        e.kind == amy::MidiControlKind::GrainPadOn || e.kind == amy::MidiControlKind::GrainPadOff;
    std::snprintf(text,size,"PHYSICAL KNOBS %c  |  PHYSICAL PADS %c  |  CH %02u / %s %u / VALUE %u",
        midi_knob_bank_,midi_pad_bank_,e.channel+1,note ? "NOTE" : "CC",
        e.controller,e.value);
}

void UiBlueprintPerformanceAdapter::midiLastBindingText(char* text,unsigned size) const {
    if(!midi_has_last_input_ || midi_last_input_.kind!=amy::MidiControlKind::CC ||
       (midi_legacy_ && !midi_input_->isSmk25())) return;
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (sample::confirmed.engine == sample::Engine::Granular) {
        const auto& input = midi_last_input_;
        if (midi_input_->isSmk25() && !input.cable && !input.channel && input.controller >= 21 && input.controller <= 36)
            midiKnobText((input.controller - 21) % sample::kGrainKnobs, text, size);
        return;
    }
#endif
    const performance::MidiSource source{midi_last_input_.cable,midi_last_input_.channel,midi_last_input_.controller};
    for(unsigned i=0;i<midiKnobCount();++i) {
        const auto& knob=midi_knobs_[i];
        if(!(knob.source==source)) continue;
        const auto* id=midiDestination(i);
        const auto* desc=id ? ParameterRegistry::findById(id) : nullptr;
        const char* pickup=knob.pickup.state()==performance::PickupState::Captured ? "CAPTURED" : "WAITING";
        std::snprintf(text,size,"%sK%u  |  DESTINATION %s  |  PICKUP %s",
            midi_legacy_ ? (i<8 ? "BANK A / " : "BANK B / ") : "",i%8+1,
            desc ? desc->name : "UNAVAILABLE",pickup);
        return;
    }
}

void UiBlueprintPerformanceAdapter::midiPadText(unsigned pad,char* text,unsigned size) const {
    if (pad >= 16) return;
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (sample::confirmed.engine == sample::Engine::Granular) {
        static constexpr const char* grain_actions[]{"GRAIN PAGE", "SAMPLE PAGE", "SHAPE PAGE",
#ifdef CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W
            "REC / STOP",
#else
            "UNAVAILABLE",
#endif
            "FREEZE", "REVERSE", "PLAY", "HOLD"};
        std::snprintf(text, size, "%c%u  CH10 NOTE %u  %s", pad < 8 ? 'A' : 'B', pad % 8 + 1, pad + 36,
                      pad < 8 || !sample::grain_pad_controls ? "MUSIC" : grain_actions[pad - 8]);
        return;
    }
#endif
    if (!midi_legacy_) return;
    static constexpr const char* actions[]{"PATCH PREVIOUS","PATCH NEXT","HOME","ARP TOGGLE",
        "PAGE PREVIOUS","PAGE NEXT","MIDI LEARN","HOLD FOR SAVE AS"};
    std::snprintf(text,size,"%c%u  CH10 NOTE %u  %s  %s  VEL %u",pad<8 ? 'A' : 'B',pad%8+1,
        pad+36,pad<8 ? "MONITOR" : actions[pad-8],(midi_pads_held_&(1u<<pad)) ? "DOWN" : "UP",
        midi_pad_velocity_[pad]);
}

void UiBlueprintPerformanceAdapter::serviceMidi() {
    const unsigned delay_range=eq(midiDestination(9),"fx.delay.division")?firstDelayDivision()+1:0;
    if(delay_range!=midi_delay_range_) {
        midi_knobs_[9].pickup.reset();
        midi_delay_range_=delay_range;
    }
    if(!hasMidiPerformance()) return;
    if(midi_save_pending_ && (backend_.storageQuiet() || now_ms_-midi_save_started_ms_>=2000)){
        const bool saved=backend_.storageQuiet() && midi_store_->save(midi_saved_profile_);
        backend_.releaseStorageQuiet();
        midi_save_pending_=false;
        std::snprintf(midi_status_,sizeof(midi_status_),"%s",saved?"PROFILE SAVED":"PROFILE SAVE FAILED");
        model_.bumpRevision();
    }
    const auto& edit=*backend_.soundEdit();
    const auto device=midi_input_->deviceGeneration();
    const auto owner=backend_.editGeneration();
    const auto usb_generation=midi_input_->commands.generation();
    const auto drops=midi_input_->controlDrops();
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
    static sample::ContextualMidi contextual;
    static uint32_t last_engine_generation = 0;
    const auto& sample_state = sample::confirmed;
    if (last_engine_generation != sample_state.generation) {
        last_engine_generation = sample_state.generation;
        resetPickup();
        resetMidiGesture();
    }
    contextual.sync(sample_state.generation, device, usb_generation);
#ifdef CONFIG_SMKP4_GRANULAR_G3
    sample::grain_midi.sync(sample_state.generation, device, usb_generation, drops);
    midi_input_->setGrainPads(sample::grain_pad_controls);
#endif
#ifdef CONFIG_SMKP4_SAMPLE_G2
    contextual.syncMode(sample_state.parameters);
#endif
    if (drops != midi_control_drops_) contextual.reset();
    if (device != midi_device_generation_) sample::physical_knob_bank = '?';
#endif
    const bool overflow=drops!=midi_control_drops_;
    if(overflow) {
        resetMidiGesture();
        midi_control_drops_=drops;
        std::snprintf(midi_status_,sizeof(midi_status_),"MIDI CONTROL OVERFLOW. PAD GESTURES CANCELLED.");
        model_.bumpRevision();
    }
    if(device!=midi_device_generation_) {
        midi_knob_bank_=midi_pad_bank_='?';
        midi_has_last_input_=false;
        for(auto& knob:midi_knobs_) knob.observed=false;
        for(auto& velocity:midi_pad_velocity_) velocity=0;
        model_.bumpRevision();
    }
    if(device!=midi_device_generation_ || owner!=midi_owner_generation_ ||
       usb_generation!=midi_usb_generation_ ||
       edit.epoch!=midi_edit_epoch_ || edit.compare!=midi_compare_){
        resetPickup();
        resetMidiGesture();
        midi_device_generation_=device;
        midi_owner_generation_=owner;
        midi_usb_generation_=usb_generation;
        midi_edit_epoch_=edit.epoch;
        midi_compare_=edit.compare;
    }
    const auto learn_before=midi_learn_.state();
    midi_learn_.service(now_ms_,device);
    if(midi_learn_.state()!=learn_before){
        std::snprintf(midi_status_,sizeof(midi_status_),"%s",
                      midi_learn_.state()==performance::LearnState::Timeout?"LEARN TIMEOUT":"LEARN CANCELLED: USB CHANGED");
        model_.bumpRevision();
    }
    // Keep only the latest value per knob for this UI cycle.
    bool changed[16]{};
    uint8_t values[16]{};
    const bool accept_updates=usable() && !edit.compare && !backend_.editPending() && !fx_requested_;
    amy::MidiControlEvent event;
    for(unsigned i=0;i<amy::MidiControlEvents::kCapacity && midi_input_->popControl(event);++i){
        if(event.device_generation!=device || event.command_generation!=usb_generation ||
           !midi_input_->currentControl(event)) continue;
        midi_last_input_=event;
        midi_has_last_input_=true;
        model_.bumpRevision();
        if(event.kind==amy::MidiControlKind::Transport){
            const char* label=event.controller==114 ? (backend_.arpStatus()?"ARP PLAY":"PLAY RESERVED") :
                event.controller==115 ? "STOP / USB PANIC" : "REC RESERVED";
            std::snprintf(midi_status_,sizeof(midi_status_),"%s / CC%u VALUE %u",label,event.controller,event.value);
            continue;
        }
#ifdef CONFIG_SMKP4_GRANULAR_G3
        if (event.kind == amy::MidiControlKind::GrainPadOff || event.kind == amy::MidiControlKind::GrainPadOn)
            midi_pad_bank_ = 'B';
        if (event.kind == amy::MidiControlKind::GrainPadOff) continue;
        if (event.kind == amy::MidiControlKind::GrainPadOn) {
            if (sample_state.engine != sample::Engine::Granular || sample_state.transitioning ||
                !sample::grain_pad_controls || overflow || midi_input_->controlDrops() != drops) continue;
            switch (event.controller) {
                case 44: case 45: case 46:
                    sample::selectGrainMidiPage(event.controller - 44);
                    break;
#ifdef CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W
                case 47: {
                    capture::RecordingControls recording;
                    if (capture::readRecordingControls(recording)) {
                        if (recording.active) capture::requestRecording({capture::Action::Stop});
                        else if (recording.ready && !recording.take && !recording.saving)
                            capture::requestRecording({capture::Action::Start});
                    }
                    break;
                }
#endif
                case 48: sample::request(sample::Action::GrainFreeze, !sample_state.frozen); break;
                case 49:
                    if (sample::request(sample::Action::GrainReverse)) ++sample::grain_touch_revision[13];
                    break;
                case 50: sample::request(sample::Action::GrainPlay); break;
                case 51: sample::request(sample::Action::GrainHold, !sample_state.grain_holding); break;
            }
            continue;
        }
#endif
        if(event.kind!=amy::MidiControlKind::CC){
            if(!midi_legacy_ || overflow || midi_input_->controlDrops()!=drops) continue;
            const unsigned pad=event.controller-36;
            const auto mask=uint16_t(1u<<pad);
            const bool held=(midi_pads_held_&mask)!=0;
            midi_pad_bank_=pad<8 ? 'A' : 'B';
            if(event.kind==amy::MidiControlKind::PadOff) {
                midi_pads_held_&=uint16_t(~mask);
                if(pad==15){
                    if(held && midi_save_pad_armed_ && event.timestamp_ms-midi_save_pad_ms_>=1200)
                        midi_shortcut_=MidiShortcut::SaveAs;
                    midi_save_pad_armed_=false;
                }
            } else if(!held) {
                midi_pads_held_|=mask;
                midi_pad_velocity_[pad]=event.value;
                if(pad==15){
                    midi_save_pad_ms_=event.timestamp_ms;
                    midi_save_pad_armed_=true;
                }
                if(pad==11 && !backend_.arpStatus())
                    std::snprintf(midi_status_,sizeof(midi_status_),"ARPEGGIATOR NOT AVAILABLE");
                static constexpr MidiShortcut shortcuts[]{MidiShortcut::PreviousPatch,MidiShortcut::NextPatch,
                    MidiShortcut::Home,MidiShortcut::None,MidiShortcut::PreviousPage,MidiShortcut::NextPage,
                    MidiShortcut::Learn};
                if(pad>=8 && pad<15) midi_shortcut_=shortcuts[pad-8];
            } else if(pad==15) midi_save_pad_armed_=false;
            if(midi_shortcut_!=MidiShortcut::None) break;
            continue;
        }
        if(midi_legacy_ && midi_input_->isSmk25() && event.channel==0 &&
           event.controller>=21 && event.controller<=36)
            midi_knob_bank_=event.controller<=28 ? 'A' : 'B';
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
#ifdef CONFIG_SMKP4_GRANULAR_G3
        if (sample_state.engine == sample::Engine::Granular) {
            sample::grain_midi.sync(sample_state.generation, device, usb_generation, drops);
            unsigned id = 0;
            uint8_t output = 0;
            if (midi_input_->isSmk25() &&
                sample::grain_midi.map(event.cable, event.channel, event.controller, event.value,
                                       sample_state, id, output) &&
                !sample::request(sample::Action::GrainKnob, output, uint8_t(id)))
                sample::grain_midi.reset(id % sample::kGrainKnobs);
            continue;
        }
#endif
        if (sample_state.engine == sample::Engine::Pcm || sample_state.transitioning) {
            if (midi_input_->isSmk25() && !event.cable && !event.channel &&
                event.controller >= 21 && event.controller <= 36)
                sample::physical_knob_bank = event.controller <= 28 ? 'A' : 'B';
            unsigned id = 0;
            uint8_t output = 0;
            if (!sample_state.transitioning && midi_input_->isSmk25() &&
                contextual.map(event.cable, event.channel, event.controller, event.value,
                               sample_state.parameters, id, output) &&
                !sample::request(sample::Action::Knob, output, uint8_t(id)))
                contextual.reset(id);
            continue;
        }
#endif
        if(midi_legacy_ && !midi_input_->isSmk25()) continue;
        if(midi_learn_.capture(event,now_ms_,device)){
            std::snprintf(midi_status_,sizeof(midi_status_),"K%u: CH%u CC%u. CONFIRM OR CANCEL",
                          midi_learn_knob_+1,event.channel+1,event.controller);
            model_.bumpRevision();
            continue;
        }
        const auto learning=midi_learn_.state();
        if(learning==performance::LearnState::Armed || learning==performance::LearnState::Captured) continue;
        const performance::MidiSource source{event.cable,event.channel,event.controller};
        for(unsigned k=0;k<midiKnobCount();++k) if(midi_knobs_[k].source==source){
            auto& knob=midi_knobs_[k];
            uint8_t target=0,output=0;
            knob.physical=event.value;
            knob.observed=true;
            if(accept_updates && midiTarget(k,target) && knob.pickup.update(event.value,target,output)){
                const bool invalid_division=k==9 && delay_range &&
                    unsigned(backend_.fxState()->config.delay_division)<delay_range-1;
                changed[k]=output!=target || invalid_division;
                values[k]=output;
            }
            model_.bumpRevision();
        }
    }
    if(midi_input_->controlDrops()!=drops) resetMidiGesture();
    if(device!=midi_input_->deviceGeneration() || owner!=backend_.editGeneration() ||
       usb_generation!=midi_input_->commands.generation() || midi_shortcut_!=MidiShortcut::None) return;
    for(unsigned k=0;k<midiKnobCount();++k) if(changed[k]){
        const auto* id=midiDestination(k);
        const auto* desc=ParameterRegistry::findById(id);
        if(!desc) continue;
        const float position=values[k]/127.0f;
        float value=desc->scale==ParameterScale::Logarithmic && desc->minimum>0?
            std::clamp(desc->minimum*std::pow(desc->maximum/desc->minimum,position),desc->minimum,desc->maximum):
            desc->minimum+(desc->maximum-desc->minimum)*position;
        if(eq(id,"fx.delay.division")) {
            const unsigned first=firstDelayDivision();
            const unsigned span=unsigned(tempo::Division::Count)-1-first;
            const unsigned current=unsigned(backend_.fxState()->config.delay_division);
            const float division=first+position*span;
            if(current>=first && std::abs(division-current)<0.5f+2.0f*span/127.0f) continue;
            value=std::round(division);
        }
        midi_dispatch_=true;
        const auto result=requestParameterFloat(id,value);
        midi_dispatch_=false;
        if(!result.accepted()) midi_knobs_[k].pickup.reset();
        else {
            for(unsigned other=0;other<midiKnobCount();++other) {
                if(other==k || !eq(midiDestination(other),id)) continue;
                midi_knobs_[other].pickup.reset();
                changed[other]=false;
            }
        }
    }
}
UiCommandResult UiBlueprintPerformanceAdapter::submitArp(arp::Action action,uint8_t value,const char* id) {
    if(!usable() || (arp_token_ && action!=arp::Action::Stop)) {
        arp_notice_=arp_token_?"WAITING FOR ARP OWNER":"ARP OWNER UNAVAILABLE";
        return result(UiCommandState::Rejected,id,arp_notice_);
    }
    const uint32_t generation=backend_.arpGeneration();
    const uint32_t token=backend_.setArp(action,value,now_ms_);
    if(!token) {
        arp_notice_="ARP REQUEST REJECTED / QUEUE BUSY";
        return result(UiCommandState::Rejected,id,arp_notice_);
    }
    arp_token_=token;arp_generation_=generation;arp_id_=id;arp_requested_ms_=now_ms_;
    arp_notice_="WAITING FOR ARP OWNER";
    return result(UiCommandState::Requested,id,arp_notice_,arp_token_);
}

UiCommandResult UiBlueprintPerformanceAdapter::requestArpTransport(bool play) {
    return submitArp(play?arp::Action::Play:arp::Action::Stop,1,"arp.transport");
}
UiCommandResult UiBlueprintPerformanceAdapter::requestClearLatch() {
    return submitArp(arp::Action::ClearLatch,1,"arp.clear_latch");
}

bool UiBlueprintPerformanceAdapter::delayStatus(DelayStatus& out) const {
    const auto* state=backend_.fxState();
    if(!state || !backend_.arpStatus()) return false;
    out={state->delay_target_ms,state->delay_dsp_ms,state->config.delay_mode==fx::DelayMode::Sync,
         state->delay_out_of_range,state->applied.bypass_all};
    return true;
}

UiCommandResult UiBlueprintPerformanceAdapter::requestSaveTempo() {
    const auto* status=backend_.arpStatus();
    if(!save_tempo_ || !status || status->length || arp_token_ || fx_requested_ || !backend_.requestStorageQuiet()) {
        tempo_save_notice_="SAVE REQUIRES IDLE AUDIO";
        return result(UiCommandState::Rejected,"perf.bpm",tempo_save_notice_);
    }
    tempo_save_bpm_=status->tempo.bpm;
    tempo_save_started_ms_=now_ms_;
    tempo_save_notice_="WAITING FOR AUDIO";
    return result(UiCommandState::Requested,"perf.bpm",tempo_save_notice_);
}

void UiBlueprintPerformanceAdapter::serviceArp() {
    const auto* status=backend_.arpStatus();
    if(!status) return;
    const auto& c=status->config;
    if(model_.getBool("arp.restart",false)!=c.restart) model_.setBool("arp.restart",c.restart);
    const int values[]{c.enabled,int(c.mode),int(c.rate),c.octaves,c.gate,c.swing,c.latch,status->tempo.bpm};
    for(unsigned i=0;i<8;++i) if(model_.getInt(kArpIds[i],-1)!=values[i])
        model_.setInt(kArpIds[i],values[i]);
    const auto& ack=status->touch;
    if(arp_token_) {
        const bool current=backend_.arpGeneration()==arp_generation_;
        const bool matched=ack.token==arp_token_ && ack.generation==arp_generation_ &&
                           ack.version==arp::kProtocolVersion;
        if(!current || matched || uint32_t(now_ms_-arp_requested_ms_)>=kPatchConfirmationTimeoutMs) {
            const bool success=current && matched && ack.error==arp::Error::None;
            arp_notice_=success?nullptr:"ARP REQUEST NOT CONFIRMED";
            result(success?UiCommandState::Confirmed:UiCommandState::Rejected,arp_id_,
                   success?"ARP APPLIED":arp_notice_,arp_token_);
            arp_token_=0;
        }
    }
    if(status->usb.token!=arp_usb_token_) {
        arp_usb_token_=status->usb.token;
        if(status->usb.action==arp::Action::Toggle)
            std::snprintf(midi_status_,sizeof(midi_status_),"%s",status->usb.error!=arp::Error::None?
                "ARP TOGGLE REJECTED":status->usb.applied?"ARP ON":"ARP OFF");
    }
}

UiCommandResult UiBlueprintPerformanceAdapter::sequencerResult() const {
    if(!sequencerStatus()) return {UiCommandState::Unsupported,0,"ENGINE UNAVAILABLE"};
    return seq_result_;
}

UiCommandResult UiBlueprintPerformanceAdapter::requestSequencer(const seq::Request& request) {
    if(!sequencerStatus()) return sequencerResult();
    const bool stop=request.action==seq::Action::Stop;
    auto timed=request;
    timed.timed=true;
    timed.submitted_ms=now_ms_;
    auto& pending=stop?seq_stop_:seq_command_;
    if(!stop && (!usable() || isBusy()))
        return seq_result_={UiCommandState::Rejected,0,"ENGINE BUSY"};
    const auto generation=backend_.sequencerGeneration();
    if(stop && pending.token)
        return seq_result_={UiCommandState::Requested,pending.token,"STOP PENDING"};
    if(stop) {
        unsigned retained=0;
        for(unsigned i=0;i<seq_deferred_count_;++i) {
            const auto action=seq_deferred_[i].action;
            if(action!=seq::Action::Play && action!=seq::Action::Restart)
                seq_deferred_[retained++]=seq_deferred_[i];
        }
        seq_deferred_count_=retained;
    } else if(pending.token || seq_deferred_count_ || seq_stop_.token) {
        if((pending.token && pending.generation!=generation) ||
           (seq_deferred_count_ && seq_deferred_generation_!=generation))
            return seq_result_={UiCommandState::Rejected,0,"COMMAND CANCELED"};
        const auto compatible=[](const seq::Request& a,const seq::Request& b) {
            if(a.action!=b.action || a.index!=b.index || a.select!=b.select) return false;
            switch(a.action) {
            case seq::Action::SetSwing: case seq::Action::SetTranspose:
            case seq::Action::SetStepVelocity: case seq::Action::SetStepGate:
            case seq::Action::SetRecordGate: case seq::Action::SetReference:
                return true;
            default: return false;
            }
        };
        if(seq_deferred_count_ && compatible(seq_deferred_[seq_deferred_count_-1],request))
            seq_deferred_[seq_deferred_count_-1]=timed;
        else {
            if(seq_deferred_count_==seq_deferred_.size())
                return seq_result_={UiCommandState::Rejected,0,"EDIT BUFFER FULL"};
            seq_deferred_[seq_deferred_count_++]=timed;
            seq_deferred_generation_=generation;
        }
        return seq_result_={UiCommandState::Requested,pending.token,"EDITS QUEUED"};
    }
    const auto token=backend_.submitSequencer(timed,generation);
    if(!token) return seq_result_={UiCommandState::Rejected,0,"COMMAND QUEUE FULL"};
    pending={token,generation,now_ms_};
    return seq_result_={UiCommandState::Requested,token,"COMMAND PENDING"};
}

void UiBlueprintPerformanceAdapter::serviceSequencer() {
    const auto* status=sequencerStatus();
    const auto finish=[&](SequencerRequest& pending,seq::Acknowledgement ack) {
        if(!pending.token) return;
        const bool current=status && pending.generation==backend_.sequencerGeneration();
        const bool matched=ack.token==pending.token;
        if(current && !matched && uint32_t(now_ms_-pending.requested_ms)<seq::kConfirmationTimeoutMs) return;
        const bool accepted=current && matched && !ack.rejected;
        if(!accepted || seq_result_.token==pending.token) {
            const char* notice=accepted?nullptr:!current?"COMMAND CANCELED":
                matched?"REJECTED / INVALID VALUE":"CONFIRMATION TIMEOUT";
            seq_result_={accepted?UiCommandState::Confirmed:UiCommandState::Rejected,pending.token,notice};
        }
        pending={};
    };
    finish(seq_command_,status?status->command:seq::Acknowledgement{});
    finish(seq_stop_,status?status->stop:seq::Acknowledgement{});
    if(!seq_deferred_count_) return;
    if(!status || seq_deferred_generation_!=backend_.sequencerGeneration() || !usable() || isBusy()) {
        seq_deferred_count_=0;
        seq_result_={UiCommandState::Rejected,0,"QUEUED EDITS CANCELED"};
        return;
    }
    if(seq_command_.token || seq_stop_.token) return;
    const bool expired=uint32_t(now_ms_-seq_deferred_[0].submitted_ms)>=seq::kConfirmationTimeoutMs;
    const auto token=expired?0:backend_.submitSequencer(seq_deferred_[0],seq_deferred_generation_);
    if(!token && !expired) {
        seq_result_={UiCommandState::Rejected,0,"COMMAND QUEUE FULL / RETRYING"};
        return;
    }
    const auto submitted_ms=seq_deferred_[0].submitted_ms;
    for(unsigned i=1;i<seq_deferred_count_;++i) seq_deferred_[i-1]=seq_deferred_[i];
    --seq_deferred_count_;
    if(expired) {
        seq_result_={UiCommandState::Rejected,0,"QUEUED EDIT TIMEOUT"};
        return;
    }
    seq_command_={token,seq_deferred_generation_,submitted_ms};
    if(seq_result_.state!=UiCommandState::Rejected)
        seq_result_={UiCommandState::Requested,token,"COMMAND PENDING"};
}

void UiBlueprintPerformanceAdapter::setPatternStore(seq::PatternStore& store) {
    pattern_store_=&store;
    for(unsigned i=0;i<seq::kPatternSlots;++i) pattern_slots_[i]=store.load(i);
}

void UiBlueprintPerformanceAdapter::setSceneStore(scene::Store& store) {
    scene_store_=&store;
    for(unsigned i=0;i<scene::kSlots;++i) scene_slots_[i]=store.load(i);
}

void UiBlueprintPerformanceAdapter::captureScene(scene::Configuration& target) const {
    target.domains=0;
    if(const auto* edit=backend_.soundEdit()) {
        target.patch_id=edit->patch;
        target.macros=edit->performance_macros;
        target.routes=edit->performance_routes;
        target.domains|=scene::Patch|scene::Macros;
    }
    if(const auto* fx=backend_.fxState()) {
        target.fx=fx->config;
        target.domains|=scene::Fx;
    }
    if(const auto* harmony=backend_.harmonyState()) {
        target.harmony=harmony->configuration;
        target.domains|=scene::Harmony;
    }
    if(const auto* arp=arpStatus()) {
        target.arp=arp->config;
        target.bpm=arp->tempo.bpm;
        target.domains|=scene::Arp|scene::Tempo;
    }
    target.pattern_slot=seq::kNoSlot;
    target.pattern_sequence=0;
    if(const auto* status=sequencerStatus()) {
        const auto* pattern=sequencerPattern();
        const auto* slot=patternSlot(status->active_slot);
        if(pattern && slot && slot->state==seq::SlotState::Valid && status->pending_slot==seq::kNoSlot &&
           !status->modified && slot->settings==seq::PatternSettings{*pattern,status->division,
               status->swing,status->transpose,status->quantize}) {
            target.pattern_slot=status->active_slot;
            target.pattern_sequence=slot->sequence;
            target.domains|=scene::Pattern;
        }
    }
}

void UiBlueprintPerformanceAdapter::finishSceneWrite(const char* notice) {
    backend_.releaseStorageQuiet();
    scene_write_slot_=seq::kNoSlot;
    scene_write_ready_=false;
    scene_view_.notice=notice;
}

scene::Reject UiBlueprintPerformanceAdapter::prepareSceneRecall(const SceneOperation& op,
                                                                scene::RecallRequest& request) const {
    const auto* selected=sceneSlot(op.slot);
    if(!selected || selected->state!=seq::SlotState::Valid) return scene::Reject::InvalidScene;
    request.configuration=selected->config;
    request.requested=op.domains;
    request.locks=op.locks;
    request.apply_tempo=op.apply_tempo;
    request.discard_pattern=op.discard_pattern;
    request.mode=op.mode;
    request.slot=op.slot;
    const auto domains=scene::effectiveDomains(selected->config.domains,op.domains,op.locks,op.apply_tempo);
    if(domains&scene::Pattern) {
        const auto* slot=patternSlot(selected->config.pattern_slot);
        if(!slot || slot->state!=seq::SlotState::Valid || !selected->config.pattern_sequence ||
           slot->sequence!=selected->config.pattern_sequence)
            return scene::Reject::PatternUnavailable;
        request.pattern=*slot;
        request.resolved_pattern_slot=selected->config.pattern_slot;
    }
    return backend_.validateScene(request);
}

scene::Reject UiBlueprintPerformanceAdapter::sceneCompatibility(const SceneOperation& op) const {
    scene::RecallRequest request;
    return prepareSceneRecall(op,request);
}

void UiBlueprintPerformanceAdapter::requestScene(const SceneOperation& op) {
    if(op.action==SceneAction::Cancel) {
        replace_scene_=false;
        if(scene_write_slot_!=seq::kNoSlot) finishSceneWrite("CANCELLED BEFORE WRITE");
        if(scene_token_) backend_.cancelScene(scene_token_);
        return;
    }
    if(!scene_store_ || op.slot>=scene::kSlots || scene_write_slot_!=seq::kNoSlot ||
       patternBusy()) {
        scene_view_.notice="SCENE UNAVAILABLE OR BUSY";
        return;
    }
    const auto& selected=scene_slots_[op.slot];
    if(op.action==SceneAction::Load) {
        if(selected.state!=seq::SlotState::Valid) {
            scene_view_.notice="SELECT A VALID SCENE";
            return;
        }
        scene::RecallRequest request;
        const auto rejection=prepareSceneRecall(op,request);
        if(rejection==scene::Reject::PatternUnavailable) {
            scene_view_.notice="PATTERN REFERENCE CHANGED";
            return;
        }
        if(scene_token_) {
            if(rejection==scene::Reject::None && scene_view_.recall.token==scene_token_ &&
               scene_view_.recall.phase==scene::RecallPhase::WaitingBoundary) {
                replacement_scene_=op;
                replace_scene_=true;
                backend_.cancelScene(scene_token_);
            } else scene_view_.notice="SCENE RECALL BUSY";
            return;
        }
        scene_token_=backend_.submitScene(request);
        scene_pending_slot_=scene_token_?op.slot:seq::kNoSlot;
        scene_view_.notice=scene_token_?"RECALL REQUESTED":"RECALL REJECTED / OWNER BUSY";
        return;
    }

    if(scene_token_) {
        scene_view_.notice="SCENE RECALL BUSY";
        return;
    }
    scene_write_=selected;
    const bool save=op.action==SceneAction::Save;
    if(selected.state==seq::SlotState::Incompatible ||
       (!save && selected.state!=seq::SlotState::Valid)) {
        scene_view_.notice="SCENE SLOT UNAVAILABLE";
        return;
    }
    if(save) {
        if(!backend_.sceneCaptureReady() || arp_token_ || seq_command_.token ||
           seq_stop_.token || seq_deferred_count_) {
            scene_view_.notice="WAIT FOR OWNER CONFIRMATION";
            return;
        }
        captureScene(scene_write_.config);
        if(!op.domains || (op.domains&~scene_write_.config.domains)) {
            scene_view_.notice="CHECK DOMAINS AND SAVED PATTERN";
            return;
        }
        scene_write_.config.domains=op.domains;
        scene_write_.state=seq::SlotState::Valid;
    }
    if(op.action==SceneAction::Delete) scene_write_=scene::Slot{};
    else {
        auto& name=scene_write_.config.name;
        if(op.name[0] || !save) std::memcpy(name,op.name,sizeof(name));
        if(!name[0] && save) std::snprintf(name,sizeof(name),"SCENE %u",unsigned(op.slot)+1);
        if(!seq::validName(name)) {
            scene_view_.notice="INVALID SCENE NAME";
            return;
        }
    }
    if(!backend_.requestStorageQuiet()) {
        scene_view_.notice="RELEASE NOTES TO WRITE SCENE";
        return;
    }
    scene_write_slot_=op.slot;
    scene_write_started_=now_ms_;
    scene_write_capture_=save;
    scene_view_.notice="WAITING FOR STORAGE QUIET";
}

void UiBlueprintPerformanceAdapter::serviceScenes() {
    if(!scene_store_) return;
    if(scene_write_slot_!=seq::kNoSlot) {
        if(!backend_.storageQuiet()) {
            if(uint32_t(now_ms_-scene_write_started_)>=seq::kConfirmationTimeoutMs)
                finishSceneWrite("STORAGE QUIET TIMEOUT");
        } else if(!scene_write_ready_) {
            scene_write_ready_=true;
            scene_view_.notice="READY TO WRITE / CANCEL AVAILABLE";
        } else {
            const auto index=scene_write_slot_;
            const bool saved=scene_store_->commit(index,scene_write_);
            scene_slots_[index]=scene_store_->load(index);
            if(saved && scene_write_capture_) {
                scene_view_.reference=index;
                scene_reference_sequence_=scene_slots_[index].sequence;
                scene_baseline_=scene_slots_[index].config;
            } else if(saved && scene_view_.reference==index &&
                      scene_slots_[index].state==seq::SlotState::Valid) {
                scene_reference_sequence_=scene_slots_[index].sequence; // Rename changes only identity metadata.
            }
            finishSceneWrite(saved?"SCENE WRITE CONFIRMED":"SCENE WRITE NOT VERIFIED");
        }
    }
    captureScene(scene_current_);
    if(const auto* status=backend_.sceneRecallStatus()) {
        scene_view_.recall=*status;
        if(scene_token_ && status->token==scene_token_) scene_view_.notice="";
        if(scene_token_ && status->token==scene_token_ && status->pending==seq::kNoSlot) {
            scene_token_=0;
            scene_pending_slot_=seq::kNoSlot;
            if(status->phase==scene::RecallPhase::Confirmed) {
                scene_view_.reference=status->active;
                scene_reference_sequence_=scene_slots_[status->active].sequence;
                scene_baseline_=scene_current_;
            }
            if(replace_scene_) {
                replace_scene_=false;
                if(status->phase==scene::RecallPhase::Cancelled &&
                   status->generation==backend_.sequencerGeneration())
                    requestScene(replacement_scene_);
            }
        }
    }
    if(scene_token_ && scene_view_.recall.pending==seq::kNoSlot)
        scene_view_.recall.pending=scene_pending_slot_;
    const auto* reference=sceneSlot(scene_view_.reference);
    scene_view_.selective=false;
    if(scene_token_ || scene_write_slot_!=seq::kNoSlot) scene_view_.dirty=scene::Dirty::Pending;
    else if(!reference) scene_view_.dirty=scene::Dirty::Unsaved;
    else if(reference->state!=seq::SlotState::Valid || reference->sequence!=scene_reference_sequence_)
        scene_view_.dirty=scene::Dirty::Invalid;
    else {
        const auto& config=reference->config;
        const auto* pattern=patternSlot(config.pattern_slot);
        if((config.domains&scene::Pattern) && (!pattern || pattern->state!=seq::SlotState::Valid ||
            pattern->sequence!=config.pattern_sequence)) {
            scene_view_.dirty=scene::Dirty::Invalid;
        } else {
            scene_view_.selective=scene::differences(config,scene_baseline_,config.domains)!=0;
            scene_view_.dirty=scene::differences(config,scene_current_,config.domains)
                ?scene::Dirty::Modified:scene::Dirty::Clean;
            if(scene_view_.selective && scene_view_.dirty==scene::Dirty::Modified)
                scene_view_.selective=scene::differences(scene_baseline_,scene_current_,config.domains)==0;
        }
    }
}

void UiBlueprintPerformanceAdapter::finishPattern(const char* notice) {
    pattern_phase_=PatternPhase::Idle;
    pattern_wait_boundary_=pattern_follow_load_=false;
    pattern_notice_=notice;
}

bool UiBlueprintPerformanceAdapter::submitPattern(const seq::Request& request) {
    if(seq_command_.token || seq_stop_.token || seq_deferred_count_) return false;
    const auto result=requestSequencer(request);
    if(result.state!=UiCommandState::Requested || !result.token) return false;
    pattern_token_=result.token;
    pattern_generation_=backend_.sequencerGeneration();
    pattern_started_=now_ms_;
    pattern_phase_=PatternPhase::Ack;
    pattern_notice_="REQUESTED";
    return true;
}

void UiBlueprintPerformanceAdapter::requestPattern(const ui::PatternOperation& operation) {
    using ui::PatternAction;
    const auto* status=sequencerStatus();
    if(!pattern_store_ || !status || operation.slot>=seq::kPatternSlots) {
        pattern_notice_="REJECTED / LIBRARY UNAVAILABLE";
        return;
    }
    if(operation.action==PatternAction::Cancel) {
        if(pattern_phase_==PatternPhase::Quiet || pattern_phase_==PatternPhase::ReadyToWrite) {
            backend_.releaseStorageQuiet();
            finishPattern("CANCELLED");
        } else if(pattern_phase_==PatternPhase::Boundary || status->pending_slot!=seq::kNoSlot) {
            seq::Request request;
            request.action=seq::Action::CancelSwitch;
            pattern_wait_boundary_=false;
            if(!submitPattern(request)) pattern_notice_="REJECTED / QUEUE BUSY";
        } else if(!patternBusy()) finishPattern("CANCELLED");
        return;
    }
    if(patternBusy() && !(pattern_phase_==PatternPhase::Boundary && operation.action==PatternAction::Load))
        return;

    const auto& selected=pattern_slots_[operation.slot];
    if(operation.action==PatternAction::Load) {
        if(selected.state!=seq::SlotState::Valid || (status->modified && !operation.discard)) {
            pattern_notice_="REJECTED / CHECK SLOT AND UNSAVED EDITS";
            return;
        }
        seq::Request request;
        request.action=seq::Action::LoadSlot;
        request.index=operation.slot;
        request.value=int16_t(operation.mode);
        request.discard=operation.discard;
        request.setSettings(selected.settings);
        const bool wait_boundary=operation.mode==seq::SwitchMode::NextBar;
        if(submitPattern(request)) pattern_wait_boundary_=wait_boundary;
        else pattern_notice_="REJECTED / QUEUE BUSY";
        return;
    }

    const bool save=operation.action==PatternAction::Save || operation.action==PatternAction::SaveAndLoad;
    const bool follow=operation.action==PatternAction::SaveAndLoad;
    const auto write_slot=follow?status->active_slot:operation.slot;
    if(write_slot>=seq::kPatternSlots || (follow && selected.state!=seq::SlotState::Valid) ||
       (!save && selected.state!=seq::SlotState::Valid) ||
       (save && pattern_slots_[write_slot].state==seq::SlotState::Incompatible)) {
        pattern_notice_="REJECTED / CHECK SLOT";
        return;
    }
    auto next=pattern_slots_[write_slot];
    if(operation.action==PatternAction::Delete) next=seq::Slot{};
    else {
        next.state=seq::SlotState::Valid;
        if(!follow && (operation.name[0] || operation.action==PatternAction::Rename))
            std::memcpy(next.name,operation.name,sizeof(next.name));
        if(save && !next.name[0]) std::snprintf(next.name,sizeof(next.name),"PATTERN %02u",write_slot+1u);
        if(!seq::validName(next.name)) {
            pattern_notice_="REJECTED / INVALID NAME";
            return;
        }
    }
    if(status->playing || seq_command_.token || seq_stop_.token || seq_deferred_count_ ||
       !backend_.requestStorageQuiet()) {
        pattern_notice_="REJECTED / STOP AND RELEASE NOTES TO WRITE";
        return;
    }
    pattern_write_=next;
    pattern_op_=operation;
    pattern_write_slot_=write_slot;
    pattern_follow_load_=follow;
    pattern_started_=now_ms_;
    pattern_phase_=PatternPhase::Quiet;
    pattern_notice_="REQUESTED / WAITING FOR STORAGE QUIET";
}

void UiBlueprintPerformanceAdapter::servicePattern() {
    using ui::PatternAction;
    const auto* status=sequencerStatus();
    const bool expired=uint32_t(now_ms_-pattern_started_)>=seq::kConfirmationTimeoutMs;
    switch(pattern_phase_) {
    case PatternPhase::Idle: return;
    case PatternPhase::Quiet:
        if(backend_.storageQuiet()) {
            pattern_phase_=PatternPhase::ReadyToWrite;
            pattern_notice_="READY TO WRITE / CANCEL AVAILABLE";
        } else if(expired) {
            backend_.releaseStorageQuiet();
            finishPattern("TIMEOUT / STORAGE QUIET");
        }
        return;
    case PatternPhase::ReadyToWrite: {
        // NVS runs synchronously on the UI task. Cancellation is serviced
        // before this call or after it returns, never during set_blob/commit.
        const auto* pattern=sequencerPattern();
        const bool save=pattern_op_.action==PatternAction::Save || pattern_follow_load_;
        if(save && status && pattern)
            pattern_write_.settings={*pattern,status->division,status->swing,status->transpose,status->quantize};
        const bool saved=backend_.storageQuiet() && (!save || (status && pattern)) &&
            pattern_store_->commit(pattern_write_slot_,pattern_write_);
        pattern_slots_[pattern_write_slot_]=pattern_store_->load(pattern_write_slot_);
        backend_.releaseStorageQuiet();
        if(!saved) finishPattern("REJECTED / WRITE NOT VERIFIED");
        else if(pattern_op_.action==PatternAction::Rename) finishPattern("CONFIRMED / RENAMED");
        else {
            pattern_phase_=PatternPhase::Resume;
            pattern_started_=now_ms_;
            pattern_notice_="REQUESTED / WAITING FOR AUDIO OWNER";
        }
        return;
    }
    case PatternPhase::Resume: {
        if(!backend_.busy() && status) {
            seq::Request request;
            request.action=pattern_op_.action==PatternAction::Delete?seq::Action::DetachSlot:seq::Action::MarkSlotSaved;
            request.index=pattern_write_slot_;
            request.setSettings(pattern_write_.settings);
            if(submitPattern(request)) return;
        }
        if(expired) finishPattern("TIMEOUT / SLOT WRITTEN, OWNER UNCONFIRMED");
        return;
    }
    case PatternPhase::Ack:
        if(!status || backend_.sequencerGeneration()!=pattern_generation_) finishPattern("CANCELLED / GENERATION CHANGED");
        else if(status->command.token==pattern_token_) {
            if(status->command.rejected) finishPattern("REJECTED / OWNER");
            else if(pattern_wait_boundary_ && status->switch_token==pattern_token_ &&
                    status->pending_slot!=seq::kNoSlot) {
                pattern_phase_=PatternPhase::Boundary;
                pattern_notice_="CONFIRMED / NEXT BAR QUEUED";
            } else if(pattern_wait_boundary_ && status->switch_token==pattern_token_ && status->switch_cancelled) {
                finishPattern("CANCELLED / PENDING SWITCH");
            } else if(pattern_follow_load_) {
                auto follow=pattern_op_;
                follow.action=PatternAction::Load;
                finishPattern("CONFIRMED / SAVED");
                requestPattern(follow);
            } else finishPattern("CONFIRMED");
        } else if(expired) finishPattern("TIMEOUT / OWNER CONFIRMATION");
        return;
    case PatternPhase::Boundary:
        if(!status || backend_.sequencerGeneration()!=pattern_generation_ || status->switch_token!=pattern_token_)
            finishPattern("CANCELLED / PENDING SWITCH");
        else if(status->pending_slot==seq::kNoSlot)
            finishPattern(status->switch_cancelled?"CANCELLED / PENDING SWITCH":"CONFIRMED / LOADED");
        return;
    }
}

void UiBlueprintPerformanceAdapter::service(uint32_t now_ms) {
    now_ms_=now_ms; backend_.service(now_ms);
    serviceArp();
    serviceSequencer();
    servicePattern();
    serviceScenes();
    if(tempo_save_bpm_ && (backend_.storageQuiet() || now_ms_-tempo_save_started_ms_>=2000)) {
        const bool saved=backend_.storageQuiet() && save_tempo_(tempo_save_bpm_);
        backend_.releaseStorageQuiet();
        tempo_save_bpm_=0;
        tempo_save_notice_=saved?"GLOBAL TEMPO SAVED":"GLOBAL TEMPO SAVE FAILED";
        result(saved?UiCommandState::Confirmed:UiCommandState::Rejected,"perf.bpm",tempo_save_notice_);
    }
    if(was_connected_ && !backend_.connected()) {
        releaseAllUiNotes();
        if(patch_.active) patch_result_={UiCommandState::Rejected,0,"ENGINE DISCONNECTED DURING PATCH LOAD."};
        patch_.active=master_.active=false; have_snapshot_=false;
        edit_meta_valid_=fx_meta_valid_=harmony_meta_valid_=false;
        result(UiCommandState::Rejected,"connection","ENGINE DISCONNECTED");
    }
    was_connected_=backend_.connected();
    // Fixed lease per pitch starts at FIRST accepted On. Later gestures cannot renew it.
    for(auto& g:gestures_) if(g.token && uint32_t(now_ms-g.start_ms)>=kTouchLeaseMs) {
        const uint8_t note=g.note;
        for(auto& same:gestures_) if(same.token && same.note==note) same.token=0;
        backend_.noteOff(note); model_.setNotice("TOUCH LEASE EXPIRED; RELEASE AND PRESS AGAIN"); model_.bumpRevision();
    }
    if (routing_result_.state == UiCommandState::Requested) {
        const auto* edit = backend_.soundEdit();
        const bool stale = !edit || edit->epoch != routing_epoch_ ||
            backend_.editGeneration() != routing_generation_;
        if (stale || !backend_.editPending()) {
            const bool accepted = !stale && backend_.editSnapshotGeneration() == routing_generation_ &&
                edit->request == routing_result_.token && edit->errors == routing_errors_ && !backend_.editError();
            routing_result_ = result(accepted ? UiCommandState::Confirmed : UiCommandState::Rejected,
                "routing", accepted ? "ROUTES APPLIED" : "ROUTES NOT CONFIRMED", routing_result_.token);
            if (accepted) resetPickup();
        }
    }
    const uint32_t rev=backend_.stateRevision();
    if(backend_.connected() && rev && (!have_snapshot_ || rev!=revision_)) {
        const bool first_snapshot=!have_snapshot_;
        have_snapshot_=true; revision_=rev;
        if(first_snapshot) model_.bumpRevision();
        if(const auto* edit=backend_.soundEdit()){
            if(edit_requested_ && !(pending_edit_.active && pending_edit_.param==edit::FmAlgorithm) && !backend_.editPending() && !backend_.busy()){
                edit_requested_=false;
                if(pending_edit_.active && (backend_.state().patch_id != pending_edit_.patch_id ||
                   (pending_edit_.param==edit::Count && (edit->request!=pending_edit_.token ||
                    backend_.editSnapshotGeneration()!=pending_edit_.generation)))){
                    pending_edit_.active = false;
                    result(UiCommandState::Rejected, edit_id_, "PATCH CHANGED; EDIT CANCELED");
                } else {
                    result(edit->errors==edit_errors_ && !backend_.editError()?UiCommandState::Confirmed:UiCommandState::Rejected,
                           edit_id_,backend_.editNotice(),pending_edit_.token);
                    pending_edit_.active = false;
                }
            }
            const char* ids[]={
                "osc.1.level","osc.sub_level","osc.noise_level","osc.1.pulse_width","osc.1.detune_ct",
                "amp.level","amp.pan","amp.vel_sens",
                "filter.cutoff_hz","filter.resonance","filter.env_amount","filter.keytrack",
                "env.amp.attack_ms","env.amp.release_ms","env.amp.decay_ms","env.amp.sustain",
                "fm.depth","fm.algo","fm.feedback","fm.op.level","fm.op.ratio","fm.op.attack","fm.op.decay","fm.op.vel_sens",
                "lfo.1.rate_hz","lfo.1.depth","lfo.1.wave","lfo.1.dest",
                "mod.slot1.enable","mod.slot1.source","mod.slot1.dest","mod.slot1.amount","mod.slot1.polarity"
            };
            for(const char* id:ids){
                const int p=editIndex(id);
                if(p>=0 && (edit->available & edit::bit(unsigned(p)))) model_.setFloat(id,edit->applied[p]);
            }
            model_.setInt("fm.selected_op",int(selected_op_)+1);
            char macro_id[]="perf.macro.1";
            for(unsigned m=0;m<performance::kMacroCount;++m){
                macro_id[11]=char('1'+m);
                model_.setInt(macro_id,edit->performance_macros[m]);
            }
            if(!edit_meta_valid_ || edit->revision!=last_edit_rev_ || edit->epoch!=last_edit_epoch_ ||
               edit->available!=last_edit_avail_ || edit->patch!=last_edit_patch_ ||
               edit->compare!=last_edit_compare_ || edit->dirty!=last_edit_dirty_ ||
               edit->user_slot!=last_edit_user_slot_) {
                edit_meta_valid_=true;
                last_edit_rev_=edit->revision; last_edit_epoch_=edit->epoch;
                last_edit_avail_=edit->available; last_edit_patch_=edit->patch;
                last_edit_compare_=edit->compare; last_edit_dirty_=edit->dirty;
                last_edit_user_slot_=edit->user_slot;
                model_.bumpRevision();
            }
        }
        if(const auto* fx=backend_.fxState()){
            if(fx_requested_){
                if(fx->errors > fx_initial_errors_ || fx->rejected > fx_initial_rejected_){
                    fx_requested_=false;
                    result(UiCommandState::Rejected,fx_id_,"FX REJECTED; CONFIRMED VALUES RESTORED",fx_pending_token_);
                } else if(fx->request >= fx_pending_token_ && !backend_.busy()){
                    fx_requested_=false;
                    result(UiCommandState::Confirmed,fx_id_,"FX CONFIRMED BY OWNER",fx_pending_token_);
                }
            }
            model_.setInt("fx.chorus.mode",fx->config.chorus_mode);
            model_.setFloat("fx.chorus.depth",fx->config.chorus_depth*100.0f);
            model_.setFloat("fx.delay.time_ms",fx->config.delay_time_ms);
            model_.setInt("fx.delay.mode",int(fx->config.delay_mode));
            model_.setInt("fx.delay.division",int(fx->config.delay_division));
            model_.setFloat("fx.delay.feedback",fx->config.delay_feedback*100.0f);
            model_.setFloat("fx.delay.mix",fx->config.delay_mix*100.0f);
            model_.setFloat("fx.reverb.size",fx->config.reverb_size*100.0f);
            model_.setFloat("fx.reverb.mix",fx->config.reverb_mix*100.0f);
            model_.setFloat("fx.master_tone",fx->config.master_tone*100.0f);
            model_.setFloat("fx.eq.low_db",fx->config.eq_low_db);
            model_.setFloat("fx.eq.mid_db",fx->config.eq_mid_db);
            model_.setFloat("fx.eq.high_db",fx->config.eq_high_db);
            model_.setBool("fx.bypass_all",fx->config.bypass_all);
            if(!fx_meta_valid_ || fx->revision!=last_fx_rev_ || fx->delay_out_of_range!=last_fx_oor_ ||
               fx->applied.bypass_all!=last_fx_bypass_ || fx->delay_dsp_ms!=last_fx_dsp_ms_ ||
               fx->delay_target_ms!=last_fx_target_ms_) {
                fx_meta_valid_=true;
                last_fx_rev_=fx->revision; last_fx_oor_=fx->delay_out_of_range;
                last_fx_bypass_=fx->applied.bypass_all; last_fx_dsp_ms_=fx->delay_dsp_ms;
                last_fx_target_ms_=fx->delay_target_ms;
                model_.bumpRevision();
            }
        }
        const auto& s=backend_.state();
        if(isPatchSelectable(s.patch_id)) {
            if(model_.getInt("perf.patch_id")!=s.patch_id) model_.setInt("perf.patch_id",s.patch_id);
            if(model_.getInt("layer_a.patch_id")!=s.patch_id) model_.setInt("layer_a.patch_id",s.patch_id);
        }
        if(s.master<=127 && model_.getInt("perf.master_volume")!=s.master) model_.setInt("perf.master_volume",s.master);
        if(patch_.active && backend_.patchFailureRevision()!=patch_failure_revision_) {
            patch_.active=false;
            patch_result_=result(UiCommandState::Rejected,"perf.patch_id","PATCH LOAD FAILED; RETRY SAFE PATCH");
        }else if(patch_.active && !backend_.busy() && backend_.patchRevision()!=patch_.revision && s.patch_id==patch_.value) {
            patch_.active=false;
            patch_result_=result(UiCommandState::Confirmed,"perf.patch_id","PATCH CONFIRMED BY SNAPSHOT");
        }
        if(master_.active && rev!=master_.revision && s.master==master_.value) {
            master_.active=false; result(UiCommandState::Confirmed,"perf.master_volume","MASTER CONFIRMED BY SNAPSHOT");
        }
        auto& d=model_.diagnostics();
        if(d.active_voices!=s.active_notes || d.render_max_us!=s.max_render_us || d.deadline_misses!=s.deadline_misses) model_.bumpRevision();
        d.active_voices=static_cast<uint8_t>(s.active_notes); d.render_max_us=s.max_render_us; d.deadline_misses=s.deadline_misses;
    }
    if(patch_.active && uint32_t(now_ms-patch_.requested_ms)>=kPatchConfirmationTimeoutMs) {
        patch_.active=false;
        patch_result_=result(UiCommandState::Rejected,"perf.patch_id","PATCH LOAD TIMEOUT; CHECK CURRENT PATCH");
    }
    if(fx_requested_ && uint32_t(now_ms-fx_requested_ms_)>=kPatchConfirmationTimeoutMs) {
        fx_requested_=false;
        if(const auto* fx=backend_.fxState()){
            model_.setInt("fx.chorus.mode",fx->config.chorus_mode);
            model_.setFloat("fx.chorus.depth",fx->config.chorus_depth*100.0f);
            model_.setFloat("fx.delay.time_ms",fx->config.delay_time_ms);
            model_.setInt("fx.delay.mode",int(fx->config.delay_mode));
            model_.setInt("fx.delay.division",int(fx->config.delay_division));
            model_.setFloat("fx.delay.feedback",fx->config.delay_feedback*100.0f);
            model_.setFloat("fx.delay.mix",fx->config.delay_mix*100.0f);
            model_.setFloat("fx.reverb.size",fx->config.reverb_size*100.0f);
            model_.setFloat("fx.reverb.mix",fx->config.reverb_mix*100.0f);
            model_.setFloat("fx.master_tone",fx->config.master_tone*100.0f);
            model_.setFloat("fx.eq.low_db",fx->config.eq_low_db);
            model_.setFloat("fx.eq.mid_db",fx->config.eq_mid_db);
            model_.setFloat("fx.eq.high_db",fx->config.eq_high_db);
            model_.setBool("fx.bypass_all",fx->config.bypass_all);
        }
        result(UiCommandState::Rejected,fx_id_,"FX NOT CONFIRMED; OWNER STATE RETAINED",fx_pending_token_);
    }
    if(pending_edit_.active && pending_edit_.param==edit::FmAlgorithm){
        const auto& request=pending_edit_;
        const auto* edit=backend_.soundEdit();
        UiCommandState state=UiCommandState::Rejected;
        const char* notice=nullptr;
        if(backend_.editGeneration()!=request.generation || backend_.state().patch_id!=request.patch_id){
            notice="PATCH CHANGED; ALGORITHM CANCELED";
        }else if(uint32_t(now_ms-request.requested_ms)>=kPatchConfirmationTimeoutMs){
            notice="ALGORITHM CHANGE NOT CONFIRMED";
        }else if(backend_.connected() && edit && request.token && edit->request==request.token &&
                 edit->patch==request.patch_id && backend_.editSnapshotGeneration()==request.generation){
            if(edit->errors!=request.initial_errors){
                notice="ALGORITHM REJECTED: OWNER ERROR";
            }else if(edit->applied[edit::FmAlgorithm]==request.requested_value){
                state=UiCommandState::Confirmed;
                notice="ALGORITHM APPLIED";
            }
        }
        if(notice){
            pending_edit_.active=false;
            edit_requested_=false;
            fm_algorithm_result_=result(state,"fm.algo",notice,request.token);
        }
    }else if(pending_edit_.active &&
             uint32_t(now_ms-pending_edit_.requested_ms)>=kPatchConfirmationTimeoutMs){
        pending_edit_.active=false;
        edit_requested_=false;
        result(UiCommandState::Rejected,edit_id_,"EDIT NOT CONFIRMED; OWNER STATE RETAINED");
    }
    const uint32_t preset_op_rev=backend_.presetOperationStatus().revision;
    if(preset_op_rev!=last_preset_op_rev_) {
        last_preset_op_rev_=preset_op_rev;
        model_.bumpRevision();
    }
    if(const auto* h=backend_.harmonyState()) {
        const uint32_t h_pack=harmony::pack(h->configuration);
        if(harmony_pending_ && h->revision!=harmony_revision_ && h_pack==harmony::pack(requested_harmony_)) {
            harmony_pending_=false;
            syncHarmony(h->configuration);model_.setInt("harmony.preset",harmony_preset_);result(UiCommandState::Confirmed,harmony_id_,"HARMONY APPLIED; EXISTING GROUPS FROZEN");
        } else if(harmony_pending_ && uint32_t(now_ms-harmony_requested_ms_)>=kPatchConfirmationTimeoutMs) {
            harmony_pending_=false;
            result(UiCommandState::Rejected,harmony_id_,"HARMONY NOT CONFIRMED; OWNER RETAINED");
        } else if(!harmony_pending_ && (!harmony_meta_valid_ || h_pack!=last_harmony_pack_)) {
            syncHarmony(h->configuration);
        }
        harmony::State next=*h;
        next.pending=harmony_pending_;
        const bool h_changed=!harmony_meta_valid_ || h_pack!=last_harmony_pack_ ||
            next.revision!=last_harmony_state_.revision || next.errors!=last_harmony_state_.errors ||
            next.rejected!=last_harmony_state_.rejected || next.admitted!=last_harmony_state_.admitted ||
            next.identity!=last_harmony_state_.identity || next.count!=last_harmony_state_.count ||
            next.input!=last_harmony_state_.input || next.voices!=last_harmony_state_.voices ||
            next.capacity!=last_harmony_state_.capacity || next.result!=last_harmony_state_.result ||
            next.last_admitted!=last_harmony_state_.last_admitted || next.available!=last_harmony_state_.available ||
            next.pending!=last_harmony_state_.pending || next.notes[0]!=last_harmony_state_.notes[0] ||
            next.notes[1]!=last_harmony_state_.notes[1] || next.notes[2]!=last_harmony_state_.notes[2] ||
            next.notes[3]!=last_harmony_state_.notes[3];
        model_.live_harmony=next;
        if(h_changed) {
            harmony_meta_valid_=true;
            last_harmony_pack_=h_pack;
            last_harmony_state_=next;
            model_.bumpRevision();
        }
    }
    // MIDI publication does not advance stateRevision. Inspect flags every tick.
    auto& d=model_.diagnostics();
    if(d.max_voices!=backend_.voiceCapacity()) model_.bumpRevision();
    d.max_voices=backend_.voiceCapacity();
    const auto& s=backend_.state();
    const bool midi=(s.flags&link::kUsbConnected)!=0;
    const bool audio=backend_.connected() && (s.flags&link::kAudioLive);
    const char* usb_status=backend_.midiError()?"ERROR":midi?"CONNECTED":"DISCONNECTED";
    if(d.midi_connected!=midi || d.audio_live!=audio || std::strcmp(d.usb_status,usb_status)!=0 || std::strcmp(d.amy_status,backend_.status())!=0) model_.bumpRevision();
    d.midi_connected=midi; d.audio_live=audio;
    d.amy_status=backend_.status(); d.i2s_status=audio?"RUN":"NOT LIVE";
    d.usb_status=usb_status;
    d.uptime_ms=now_ms;
    serviceMidi();
    const bool now_usable=usable();
    if(now_usable!=last_usable_) {
        last_usable_=now_usable;
        model_.bumpRevision();
    }
}
}
