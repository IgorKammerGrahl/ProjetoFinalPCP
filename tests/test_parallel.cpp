// Testes de correção da versão paralela.
//
// 1. Double buffering + RNG por hash + reduction: resultado IDÊNTICO ao serial
//    (mesmo checksum da grade final, mesmo contador, mesmo número de gerações)
//    para qualquer número de threads e qualquer schedule.
// 2. Todas as estratégias de contador CORRETAS (todas menos `none`) dão o
//    mesmo resultado que o serial.
// 3. In-place com 1 thread é idêntico ao in-place serial (as linhas são
//    processadas na mesma ordem). Com mais threads o in-place é uma condição
//    de corrida: não há resultado "certo" para testar.
//
// As grades de teste são escolhidas para pegar erros de particionamento:
// tamanhos que não dividem pelo número de threads, menos linhas do que
// threads (threads sem trabalho), uma única linha e uma única célula.
#include <omp.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>
#include <vector>

#include "config.hpp"
#include "grid.hpp"
#include "runner.hpp"

using namespace fire;

namespace {

int g_failures = 0;
int g_comparisons = 0;

struct ScheduleCase {
    Schedule kind;
    int chunk;
};

constexpr ScheduleCase kAllSchedules[] = {
    {Schedule::Static, 0},  {Schedule::Static, 1},   {Schedule::Static, 7},
    {Schedule::Dynamic, 0}, {Schedule::Dynamic, 3},  {Schedule::Dynamic, 64},
    {Schedule::Guided, 0},  {Schedule::Guided, 5},
};
constexpr ScheduleCase kSomeSchedules[] = {
    {Schedule::Static, 0}, {Schedule::Static, 1}, {Schedule::Dynamic, 3}, {Schedule::Guided, 0}};

struct Scenario {
    const char* name;
    int width;
    int height;
    double density;
    double p_spread;
    int steps;
    bool until_extinct;
};

constexpr Scenario kScenarios[] = {
    {"333x257, 150 gerações", 333, 257, 0.85, 0.7, 150, false},
    {"200x200, até apagar", 200, 200, 0.82, 0.7, 0, true},
    {"64x5 (menos linhas que threads)", 64, 5, 0.9, 0.8, 40, false},
    {"257x1 (uma linha)", 257, 1, 1.0, 1.0, 300, false},
    {"1x1", 1, 1, 1.0, 1.0, 3, false},
};
// Menores, porque critical e lock com 2N threads (mais threads que CPUs) no
// modo `trees` são lentos de propósito.
constexpr Scenario kCounterScenarios[] = {
    {"160x97, 80 gerações", 160, 97, 0.85, 0.7, 80, false},
    {"64x5 (menos linhas que threads)", 64, 5, 0.9, 0.8, 40, false},
    {"1x1", 1, 1, 1.0, 1.0, 3, false},
};

constexpr CounterKind kCorrectCounters[] = {
    CounterKind::Critical,  CounterKind::Lock,   CounterKind::Atomic,
    CounterKind::Reduction, CounterKind::ReductionBranchless,
    CounterKind::Padded,    CounterKind::Unpadded,
};

std::vector<int> all_thread_counts() {
    const int n = omp_get_num_procs();
    std::vector<int> t = {1, 2, 3, 4, 7, n, 2 * n};  // 2n: mais threads que CPUs
    std::sort(t.begin(), t.end());
    t.erase(std::unique(t.begin(), t.end()), t.end());
    return t;
}

std::vector<int> some_thread_counts() {
    const int n = omp_get_num_procs();
    std::vector<int> t = {1, 3, n, 2 * n};
    std::sort(t.begin(), t.end());
    t.erase(std::unique(t.begin(), t.end()), t.end());
    return t;
}

Config make_config(const Scenario& s, CountTarget count, Update update) {
    Config cfg;
    cfg.width = s.width;
    cfg.height = s.height;
    cfg.density = s.density;
    cfg.p_spread = s.p_spread;
    cfg.steps = s.steps;
    cfg.until_extinct = s.until_extinct;
    cfg.seed = 2026;
    cfg.count = count;
    cfg.update = update;
    cfg.rng = RngKind::Hash;
    return cfg;
}

// Roda o serial como referência e compara com o paralelo em todas as
// combinações pedidas.
void compare_with_serial(const Scenario& s, CountTarget count, Update update,
                         std::span<const CounterKind> counters, const std::vector<int>& threads,
                         std::span<const ScheduleCase> schedules) {
    Config cfg = make_config(s, count, update);
    const Grid initial = make_initial_grid(cfg);

    cfg.impl = Impl::Serial;
    const RunResult ref = run_simulation(cfg, initial, false);
    const std::uint64_t ref_sum = checksum(ref.final_grid);

    cfg.impl = Impl::Omp;
    for (const int t : threads) {
        omp_set_num_threads(t);
        // Sem isso o teste "com 4 threads" poderia estar rodando com menos.
        if (thread_count(cfg) != t) {
            std::fprintf(stderr, "FALHOU: equipe com %d threads, esperado %d\n",
                         thread_count(cfg), t);
            ++g_failures;
        }
        for (const CounterKind counter : counters) {
            for (const ScheduleCase& sc : schedules) {
                cfg.counter = counter;
                cfg.schedule = sc.kind;
                cfg.chunk = sc.chunk;
                const RunResult r = run_simulation(cfg, initial, false);
                ++g_comparisons;

                const std::uint64_t sum = checksum(r.final_grid);
                if (sum != ref_sum || r.count_total != ref.count_total ||
                    r.generations != ref.generations) {
                    std::fprintf(
                        stderr,
                        "FALHOU [%s update=%s count=%s counter=%s threads=%d schedule=%s,%d]: "
                        "checksum %016llx vs %016llx, contador %lld vs %lld, gerações %u vs %u\n",
                        s.name, std::string(to_string(update)).c_str(),
                        std::string(to_string(count)).c_str(),
                        std::string(to_string(counter)).c_str(), t,
                        std::string(to_string(sc.kind)).c_str(), sc.chunk,
                        static_cast<unsigned long long>(sum),
                        static_cast<unsigned long long>(ref_sum),
                        static_cast<long long>(r.count_total),
                        static_cast<long long>(ref.count_total), r.generations, ref.generations);
                    ++g_failures;
                }
            }
        }
    }
}

}  // namespace

int main() {
    // Fixa a equipe no tamanho pedido (o runtime não pode reduzi-la).
    omp_set_dynamic(0);
    constexpr CounterKind kReduction[] = {CounterKind::Reduction};
    const CountTarget counts[] = {CountTarget::Ignitions, CountTarget::Trees};

    // 1. Matriz completa de threads x schedules (double + reduction).
    for (const Scenario& s : kScenarios) {
        for (const CountTarget c : counts) {
            compare_with_serial(s, c, Update::Double, kReduction, all_thread_counts(),
                                kAllSchedules);
        }
    }
    // 2. Todas as estratégias de contador corretas.
    for (const Scenario& s : kCounterScenarios) {
        for (const CountTarget c : counts) {
            compare_with_serial(s, c, Update::Double, kCorrectCounters, some_thread_counts(),
                                kSomeSchedules);
        }
    }
    // 3. In-place com 1 thread == in-place serial, em todos os schedules.
    for (const Scenario& s : kScenarios) {
        for (const CountTarget c : counts) {
            compare_with_serial(s, c, Update::InPlace, kReduction, {1}, kAllSchedules);
        }
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "%d de %d comparações falharam\n", g_failures, g_comparisons);
        return EXIT_FAILURE;
    }
    std::printf("test_parallel: %d comparações paralelo == serial, todas idênticas\n",
                g_comparisons);
    return EXIT_SUCCESS;
}
