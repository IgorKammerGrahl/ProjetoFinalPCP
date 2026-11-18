// Versão paralela com OpenMP.
//
// POR QUE ESTA VERSÃO NÃO PRECISA DE NENHUMA SINCRONIZAÇÃO NA GRADE
// -----------------------------------------------------------------
// Double buffering separa leitura e escrita em dois buffers diferentes:
//
//  1. `in` (geração atual) só é LIDA durante a geração. Dado imutável pode ser
//     lido por qualquer número de threads ao mesmo tempo: não existe condição
//     de corrida sem pelo menos uma escrita concorrente.
//  2. `out` (próxima geração) é ESCRITA, mas cada iteração `y` escreve só a
//     linha `y`. Cada célula tem exatamente um escritor: as escritas são
//     disjuntas, então também não há corrida.
//  3. O RNG é um hash de (seed, geração, célula): não tem estado, então não há
//     nada compartilhado para proteger, e o número sorteado não depende de
//     qual thread processa a célula.
//
// O único ponto que exige coordenação entre threads é a TROCA dos buffers: a
// geração g+1 só pode começar quando todas as linhas da geração g estiverem
// escritas. Quem garante isso é a barreira implícita no fim do `parallel for`
// (que também faz o flush da memória). A troca acontece depois da região, já
// na thread inicial, e a próxima região só começa depois dela.
//
// O contador é a única variável escrita por todas as threads; ver
// count_reduction() para a estratégia correta e, na etapa (c), as erradas.
#include "sim_omp.hpp"

#include <omp.h>

#include "kernel.hpp"
#include "rng.hpp"

namespace fire {

namespace {

omp_sched_t to_omp(Schedule s) {
    switch (s) {
        case Schedule::Static:
            return omp_sched_static;
        case Schedule::Dynamic:
            return omp_sched_dynamic;
        case Schedule::Guided:
            return omp_sched_guided;
    }
    return omp_sched_static;
}

// Contador com `reduction(+ : count)`.
//
// O OpenMP dá a cada thread uma cópia PRIVADA de `count`, iniciada em 0; o
// `++count` do laço incrementa essa cópia, sem nenhuma sincronização. No fim
// do laço o runtime soma as cópias na variável original, uma vez por thread.
// É a forma correta e a mais barata: o incremento por célula continua dentro
// do laço, mas nenhum deles é compartilhado.
template <CountTarget Target>
std::int64_t count_reduction(const Config& cfg, const Grid& src, Grid& dst, std::uint32_t step) {
    const HashRng rng{cfg.seed, cfg.p_spread};
    const std::uint8_t* const in = src.data();
    std::uint8_t* const out = dst.data();
    const std::size_t stride = src.stride();
    const int width = src.width;
    const int height = src.height;
    std::int64_t count = 0;

    // parallel for : cria a equipe de threads e divide as iterações (linhas).
    // schedule(runtime): a política vem de omp_set_schedule() (ver omp_step),
    //     assim um único laço serve para static, dynamic e guided.
    // default(none): obriga a declarar como cada variável é compartilhada;
    //     nada fica compartilhado "por acidente".
    // shared(...): tudo aqui é somente leitura durante a geração (os ponteiros
    //     em si não mudam; o que se escreve é o conteúdo de `out`, linha a linha).
    // reduction(+ : count): ver comentário acima.
#pragma omp parallel for schedule(runtime) default(none) \
    shared(in, out, stride, width, height, step, rng) reduction(+ : count)
    for (int y = 0; y < height; ++y) {
        // Dentro da região, `count` é a cópia privada desta thread. A linha é
        // contada célula a célula num LocalCounter (num registrador) e somada
        // à cópia privada: é exatamente a mesma linha de código do serial,
        // e chama a mesma instanciação do kernel.
        count += update_row<Target>(in, out, stride, width, y, step, rng, LocalCounter{}).n;
    }
    // Barreira implícita aqui: todas as linhas de `out` estão escritas.
    return count;
}

}  // namespace

std::int64_t omp_step(const Config& cfg, const Grid& src, Grid& dst, std::uint32_t step) {
    // Define a política que `schedule(runtime)` vai usar nas próximas regiões.
    // chunk <= 0 significa "tamanho padrão": static = um bloco contíguo por
    // thread; dynamic = 1 linha por vez; guided = blocos decrescentes.
    omp_set_schedule(to_omp(cfg.schedule), cfg.chunk);

    switch (cfg.count) {
        case CountTarget::Ignitions:
            return count_reduction<CountTarget::Ignitions>(cfg, src, dst, step);
        case CountTarget::Trees:
            return count_reduction<CountTarget::Trees>(cfg, src, dst, step);
    }
    return 0;
}

int omp_team_size() {
    int n = 0;
#pragma omp parallel default(none) shared(n)
    {
        // Só uma thread escreve; a barreira implícita no fim do `single`
        // (e o fim da região) tornam o valor visível depois.
#pragma omp single
        n = omp_get_num_threads();
    }
    return n;
}

}  // namespace fire
