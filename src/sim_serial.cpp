#include "sim_serial.hpp"

#include "kernel.hpp"
#include "rng.hpp"

namespace fire {

namespace {

template <CountTarget Target>
std::int64_t sweep(const Config& cfg, const Grid& src, Grid& dst, std::uint32_t step) {
    const HashRng rng{cfg.seed, cfg.p_spread};
    const std::uint8_t* const in = src.data();
    std::uint8_t* const out = dst.data();
    const std::size_t stride = src.stride();
    const int width = src.width;
    const int height = src.height;
    // Em serial o contador é uma variável local comum: não há com quem competir.
    // Cada linha é contada num LocalCounter (incremento por célula, dentro do
    // laço do kernel) e o total da linha é somado aqui.
    std::int64_t count = 0;
    for (int y = 0; y < height; ++y) {
        count += update_row<Target>(in, out, stride, width, y, step, rng, LocalCounter{}).n;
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
