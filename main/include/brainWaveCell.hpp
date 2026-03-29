#ifndef BRAIN_WAVE_CELL_HPP
#define BRAIN_WAVE_CELL_HPP

#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <unordered_map>
#include <vector>

#include <cadmium/modeling/celldevs/grid/cell.hpp>
#include <cadmium/modeling/celldevs/grid/config.hpp>

#include "brainWaveState.hpp"

using namespace cadmium::celldevs;

class brainWave : public GridCell<brainWaveState, double> {
public:
    explicit brainWave(
        const std::vector<int>& id,
        const std::shared_ptr<const GridCellConfig<brainWaveState, double>>& config
    )
        : GridCell<brainWaveState, double>(id, config),
          myId(id),
          gen(std::random_device{}()),
          uni01(0.0, 1.0) {}

    [[nodiscard]] brainWaveState localComputation(
        brainWaveState state,
        const std::unordered_map<std::vector<int>, NeighborData<brainWaveState, double>>& neighborhood
    ) const override {
        brainWaveState next = state;

        // Clear previous emitted batch at the start of the transition.
        next.current_outgoing.clear();

        if (next.is_neuron == 1) {
            advanceNeuron(next);
            return next;
        }

        const auto arrivals = gatherArrivals(myId, neighborhood);

        if (arrivals.empty()) {
            next.potential = REST_MV;
            next.sigma = std::numeric_limits<double>::infinity();
            return next;
        }

        // Sum contributions of the fresh arrivals only.
        //const double d = distFromOrigin(msg.nx, msg.ny);
        //if (d > 0.0) {
        //    sum += (msg.V0 + 70.0) / d;
        //}
        double sum = REST_MV;
        static constexpr double DISTANCE_SLOWDOWN = 10.0;
        for (const auto& msg : arrivals) {
            const double r = distFromOrigin(msg.nx, msg.ny);
            if (r > 0.0) {
                const double d_eff = 1.0 + (r - 1.0) / DISTANCE_SLOWDOWN;
                sum += (msg.V0 + 70.0) / d_eff;
            }
        }

        if (std::abs(sum) < EPS) sum = 0.0;
        if (std::abs(sum - REST_MV) < EPS) sum = REST_MV;
        next.potential = sum;

        // Emit the expansions induced by all distinct current arrivals.
        next.current_outgoing = expandAll(arrivals);

        if (next.current_outgoing.empty()) {
            next.sigma = std::numeric_limits<double>::infinity();
        } else {
            next.sigma = passiveDelay(next.current_outgoing);
        }

        return next;
    }

    [[nodiscard]] double outputDelay(const brainWaveState& state) const override {
        return state.sigma;
    }

private:
    static constexpr double REST_MV = -70.0;
    static constexpr double SPIKE_PEAK_MV = 30.0;
    static constexpr double DELTA_TAU_MS = 0.1;
    static constexpr double REFRACTORY_MS = 1.9;
    static constexpr double TRIANGLE_MS = 2.0;
    static constexpr double EPS = 1e-12;

    std::vector<int> myId;
    mutable std::mt19937 gen;
    mutable std::uniform_real_distribution<double> uni01;

    static int signum(int x) {
        if (x > 0) return 1;
        if (x < 0) return -1;
        return 0;
    }

    static double distFromOrigin(int nx, int ny) {
        return std::sqrt(static_cast<double>(nx * nx + ny * ny));
    }

    static double triangularVoltage(double age_ms) {
        if (age_ms < 0.0 || age_ms > TRIANGLE_MS) return REST_MV;
        if (age_ms <= 1.0) return REST_MV + 100.0 * age_ms;
        return SPIKE_PEAK_MV - 100.0 * (age_ms - 1.0);
    }

    void advanceNeuron(brainWaveState& state) const {
        state.tick += 1;
        state.current_outgoing.clear();

        if (state.firing == 1) {
            state.spike_age_ms += DELTA_TAU_MS;

            if (state.spike_age_ms > TRIANGLE_MS) {
                state.firing = 0;
                state.spike_age_ms = 0.0;
                state.potential = REST_MV;
                state.refractory_remaining_ms = REFRACTORY_MS;
            } else {
                state.potential = triangularVoltage(state.spike_age_ms);
            }
        } else {
            state.potential = REST_MV;

            if (state.refractory_remaining_ms > 0.0) {
                state.refractory_remaining_ms =
                    std::max(0.0, state.refractory_remaining_ms - DELTA_TAU_MS);
            } else {
                const bool fire_now = (uni01(gen) < state.p_fire);
                if (fire_now) {
                    state.firing = 1;
                    state.spike_age_ms = 0.0;
                    state.potential = triangularVoltage(0.0);
                }
            }
        }

        if (state.firing == 1) {
            const double Vemit = triangularVoltage(state.spike_age_ms);
            if (Vemit > REST_MV + 1e-12) {
                state.current_outgoing = {
                    WaveMsg( 1,  0, Vemit,  1,  0),
                    WaveMsg(-1,  0, Vemit, -1,  0),
                    WaveMsg( 0,  1, Vemit,  0,  1),
                    WaveMsg( 0, -1, Vemit,  0, -1)
                };
            }
        }

        state.sigma = DELTA_TAU_MS;
    }

    std::vector<WaveMsg> gatherArrivals(
        const std::vector<int>& currentId,
        const std::unordered_map<std::vector<int>, NeighborData<brainWaveState, double>>& neighborhood
    ) const {
        std::vector<WaveMsg> arrivals;

        for (const auto& kv : neighborhood) {
            const auto& neighborId = kv.first;
            if (!kv.second.state) continue;

            const auto& neighborState = *(kv.second.state);

            // Relative offset from current cell to neighbor.
            const int relx = neighborId[0] - currentId[0];
            const int rely = neighborId[1] - currentId[1];
            const int sx = signum(relx);
            const int sy = signum(rely);

            // We expect a packet traveling from that neighbor toward this cell.
            const int expected_tx = -sx;
            const int expected_ty = -sy;

            for (const auto& packet : neighborState.current_outgoing) {
                if (packet.tx == expected_tx && packet.ty == expected_ty) {
                    bool duplicate = false;
                    for (const auto& kept : arrivals) {
                        if (packet.nx == kept.nx &&
                            packet.ny == kept.ny &&
                            std::abs(packet.V0 - kept.V0) <= EPS) {
                            duplicate = true;
                            break;
                        }
                    }
                    if (!duplicate) {
                        arrivals.push_back(packet);
                    }
                }
            }
        }

        return arrivals;
    }

    static std::vector<WaveMsg> expandOne(const WaveMsg& incoming) {
        std::vector<WaveMsg> out;

        const int nx = incoming.nx;
        const int ny = incoming.ny;
        const double V0 = incoming.V0;

        if (nx != 0) {
            const int sx = signum(nx);
            const int nx2 = nx + sx;
            out.emplace_back(nx2, ny, V0, sx, 0);
        }

        if (ny != 0) {
            const int sy = signum(ny);
            const int ny2 = ny + sy;
            out.emplace_back(nx, ny2, V0, 0, sy);
        } else if (nx == 1 || nx == -1) {
            const int sx = signum(nx);
            out.emplace_back(sx,  1, V0, 0,  1);
            out.emplace_back(sx, -1, V0, 0, -1);
        }

        return out;
    }

    static std::vector<WaveMsg> expandAll(const std::vector<WaveMsg>& arrivals) {
        std::vector<WaveMsg> out;

        for (const auto& msg : arrivals) {
            const auto expanded = expandOne(msg);
            for (const auto& e : expanded) {
                bool duplicate = false;
                for (const auto& kept : out) {
                    if (e.nx == kept.nx &&
                        e.ny == kept.ny &&
                        std::abs(e.V0 - kept.V0) <= EPS &&
                        e.tx == kept.tx &&
                        e.ty == kept.ty) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) out.push_back(e);
            }
        }

        return out;
    }

    static double passiveDelay(const std::vector<WaveMsg>& outgoing) {
        if (outgoing.empty()) {
            return std::numeric_limits<double>::infinity();
        }

        // Special diagonal case from (±1,0)
        bool has_special_diag = false;
        bool has_axis = false;

        for (const auto& msg : outgoing) {
            if ((msg.nx == 1 || msg.nx == -1) && (msg.ny == 1 || msg.ny == -1)) {
                has_special_diag = true;
            }
            if ((std::abs(msg.tx) == 1 && msg.ty == 0) || (msg.tx == 0 && std::abs(msg.ty) == 1)) {
                has_axis = true;
            }
        }

        if (has_special_diag && !has_axis) {
            return DELTA_TAU_MS * (std::sqrt(2.0) - 1.0);
        }

        return DELTA_TAU_MS;
    }
};

#endif
