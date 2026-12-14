#pragma once

#include "config.hpp"

namespace fire {

// --demo-race N: torna as condições de corrida visíveis no terminal.
//   Parte 1: contador compartilhado sem proteção (--counter none), N vezes,
//            comparado com o valor exato (reduction).
//   Parte 2: atualização in-place em paralelo, N vezes, comparada com o
//            in-place serial (determinístico) e com o double buffering.
// Devolve o código de saída do programa.
int run_demo_race(const Config& cfg);

}  // namespace fire
