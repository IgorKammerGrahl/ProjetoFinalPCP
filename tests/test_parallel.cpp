// Teste de correção da versão paralela: com double buffering, RNG por hash e
// contador por reduction, o resultado tem que ser IDÊNTICO ao serial (mesmo
// checksum da grade final, mesmo contador, mesmo número de gerações) para
// qualquer número de threads e qualquer schedule.
//
// As grades de teste são escolhidas para pegar erros de particionamento:
// tamanhos que não dividem pelo número de threads, menos linhas do que
// threads (threads sem trabalho), uma única linha e uma única célula.
#include <omp.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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

constexpr ScheduleCase kSchedules[] = {
    {Schedule::Static, 0},  {Schedule::Static, 1},   {Schedule::Static, 7},
    {Schedule::Dynamic, 0}, {Schedule::Dynamic, 3},  {Schedule::Dynamic, 64},
    {Schedule::Guided, 0},  {Schedule::Guided, 5},
};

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

std::vector<int> thread_counts() {
    const int n = omp_get_num_procs();
    std::vector<int> t = {1, 2, 3, 4, 7, n, 2 * n};  // 2n: mais threads que CPUs
    std::sort(t.begin(), t.end());
    t.erase(std::unique(t.begin(), t.end()), t.end());
    return t;
}

std::string describe(const Scenario& s, CountTarget count, int threads, const ScheduleCase& sc) {
    return std::string(s.name) + " count=" + std::string(to_string(count)) +
           " threads=" + std::to_string(threads) + " schedule=" +
           std::string(to_string(sc.kind)) + "," + std::to_string(sc.chunk);
}

void check_scenario(const Scenario& s, CountTarget count) {
    Config cfg;
    cfg.width = s.width;
    cfg.height = s.height;
    cfg.density = s.density;
    cfg.p_spread = s.p_spread;
    cfg.steps = s.steps;
    cfg.until_extinct = s.until_extinct;
    cfg.seed = 2026;
    cfg.count = count;
    cfg.update = Update::Double;
    cfg.rng = RngKind::Hash;
    cfg.counter = CounterKind::Reduction;

    const Grid initial = make_initial_grid(cfg);

    cfg.impl = Impl::Serial;
    const RunResult ref = run_simulation(cfg, initial, false);
    const std::uint64_t ref_sum = checksum(ref.final_grid);

    cfg.impl = Impl::Omp;
    for (const int threads : thread_counts()) {
        omp_set_num_threads(threads);
        // Sem isso o teste "com 4 threads" poderia estar rodando com menos.
        if (thread_count(cfg) != threads) {
            std::fprintf(stderr, "FALHOU: equipe com %d threads, esperado %d\n",
                         thread_count(cfg), threads);
            ++g_failures;
        }
        for (const ScheduleCase& sc : kSchedules) {
            cfg.schedule = sc.kind;
            cfg.chunk = sc.chunk;
            const RunResult r = run_simulation(cfg, initial, false);
            ++g_comparisons;

            const std::uint64_t sum = checksum(r.final_grid);
            if (sum != ref_sum || r.count_total != ref.count_total ||
                r.generations != ref.generations) {
                std::fprintf(stderr,
                             "FALHOU [%s]: checksum %016llx vs %016llx, contador %lld vs %lld, "
                             "gerações %u vs %u\n",
                             describe(s, count, threads, sc).c_str(),
                             static_cast<unsigned long long>(sum),
                             static_cast<unsigned long long>(ref_sum),
                             static_cast<long long>(r.count_total),
                             static_cast<long long>(ref.count_total), r.generations,
                             ref.generations);
                ++g_failures;
            }
        }
    }
}

}  // namespace

int main() {
    // Fixa a equipe no tamanho pedido (o runtime não pode reduzi-la).
    omp_set_dynamic(0);

    for (const Scenario& s : kScenarios) {
        check_scenario(s, CountTarget::Ignitions);
        check_scenario(s, CountTarget::Trees);
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "%d de %d comparações falharam\n", g_failures, g_comparisons);
        return EXIT_FAILURE;
    }
    std::printf("test_parallel: %d comparações paralelo == serial, todas idênticas\n",
                g_comparisons);
    return EXIT_SUCCESS;
}
