#include "sim_serial.hpp"

#include "kernel.hpp"
#include "rng.hpp"

namespace fire {

namespace {

template <CountTarget Target>
std::int64_t sweep(const Config& cfg, const Grid& src, Grid& dst, std::uint32_t step) {
    const HashRng rng{cfg.seed, cfg.p_spread};
    // Em serial o contador é uma variável local comum: não há com quem competir.
    std::int64_t count = 0;
    for (int y = 0; y < src.height; ++y) {
        update_row<Target>(src.data(), dst.data(), src.stride(), src.width, y, step, rng,
                           [&] { ++count; });
    }
    return count;
}

}  // namespace

std::int64_t serial_step(const Config& cfg, const Grid& src, Grid& dst, std::uint32_t step) {
    switch (cfg.count) {
        case CountTarget::Ignitions:
            return sweep<CountTarget::Ignitions>(cfg, src, dst, step);
        case CountTarget::Trees:
            return sweep<CountTarget::Trees>(cfg, src, dst, step);
    }
    return 0;  // inalcançável: o switch cobre todos os valores
}

}  // namespace fire
