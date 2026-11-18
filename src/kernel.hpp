#pragma once

#include <cstddef>
#include <cstdint>

#include "cell.hpp"
#include "config.hpp"

namespace fire {

// Decide se a transição before -> after é um evento a ser contado.
// `if constexpr`: o teste é resolvido em tempo de compilação, sem custo no laço.
template <CountTarget Target>
[[nodiscard]] constexpr bool is_counted(std::uint8_t before, std::uint8_t after) {
    if constexpr (Target == CountTarget::Ignitions) {
        return before == TREE && after == BURNING;
    } else {
        return after == TREE;
    }
}

// Atualiza a linha `y` (0..H-1) de uma geração: lê de `src`, escreve em `dst`.
//
// É o mesmo kernel para a versão serial e para todas as variantes paralelas;
// o que muda entre elas é só QUEM chama (qual thread, qual linha) e o que
// `emit` faz quando uma célula deve ser contada. `emit` é chamado DENTRO do
// laço, uma vez por célula contada: é aí que cada estratégia de sincronização
// do contador mostra seu custo.
//
// `src` e `dst` são buffers com borda (ver Grid); `stride` = largura + 2.
// Se src == dst a atualização vira "in-place": as células à esquerda e acima
// já estão na geração nova quando são lidas como vizinhas. Isso é o bug
// demonstrado pela variante --update inplace.
template <CountTarget Target, class Rng, class Emit>
inline void update_row(const std::uint8_t* src, std::uint8_t* dst, std::size_t stride, int width,
                       int y, std::uint32_t step, Rng& rng, Emit&& emit) {
    const std::size_t base = (static_cast<std::size_t>(y) + 1) * stride + 1;
    const std::uint32_t logical_base =
        static_cast<std::uint32_t>(y) * static_cast<std::uint32_t>(width);

    for (int x = 0; x < width; ++x) {
        const std::size_t i = base + static_cast<std::size_t>(x);
        const std::uint8_t self = src[i];
        // Vizinhança de von Neumann. A borda EMPTY dispensa testes de limite.
        // `|` em vez de `||`: avalia os 4 vizinhos sem desvios (ver cell.hpp).
        const bool burning_neighbor = (src[i - stride] == BURNING) | (src[i + stride] == BURNING) |
                                      (src[i - 1] == BURNING) | (src[i + 1] == BURNING);
        const std::uint8_t next = transition(self, burning_neighbor, [&] {
            return rng.roll(step, logical_base + static_cast<std::uint32_t>(x));
        });
        dst[i] = next;
        if (is_counted<Target>(self, next)) emit();
    }
}

}  // namespace fire
