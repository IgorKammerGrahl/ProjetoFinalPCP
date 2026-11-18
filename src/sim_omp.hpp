#pragma once

#include <cstdint>

#include "config.hpp"
#include "grid.hpp"

namespace fire {

// Uma geração da simulação PARALELA (OpenMP): lê `src`, escreve `dst`.
// Devolve quantas células foram contadas (cfg.count) usando a estratégia de
// sincronização cfg.counter. As linhas são distribuídas entre as threads com
// o schedule cfg.schedule / cfg.chunk.
[[nodiscard]] std::int64_t omp_step(const Config& cfg, const Grid& src, Grid& dst,
                                    std::uint32_t step);

// Tamanho real da equipe de threads que uma região paralela recebe agora
// (pode diferir de OMP_NUM_THREADS se o runtime ajustar dinamicamente).
[[nodiscard]] int omp_team_size();

}  // namespace fire
