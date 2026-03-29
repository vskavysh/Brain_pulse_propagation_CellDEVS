#ifndef BRAIN_WAVE_STATE_HPP
#define BRAIN_WAVE_STATE_HPP

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

#if __has_include(<nlohmann/json.hpp>)
#include <nlohmann/json.hpp>
#elif __has_include(<json.hpp>)
#include <json.hpp>
#else
#error "nlohmann/json.hpp not found."
#endif

struct WaveMsg {
    int nx;
    int ny;
    double V0;
    int tx;
    int ty;

    WaveMsg() : nx(0), ny(0), V0(-70.0), tx(0), ty(0) {}
    WaveMsg(int nx_, int ny_, double V0_, int tx_, int ty_)
        : nx(nx_), ny(ny_), V0(V0_), tx(tx_), ty(ty_) {}
};

inline bool operator!=(const WaveMsg& a, const WaveMsg& b) {
    return a.nx != b.nx ||
           a.ny != b.ny ||
           std::abs(a.V0 - b.V0) > 1e-12 ||
           a.tx != b.tx ||
           a.ty != b.ty;
}

struct brainWaveState {
    double potential;

    int firing;
    int is_neuron;
    double p_fire;

    double spike_age_ms;
    double refractory_remaining_ms;

    double sigma;

    std::uint64_t tick;

    std::vector<WaveMsg> current_outgoing;

    brainWaveState()
        : potential(-70.0),
          firing(0),
          is_neuron(0),
          p_fire(0.02),
          spike_age_ms(0.0),
          refractory_remaining_ms(0.0),
          sigma(std::numeric_limits<double>::infinity()),
          tick(0),
          current_outgoing() {}
};

inline bool operator!=(const brainWaveState& a, const brainWaveState& b) {
    if (std::abs(a.potential - b.potential) > 1e-12) return true;
    if (a.firing != b.firing) return true;
    if (a.is_neuron != b.is_neuron) return true;
    if (std::abs(a.p_fire - b.p_fire) > 1e-12) return true;
    if (std::abs(a.spike_age_ms - b.spike_age_ms) > 1e-12) return true;
    if (std::abs(a.refractory_remaining_ms - b.refractory_remaining_ms) > 1e-12) return true;
    if (std::abs(a.sigma - b.sigma) > 1e-12) return true;
    if (a.tick != b.tick) return true;
    if (a.current_outgoing.size() != b.current_outgoing.size()) return true;

    for (std::size_t i = 0; i < a.current_outgoing.size(); ++i) {
        if (a.current_outgoing[i] != b.current_outgoing[i]) return true;
    }

    return false;
}

inline std::ostream& operator<<(std::ostream& os, const brainWaveState& s) {
    double out = s.potential;
    if (std::abs(out) < 1e-12) out = 0.0;
    if (std::abs(out + 70.0) < 1e-12) out = -70.0;
    os << out;
    return os;
}

inline void from_json(const nlohmann::json& j, brainWaveState& s) {
    s = brainWaveState();

    if (j.contains("potential")) j.at("potential").get_to(s.potential);
    if (j.contains("firing")) j.at("firing").get_to(s.firing);
    if (j.contains("is_neuron")) j.at("is_neuron").get_to(s.is_neuron);
    if (j.contains("p_fire")) j.at("p_fire").get_to(s.p_fire);
}
#endif
