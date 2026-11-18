#pragma once

#include <cstdint>

#include "config.hpp"
#include "grid.hpp"

namespace fire {

struct RunResult {
    double seconds = 0.0;  // só o laço de gerações: sem inicialização e sem I/O
    std::uint32_t generations = 0;
    std::int64_t count_total = 0;  // soma do contador em todas as gerações
    Grid final_grid;
};

// Executa uma simulação completa a partir de uma cópia de `initial`.
// Se `write_frames` e cfg.frames_every > 0, grava frames PPM em cfg.frames_dir
// (o cronômetro fica pausado durante a escrita).
[[nodiscard]] RunResult run_simulation(const Config& cfg, const Grid& initial, bool write_frames);

// Número de threads que a execução usa (1 para a versão serial).
[[nodiscard]] int thread_count(const Config& cfg);

}  // namespace fire
