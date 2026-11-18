#include "grid.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>

#include "cell.hpp"
#include "rng.hpp"

namespace fire {

Grid::Grid(int w, int h)
    : width(w),
      height(h),
      cells((static_cast<std::size_t>(w) + 2) * (static_cast<std::size_t>(h) + 2), EMPTY) {}

Grid make_initial_grid(const Config& cfg) {
    Grid g(cfg.width, cfg.height);
    for (int y = 0; y < g.height; ++y) {
        for (int x = 0; x < g.width; ++x) {
            const auto idx = static_cast<std::uint32_t>(y) * static_cast<std::uint32_t>(g.width) +
                             static_cast<std::uint32_t>(x);
            const bool tree = hash_uniform(cfg.seed, kInitStep, idx) < cfg.density;
            g.cells[g.index(x, y)] = tree ? TREE : EMPTY;
        }
    }

    const int side = std::min({kIgnitionSide, g.width, g.height});
    const int x0 = (g.width - side) / 2;
    const int y0 = (g.height - side) / 2;
    for (int y = y0; y < y0 + side; ++y) {
        for (int x = x0; x < x0 + side; ++x) {
            auto& c = g.cells[g.index(x, y)];
            if (c == TREE) c = BURNING;
        }
    }
    return g;
}

Census census(const Grid& g) {
    Census c;
    for (int y = 0; y < g.height; ++y) {
        const std::uint8_t* row = g.data() + g.index(0, y);
        for (int x = 0; x < g.width; ++x) {
            switch (row[x]) {
                case EMPTY: ++c.empty; break;
                case TREE: ++c.tree; break;
                case BURNING: ++c.burning; break;
                case BURNT: ++c.burnt; break;
                default: throw std::logic_error("estado de célula inválido");
            }
        }
    }
    return c;
}

std::uint64_t checksum(const Grid& g) {
    std::uint64_t h = 0xcbf29ce484222325ull;  // FNV offset basis
    for (int y = 0; y < g.height; ++y) {
        const std::uint8_t* row = g.data() + g.index(0, y);
        for (int x = 0; x < g.width; ++x) {
            h ^= row[x];
            h *= 0x100000001b3ull;  // FNV prime
        }
    }
    return h;
}

bool any_burning(const Grid& g) {
    // A borda é sempre EMPTY, então varrer o buffer inteiro é equivalente.
    return std::find(g.cells.begin(), g.cells.end(), std::uint8_t{BURNING}) != g.cells.end();
}

void write_ppm(const Grid& g, const std::string& path) {
    // Indexada pelo valor do estado (ver cell.hpp). Valores que não são
    // estados válidos saem em magenta: um bug ficaria visível no frame.
    static constexpr std::array<std::uint8_t, 3> kInvalid{255, 0, 255};
    static constexpr std::array<std::array<std::uint8_t, 3>, 8> kPalette{{
        {101, 67, 33},  // 0 EMPTY: marrom (solo)
        {34, 139, 34},  // 1 TREE: verde
        {255, 140, 0},  // 2 BURNING: laranja
        kInvalid,
        {60, 60, 60},   // 4 BURNT: cinza escuro
        kInvalid,
        kInvalid,
        kInvalid,
    }};
    static_assert(EMPTY == 0 && TREE == 1 && BURNING == 2 && BURNT == 4);

    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("não foi possível criar " + path);
    out << "P6\n" << g.width << ' ' << g.height << "\n255\n";

    std::vector<std::uint8_t> line(static_cast<std::size_t>(g.width) * 3);
    for (int y = 0; y < g.height; ++y) {
        const std::uint8_t* row = g.data() + g.index(0, y);
        for (int x = 0; x < g.width; ++x) {
            const auto& rgb = kPalette[row[x] & 7u];
            std::copy(rgb.begin(), rgb.end(), line.begin() + static_cast<std::ptrdiff_t>(x) * 3);
        }
        out.write(reinterpret_cast<const char*>(line.data()),
                  static_cast<std::streamsize>(line.size()));
    }
    if (!out) throw std::runtime_error("erro ao escrever " + path);
}

}  // namespace fire
