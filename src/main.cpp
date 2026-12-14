#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>

#include "config.hpp"
#include "demo.hpp"
#include "grid.hpp"
#include "runner.hpp"

namespace {

using namespace fire;

// Variáveis de ambiente do OpenMP que afetam o desempenho vão para o CSV,
// para que cada linha diga exatamente em que condição foi medida.
std::string env_or_empty(const char* name) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : std::string();
}

// OMP_PLACES pode conter vírgulas ("{0,1},{2,3}"): protege com aspas.
std::string csv_field(std::string_view s) {
    if (s.find_first_of(",\"\n") == std::string_view::npos) return std::string(s);
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += '"';
        out += c;
    }
    return out + "\"";
}

void print_header() {
    std::cout << "impl,update,counter,count,schedule,chunk,rng,width,height,density,p_spread,"
                 "seed,steps,until_extinct,threads,omp_places,omp_proc_bind,rep,time_s,"
                 "generations,initial_trees,initial_burning,final_trees,count_total,checksum\n";
}

void print_row(const Config& cfg, int threads, int rep, const RunResult& r,
               const Census& initial, const Census& final_census) {
    // Colunas que não se aplicam à versão serial ficam vazias (NaN no pandas).
    const bool par = cfg.impl == Impl::Omp;
    std::cout << to_string(cfg.impl) << ',' << to_string(cfg.update) << ','
              << (par ? to_string(cfg.counter) : "") << ',' << to_string(cfg.count) << ','
              << (par ? to_string(cfg.schedule) : "") << ','
              << (par ? std::to_string(cfg.chunk) : "") << ',' << to_string(cfg.rng) << ','
              << cfg.width << ',' << cfg.height << ',' << cfg.density << ',' << cfg.p_spread
              << ',' << cfg.seed << ',' << cfg.steps << ',' << (cfg.until_extinct ? 1 : 0) << ','
              << threads << ','
              << csv_field(env_or_empty("OMP_PLACES")) << ','
              << csv_field(env_or_empty("OMP_PROC_BIND")) << ',' << rep << ',' << std::fixed
              << std::setprecision(6) << r.seconds << std::defaultfloat << ',' << r.generations
              << ',' << (initial.tree + initial.burning) << ',' << initial.burning << ','
              << final_census.tree << ',' << r.count_total << ',' << std::hex << std::setw(16)
              << std::setfill('0') << checksum(r.final_grid) << std::dec << std::setfill(' ')
              << '\n';
}

}  // namespace

int main(int argc, char** argv) {
    Config cfg;
    try {
        cfg = parse_args(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "erro: " << e.what() << "\n\n" << usage();
        return 2;
    }
    if (cfg.help) {
        std::cout << usage();
        return 0;
    }
    if (cfg.demo_race > 0) {
        try {
            return run_demo_race(cfg);
        } catch (const std::exception& e) {
            std::cerr << "erro: " << e.what() << '\n';
            return 1;
        }
    }

    try {
        // Inicialização fora de qualquer medição de tempo.
        const Grid initial = make_initial_grid(cfg);
        const Census initial_census = census(initial);

        if (cfg.frames_every > 0) std::filesystem::create_directories(cfg.frames_dir);
        if (cfg.csv_header) print_header();
        const int threads = thread_count(cfg);

        // Aquecimento: aquece caches, TLB e a frequência da CPU (turbo).
        // O resultado é descartado.
        if (cfg.warmup) (void)run_simulation(cfg, initial, false);

        for (int rep = 0; rep < cfg.reps; ++rep) {
            const RunResult r = run_simulation(cfg, initial, rep == 0);
            print_row(cfg, threads, rep, r, initial_census, census(r.final_grid));
        }
    } catch (const std::exception& e) {
        std::cerr << "erro: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
