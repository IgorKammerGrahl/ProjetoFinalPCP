#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "config.hpp"

namespace fire {

// Grade W x H guardada num único std::vector<uint8_t> contíguo, com uma borda
// de 1 célula EMPTY em volta (layout (W+2) x (H+2)).
//
// Por que a borda: a regra diz que fora da grade conta como EMPTY. Com a borda
// sempre EMPTY, o kernel lê os 4 vizinhos sem nenhum teste de limite, e o laço
// interno fica igual para todas as células. A borda nunca é escrita.
//
// O índice LÓGICO de uma célula (usado no hash do RNG) é y*W + x, sem borda:
// assim o sorteio não depende de detalhes de layout.
struct Grid {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> cells;

    Grid() = default;
    Grid(int w, int h);

    [[nodiscard]] std::size_t stride() const { return static_cast<std::size_t>(width) + 2; }
    [[nodiscard]] std::size_t index(int x, int y) const {
        return (static_cast<std::size_t>(y) + 1) * stride() + static_cast<std::size_t>(x) + 1;
    }
    [[nodiscard]] std::uint8_t at(int x, int y) const { return cells[index(x, y)]; }
    [[nodiscard]] std::uint8_t* data() { return cells.data(); }
    [[nodiscard]] const std::uint8_t* data() const { return cells.data(); }
};

// Lado do quadrado central onde o fogo começa (limitado ao tamanho da grade).
inline constexpr int kIgnitionSide = 8;

// Cada célula vira TREE com probabilidade `density` (sorteio por hash, logo
// determinístico); depois as árvores do quadrado central viram BURNING.
[[nodiscard]] Grid make_initial_grid(const Config& cfg);

struct Census {
    std::int64_t empty = 0;
    std::int64_t tree = 0;
    std::int64_t burning = 0;
    std::int64_t burnt = 0;
};
[[nodiscard]] Census census(const Grid& g);

// FNV-1a de 64 bits sobre o interior da grade (linha a linha, sem a borda).
// Duas grades com o mesmo checksum são, na prática, idênticas bit a bit.
[[nodiscard]] std::uint64_t checksum(const Grid& g);

[[nodiscard]] bool any_burning(const Grid& g);

// Frame PPM binário (P6), 1 pixel por célula, já com as cores finais:
// EMPTY marrom, TREE verde, BURNING laranja, BURNT cinza escuro.
void write_ppm(const Grid& g, const std::string& path);

}  // namespace fire
