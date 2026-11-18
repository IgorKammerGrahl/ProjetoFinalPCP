#pragma once

#include <cstdint>

#include "config.hpp"
#include "grid.hpp"

namespace fire {

// Uma geração da simulação SERIAL: lê `src` (geração atual), escreve `dst`
// (próxima geração). Devolve quantas células foram contadas (cfg.count).
//
// É a referência de correção (o paralelo tem que dar o mesmo checksum) e o
// baseline do speedup. Compilada sem -fopenmp (ver CMakeLists.txt).
[[nodiscard]] std::int64_t serial_step(const Config& cfg, const Grid& src, Grid& dst,
                                       std::uint32_t step);

}  // namespace fire
