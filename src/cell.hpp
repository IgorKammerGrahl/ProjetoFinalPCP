#pragma once

#include <cstdint>

namespace fire {

// Estados de uma célula. Um byte por célula: a grade 4096x4096 ocupa 16 MiB,
// o que importa para a discussão de cache (L3) e banda de memória.
enum Cell : std::uint8_t {
    EMPTY = 0,
    TREE = 1,
    BURNING = 2,
    BURNT = 3,
};

// Regra de transição do autômato: função PURA.
//
// O resultado depende só dos argumentos: estado da célula, se existe ao menos
// um vizinho BURNING, e do sorteio `roll` (callable que devolve bool). Não lê
// nem escreve nada compartilhado, então pode ser chamada por qualquer thread
// sem sincronização e é exatamente a mesma na versão serial e na paralela.
//
// O sorteio é passado como callable para ser avaliado SÓ quando importa
// (árvore com vizinho em chamas). Com o RNG baseado em hash isso não altera o
// resultado, porque o número sorteado para (seed, geração, célula) não depende
// de quantos sorteios aconteceram antes; só evita trabalho inútil.
//
// Por que a forma "candidato / resto" em vez de um switch por estado:
// os estados TREE/EMPTY aparecem misturados ao acaso na grade, então um
// desvio do tipo "se for TREE" é imprevisível para o processador (~40% de
// erro de previsão com density 0.6, ~15-20 ciclos perdidos a cada erro).
// Aqui o único desvio é "árvore com vizinho queimando", que é raro (só a
// frente do fogo) e por isso quase sempre previsto corretamente; o resto vira
// uma seleção sem desvio (cmov). Medido no serial, 4096², density 0.6:
// 3,7 ns/célula com o switch, 1,3 ns/célula nesta forma (2,8x mais rápido).
template <class Roll>
[[nodiscard]] constexpr std::uint8_t transition(std::uint8_t self, bool burning_neighbor,
                                                Roll&& roll) {
    if ((self == TREE) & burning_neighbor) [[unlikely]] {
        return roll() ? BURNING : TREE;  // único caso aleatório
    }
    // BURNING -> BURNT; EMPTY, TREE (sem fogo ao lado) e BURNT não mudam.
    return self == BURNING ? std::uint8_t{BURNT} : self;
}

}  // namespace fire
