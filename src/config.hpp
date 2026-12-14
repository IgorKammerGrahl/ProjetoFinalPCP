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

enum class Impl { Serial, Omp };

// Double: lê da geração atual (imutável) e escreve na próxima, depois troca.
// InPlace: lê e escreve na MESMA grade (variante com bug, para demonstração).
enum class Update { Double, InPlace };

enum class RngKind { Hash };

// Estratégia de sincronização do contador (versão paralela). Ver sim_omp.cpp.
enum class CounterKind {
    None,                 // ++ num contador compartilhado, sem proteção (corrida proposital)
    Critical,             // #pragma omp critical
    Lock,                 // omp_lock_t
    Atomic,               // #pragma omp atomic
    Reduction,            // reduction(+:) com a estrutura uniforme if (contado) ++n
    ReductionBranchless,  // reduction(+:) com n += contado (sem desvio)
    Padded,               // um contador por thread, cada um na sua linha de cache
    Unpadded,             // um contador por thread, vizinhos na mesma linha (false sharing)
};

// Política de distribuição das linhas entre as threads (schedule do OpenMP).
enum class Schedule { Static, Dynamic, Guided };

// O que o contador conta, célula a célula, dentro do laço:
//   Ignitions: árvores que pegaram fogo nesta geração (evento raro: só a frente do fogo)
//   Trees:     árvores que continuam de pé (evento frequente: ~density das células)
// O segundo regime existe para expor o custo da sincronização quando a seção
// crítica é executada milhões de vezes por geração.
enum class CountTarget { Ignitions, Trees };

template <class E, std::size_t N>
using NameTable = std::array<std::pair<std::string_view, E>, N>;

inline constexpr NameTable<Impl, 2> kImplNames{{
    {"serial", Impl::Serial},
    {"omp", Impl::Omp},
}};
inline constexpr NameTable<Update, 2> kUpdateNames{{
    {"double", Update::Double},
    {"inplace", Update::InPlace},
}};
inline constexpr NameTable<RngKind, 1> kRngNames{{{"hash", RngKind::Hash}}};
inline constexpr NameTable<CounterKind, 8> kCounterNames{{
    {"none", CounterKind::None},
    {"critical", CounterKind::Critical},
    {"lock", CounterKind::Lock},
    {"atomic", CounterKind::Atomic},
    {"reduction", CounterKind::Reduction},
    {"reduction-branchless", CounterKind::ReductionBranchless},
    {"padded", CounterKind::Padded},
    {"unpadded", CounterKind::Unpadded},
}};
inline constexpr NameTable<Schedule, 3> kScheduleNames{{
    {"static", Schedule::Static},
    {"dynamic", Schedule::Dynamic},
    {"guided", Schedule::Guided},
}};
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
inline std::string_view to_string(CounterKind v) { return name_of(kCounterNames, v); }
inline std::string_view to_string(Schedule v) { return name_of(kScheduleNames, v); }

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
    Impl impl = Impl::Omp;
    Update update = Update::Double;
    RngKind rng = RngKind::Hash;
    CountTarget count = CountTarget::Ignitions;
    CounterKind counter = CounterKind::Reduction;
    Schedule schedule = Schedule::Static;
    int chunk = 0;  // 0 = tamanho padrão da implementação para o schedule escolhido

    // Medição e saída
    int reps = 3;
    bool warmup = true;
    int frames_every = 0;  // 0 = sem frames
    std::string frames_dir = "frames";
    bool csv_header = false;
    bool help = false;
    int demo_race = 0;  // > 0: modo demonstração da condição de corrida, com N execuções
};

// Lança std::runtime_error com mensagem legível em caso de argumento inválido.
[[nodiscard]] Config parse_args(int argc, char** argv);
[[nodiscard]] std::string usage();

}  // namespace fire
