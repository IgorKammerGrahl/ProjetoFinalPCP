// Demonstração das condições de corrida (--demo-race N).
#include "demo.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>

#include "grid.hpp"
#include "runner.hpp"

namespace fire {

namespace {

std::string str(std::string_view s) { return std::string(s); }

void print_header(const Config& cfg, int threads) {
    std::printf("Demonstração de condição de corrida\n");
    std::printf("  grade %dx%d, %d gerações, density %.2f, p_spread %.2f, seed %llu\n",
                cfg.width, cfg.height, cfg.steps, cfg.density, cfg.p_spread,
                static_cast<unsigned long long>(cfg.seed));
    std::printf("  contando: %s | %d threads | schedule %s, chunk %d\n\n",
                str(to_string(cfg.count)).c_str(), threads, str(to_string(cfg.schedule)).c_str(),
                cfg.chunk);
}

// Parte 1: o mesmo contador, sem proteção.
void demo_counter(const Config& base, const Grid& initial, int runs) {
    Config cfg = base;
    cfg.update = Update::Double;
    cfg.counter = CounterKind::Reduction;
    const RunResult ref = run_simulation(cfg, initial, false);
    const std::uint64_t ref_sum = checksum(ref.final_grid);
    const auto expected = static_cast<long long>(ref.count_total);

    std::printf("1) Contador compartilhado sem proteção (--counter none)\n");
    std::printf("   esperado (calculado com reduction): %lld\n\n", expected);
    std::printf("   %-9s %15s %15s %9s   %s\n", "execução", "obtido", "perdidos", "perda",
                "grade");

    cfg.counter = CounterKind::None;
    int with_loss = 0;
    double min_loss = 100.0, max_loss = 0.0;
    for (int i = 1; i <= runs; ++i) {
        const RunResult r = run_simulation(cfg, initial, false);
        const auto got = static_cast<long long>(r.count_total);
        const long long lost = expected - got;
        const double pct = expected ? 100.0 * static_cast<double>(lost) / expected : 0.0;
        if (lost != 0) ++with_loss;
        min_loss = std::min(min_loss, pct);
        max_loss = std::max(max_loss, pct);
        std::printf("   %-9d %15lld %15lld %8.3f%%   %s\n", i, got, lost, pct,
                    checksum(r.final_grid) == ref_sum ? "idêntica" : "DIFERENTE");
    }
    std::printf("\n   %d de %d execuções perderam incrementos (perda entre %.3f%% e %.3f%%).\n",
                with_loss, runs, min_loss, max_loss);
    std::printf("   A grade sai idêntica: só o contador é compartilhado. Cada ++ é\n"
                "   ler-somar-escrever; quando duas threads leem o mesmo valor, as duas\n"
                "   escrevem valor+1 e um incremento some.\n\n");
}

// Parte 2: a grade lida e escrita no mesmo buffer.
void demo_inplace(const Config& base, const Grid& initial, int runs) {
    Config cfg = base;
    cfg.counter = CounterKind::Reduction;  // contador correto: o problema agora é a grade

    cfg.impl = Impl::Serial;
    cfg.update = Update::Double;
    const std::uint64_t serial_double = checksum(run_simulation(cfg, initial, false).final_grid);
    cfg.update = Update::InPlace;
    const RunResult serial_inplace = run_simulation(cfg, initial, false);
    const std::uint64_t serial_inplace_sum = checksum(serial_inplace.final_grid);

    std::printf("2) Grade atualizada in-place (--update inplace)\n");
    std::printf("   serial, double buffering : checksum %016llx\n",
                static_cast<unsigned long long>(serial_double));
    std::printf("   serial, in-place         : checksum %016llx  (determinístico, mas outro\n"
                "                              resultado: viés direcional da varredura)\n\n",
                static_cast<unsigned long long>(serial_inplace_sum));
    std::printf("   paralelo, in-place, schedule static, chunk 1:\n");
    std::printf("   %-9s %18s %15s   %s\n", "execução", "checksum", "contador", "comparação");

    // static,1 fixo (ignora --schedule): linhas vizinhas ficam com threads
    // diferentes e são processadas quase ao mesmo tempo. Com blocos contíguos,
    // as threads só disputam as linhas de fronteira, uma no começo e a outra no
    // fim do bloco: a ordem raramente muda, e numa execução curta a corrida
    // pode passar despercebida.
    cfg.impl = Impl::Omp;
    cfg.schedule = Schedule::Static;
    cfg.chunk = 1;
    std::set<std::uint64_t> distinct;
    for (int i = 1; i <= runs; ++i) {
        const RunResult r = run_simulation(cfg, initial, false);
        const std::uint64_t sum = checksum(r.final_grid);
        distinct.insert(sum);
        std::printf("   %-9d   %016llx %15lld   %s\n", i, static_cast<unsigned long long>(sum),
                    static_cast<long long>(r.count_total),
                    sum == serial_inplace_sum ? "= in-place serial" : "≠ in-place serial");
    }
    std::printf("\n   %zu resultado(s) distinto(s) em %d execuções paralelas.\n", distinct.size(),
                runs);
    std::printf("   Cada thread lê as linhas vizinhas enquanto outra thread pode estar\n"
                "   escrevendo nelas: o valor lido (antigo ou novo) depende do tempo\n"
                "   relativo das threads. Com double buffering o resultado é sempre o mesmo.\n");
}

}  // namespace

int run_demo_race(const Config& base) {
    Config cfg = base;
    cfg.impl = Impl::Omp;
    cfg.frames_every = 0;
    const int runs = cfg.demo_race;

    const Grid initial = make_initial_grid(cfg);
    const int threads = thread_count(cfg);
    print_header(cfg, threads);
    if (threads < 2) {
        std::printf("Aviso: com 1 thread não há corrida. Use OMP_NUM_THREADS >= 2.\n\n");
    }
    demo_counter(cfg, initial, runs);
    demo_inplace(cfg, initial, runs);
    return 0;
}

}  // namespace fire
