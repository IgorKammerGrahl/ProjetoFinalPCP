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

// ---------------------------------------------------------------------------
// Emissores: o que o kernel faz quando uma célula deve ser contada.
//
// Estrutura UNIFORME: o kernel faz `if (contado) emit();` para todas as
// estratégias. Assim, a diferença de tempo entre duas estratégias é só o custo
// do que cada `emit()` faz (sincronização), e não da forma do laço.
//
// A exceção proposital é BranchlessCounter (variante `reduction-branchless`),
// que recebe o bool e soma 0 ou 1, sem desvio. Só um acumulador PRIVADO pode
// fazer isso: somar 0 num contador compartilhado protegido custaria uma
// sincronização por célula, contada ou não.
// ---------------------------------------------------------------------------

// Contador privado de quem chama o kernel (versão serial e variante
// `reduction`). Como é passado e devolvido POR VALOR, dentro do kernel ele é
// uma variável local: o compilador o mantém num registrador durante a linha.
struct LocalCounter {
    std::int64_t n = 0;
    void operator()() { ++n; }
};

// Contador privado sem desvio: n += contado.
struct BranchlessCounter {
    std::int64_t n = 0;
    void add(bool counted) { n += counted; }
};

template <class E>
concept BranchlessEmitter = requires(E e, bool b) { e.add(b); };

// Atualiza a linha `y` (0..H-1) de uma geração: lê de `src`, escreve em `dst`.
//
// É o mesmo kernel para a versão serial e para todas as variantes paralelas;
// o que muda entre elas é só QUEM chama (qual thread, qual linha) e o que
// `emit` faz quando uma célula deve ser contada. `emit` é chamado DENTRO do
// laço, uma vez por célula contada: é aí que cada estratégia de sincronização
// do contador mostra seu custo. O emissor é devolvido no fim (por valor), o
// que permite a um contador local voltar com o total da linha.
//
// `src` e `dst` são buffers com borda (ver Grid); `stride` = largura + 2.
// Se src == dst a atualização vira "in-place": as células à esquerda e acima
// já estão na geração nova quando são lidas como vizinhas. Isso é o bug
// demonstrado pela variante --update inplace.
//
// Por que `noinline`: medição, não estética. Quando o kernel era inlinado, o
// GCC escolhia modos de endereçamento diferentes conforme o contexto de quem
// chamava: no serial, as 4 comparações com vizinhos usavam endereço indexado
// (cada uma vira 2 micro-operações na CPU), no paralelo só 2. Resultado: o
// paralelo com 1 thread era 19% mais rápido que o serial, só por sorte de
// codegen, o que inflaria todo speedup. Sem inline, o kernel é compilado uma
// única vez por combinação de parâmetros de template; o serial e o `reduction`
// usam a MESMA instanciação, ou seja, os mesmos bytes de código de máquina.
// O custo é uma chamada de função por linha (milhares de células): desprezível.
template <CountTarget Target, class Rng, class Emit>
[[gnu::noinline]] inline Emit update_row(const std::uint8_t* src, std::uint8_t* dst,
                                         std::size_t stride, int width, int y,
                                         std::uint32_t step, Rng& rng, Emit emit) {
    const std::size_t base = (static_cast<std::size_t>(y) + 1) * stride + 1;
    const std::uint32_t logical_base =
        static_cast<std::uint32_t>(y) * static_cast<std::uint32_t>(width);

    for (int x = 0; x < width; ++x) {
        const std::size_t i = base + static_cast<std::size_t>(x);
        const std::uint8_t self = src[i];
        // Vizinhança de von Neumann. A borda EMPTY dispensa testes de limite.
        // OR dos 4 bytes e teste do bit de BURNING (ver cell.hpp): sem desvios
        // e sem comparações encadeadas.
        const bool burning_neighbor =
            any_burning(src[i - stride], src[i + stride], src[i - 1], src[i + 1]);
        const std::uint8_t next = transition(self, burning_neighbor, [&] {
            return rng.roll(step, logical_base + static_cast<std::uint32_t>(x));
        });
        dst[i] = next;

        const bool counted = is_counted<Target>(self, next);
        if constexpr (BranchlessEmitter<Emit>) {
            emit.add(counted);  // soma 0 ou 1: nenhum desvio
        } else if (counted) {
            emit();  // estrutura uniforme: um desvio por célula
        }
    }
    return emit;
}

}  // namespace fire
