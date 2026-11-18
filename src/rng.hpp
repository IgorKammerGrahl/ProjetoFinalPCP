#pragma once

#include <cstdint>

namespace fire {

// splitmix64 (Steele, Lea e Flood): bijeção de 64 bits com ótima difusão.
// Usado aqui como função de hash, não como gerador com estado.
[[nodiscard]] constexpr std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// Usa os 53 bits mais altos como mantissa: double uniforme em [0, 1), exato.
[[nodiscard]] constexpr double to_unit_interval(std::uint64_t h) {
    return static_cast<double>(h >> 11) * 0x1.0p-53;
}

// RNG baseado em contador: u = hash(seed, step, idx).
//
// Não há estado: o número da célula `idx` na geração `step` é sempre o mesmo,
// seja qual for a thread que a processa, a ordem de processamento ou o
// schedule. É isso que torna a versão paralela comparável bit a bit com a
// serial. Também não há nada compartilhado entre threads: zero sincronização.
[[nodiscard]] constexpr double hash_uniform(std::uint64_t seed, std::uint32_t step,
                                            std::uint32_t idx) {
    const std::uint64_t key = (std::uint64_t{step} << 32) | idx;
    return to_unit_interval(splitmix64(seed ^ splitmix64(key)));
}

// "Geração -1": sorteios da inicialização (árvore ou vazio) usam este valor de
// step, para não coincidirem com os sorteios de propagação da geração 0.
inline constexpr std::uint32_t kInitStep = 0xFFFFFFFFu;

// Adaptador usado pelo kernel: sorteia "o fogo pega?" para uma célula.
struct HashRng {
    std::uint64_t seed;
    double p_spread;

    [[nodiscard]] bool roll(std::uint32_t step, std::uint32_t idx) const {
        return hash_uniform(seed, step, idx) < p_spread;
    }
};

}  // namespace fire
