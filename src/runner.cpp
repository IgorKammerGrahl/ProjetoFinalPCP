#include "runner.hpp"

#include <omp.h>

#include <cstdio>
#include <string>
#include <utility>

#include "sim_omp.hpp"
#include "sim_serial.hpp"

namespace fire {

namespace {

std::int64_t do_step(const Config& cfg, const Grid& src, Grid& dst, std::uint32_t gen) {
    switch (cfg.impl) {
        case Impl::Serial:
            return serial_step(cfg, src, dst, gen);
        case Impl::Omp:
            return omp_step(cfg, src, dst, gen);
    }
    return 0;
}

std::string frame_path(const Config& cfg, std::uint32_t gen) {
    char name[32];
    std::snprintf(name, sizeof name, "frame_%06u.ppm", gen);
    return cfg.frames_dir + "/" + name;
}

}  // namespace

int thread_count(const Config& cfg) {
    switch (cfg.impl) {
        case Impl::Serial:
            return 1;
        case Impl::Omp:
            return omp_team_size();
    }
    return 1;
}

RunResult run_simulation(const Config& cfg, const Grid& initial, bool write_frames) {
    // Double buffering: `cur` é a geração atual (só lida), `nxt` recebe a
    // próxima. As cópias acontecem FORA da medição e já tocam todas as páginas
    // de memória, então nenhum page fault cai dentro do tempo medido.
    // A borda de `nxt` já vem EMPTY da cópia e nunca é escrita.
    //
    // In-place (variante com bug): só existe `cur`; o passo lê e escreve nele.
    const bool inplace = cfg.update == Update::InPlace;
    Grid cur = initial;
    Grid nxt = inplace ? Grid{} : initial;

    const bool frames = write_frames && cfg.frames_every > 0;
    // Até apagar: cada árvore queima uma única vez e uma geração sem ignição
    // extingue o fogo, então W*H + 1 gerações é um teto que nunca é atingido.
    const std::uint64_t max_gen =
        cfg.until_extinct
            ? static_cast<std::uint64_t>(cfg.width) * static_cast<std::uint64_t>(cfg.height) + 1
            : static_cast<std::uint64_t>(cfg.steps);

    if (frames) write_ppm(cur, frame_path(cfg, 0));

    RunResult r;
    std::uint32_t gen = 0;
    double t0 = omp_get_wtime();  // relógio de parede (wall clock)
    while (gen < max_gen) {
        if (inplace) {
            // Origem e destino são a mesma grade: a leitura de um vizinho pode
            // ver o valor antigo ou o já atualizado, conforme a ordem (serial)
            // ou o tempo relativo das threads (paralelo).
            r.count_total += do_step(cfg, cur, cur, gen);
        } else {
            r.count_total += do_step(cfg, cur, nxt, gen);
            // A próxima geração vira a atual. std::swap troca só os ponteiros
            // internos dos vectors: O(1), nenhum byte da grade é copiado.
            std::swap(cur, nxt);
        }
        ++gen;

        const bool want_frame = frames && gen % static_cast<std::uint32_t>(cfg.frames_every) == 0;
        if (want_frame || cfg.until_extinct) {
            // Pausa o cronômetro: escrita de frame e teste de extinção não
            // fazem parte da simulação que estamos medindo.
            r.seconds += omp_get_wtime() - t0;
            if (want_frame) write_ppm(cur, frame_path(cfg, gen));
            const bool extinct = cfg.until_extinct && !any_burning(cur);
            t0 = omp_get_wtime();
            if (extinct) break;
        }
    }
    r.seconds += omp_get_wtime() - t0;

    if (frames && gen % static_cast<std::uint32_t>(cfg.frames_every) != 0) {
        write_ppm(cur, frame_path(cfg, gen));  // garante o estado final no GIF
    }
    r.generations = gen;
    r.final_grid = std::move(cur);
    return r;
}

}  // namespace fire
