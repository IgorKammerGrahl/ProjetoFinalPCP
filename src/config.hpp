#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace fire {

// ---------------------------------------------------------------------------
// Variantes selecionáveis pela linha de comando. Cada enum tem uma tabela de
// nomes usada tanto para ler o argumento quanto para escrever o CSV, para que
// o nome na saída seja sempre exatamente o que se passa na entrada.
// ---------------------------------------------------------------------------

enum class Impl { Serial };
enum class Update { Double };
enum class RngKind { Hash };

// O que o contador conta, célula a célula, dentro do laço:
//   Ignitions: árvores que pegaram fogo nesta geração (evento raro: só a frente do fogo)
//   Trees:     árvores que continuam de pé (evento frequente: ~density das células)
// O segundo regime existe para expor o custo da sincronização quando a seção
// crítica é executada milhões de vezes por geração.
enum class CountTarget { Ignitions, Trees };

template <class E, std::size_t N>
using NameTable = std::array<std::pair<std::string_view, E>, N>;

inline constexpr NameTable<Impl, 1> kImplNames{{{"serial", Impl::Serial}}};
inline constexpr NameTable<Update, 1> kUpdateNames{{{"double", Update::Double}}};
inline constexpr NameTable<RngKind, 1> kRngNames{{{"hash", RngKind::Hash}}};
inline constexpr NameTable<CountTarget, 2> kCountNames{{
    {"ignitions", CountTarget::Ignitions},
    {"trees", CountTarget::Trees},
}};

template <class E, std::size_t N>
[[nodiscard]] constexpr std::string_view name_of(const NameTable<E, N>& table, E value) {
    for (const auto& [name, e] : table) {
        if (e == value) return name;
    }
    return "?";
}

inline std::string_view to_string(Impl v) { return name_of(kImplNames, v); }
inline std::string_view to_string(Update v) { return name_of(kUpdateNames, v); }
inline std::string_view to_string(RngKind v) { return name_of(kRngNames, v); }
inline std::string_view to_string(CountTarget v) { return name_of(kCountNames, v); }

struct Config {
    // Modelo
    int width = 4096;
    int height = 4096;
    // density 0.85: com p_spread 0.7 o limiar de percolação medido fica em ~0.80
    // (results/plots/percolation.png). Abaixo dele o fogo se apaga perto da
    // ignição; 0.85 é claramente supercrítico e ainda deixa bolsões intactos.
    double density = 0.85;
    double p_spread = 0.7;
    std::uint64_t seed = 42;

    // Execução
    int steps = 500;             // gerações fixas: trabalho comparável entre execuções
    bool until_extinct = false;  // ignora `steps` e roda até não haver mais fogo
    Impl impl = Impl::Serial;
    Update update = Update::Double;
    RngKind rng = RngKind::Hash;
    CountTarget count = CountTarget::Ignitions;

    // Medição e saída
    int reps = 3;
    bool warmup = true;
    int frames_every = 0;  // 0 = sem frames
    std::string frames_dir = "frames";
    bool csv_header = false;
    bool help = false;
};

// Lança std::runtime_error com mensagem legível em caso de argumento inválido.
[[nodiscard]] Config parse_args(int argc, char** argv);
[[nodiscard]] std::string usage();

}  // namespace fire
