// Versão paralela com OpenMP.
//
// POR QUE A GRADE NÃO PRECISA DE NENHUMA SINCRONIZAÇÃO (com --update double)
// -------------------------------------------------------------------------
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
// Com --update inplace, `in` e `out` são o MESMO buffer: a thread que processa
// a linha y lê as linhas y-1 e y+1, que outras threads podem estar escrevendo
// ao mesmo tempo. Isso é uma condição de corrida (comportamento indefinido no
// modelo de memória do C++), e o resultado passa a depender do tempo relativo
// das threads. Fica aqui de propósito, para a demonstração.
//
// O CONTADOR
// ----------
// O contador é a única variável que TODAS as threads querem escrever. As oito
// estratégias se dividem em três famílias, conforme onde o contador mora:
//
//  A. Privado por thread, combinado no fim (count_private):
//       reduction, reduction-branchless
//  B. Uma variável compartilhada, sincronizada a cada incremento (count_shared):
//       none (sem proteção), critical, lock, atomic
//  C. Um array com uma posição por thread, somado no fim (count_slots):
//       padded (uma linha de cache por thread), unpadded (false sharing)
//
// Em todas, o incremento acontece dentro do laço, uma vez por célula contada.
#include "sim_omp.hpp"

#include <omp.h>

#include <vector>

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

// Tudo o que uma geração precisa. É só LIDO dentro da região paralela, por
// isso pode ser compartilhado sem proteção (shared(a)).
struct StepArgs {
    const std::uint8_t* in;  // geração atual
    std::uint8_t* out;       // próxima geração (== in com --update inplace)
    std::size_t stride;
    int width;
    int height;
    std::uint32_t step;
    HashRng rng;
};

// ===========================================================================
// Família A: contador PRIVADO por thread + reduction
// ===========================================================================
//
// reduction(+ : count): o OpenMP dá a cada thread uma cópia privada de
// `count`, iniciada em 0. Ninguém mais escreve nessa cópia, então ela não
// precisa de proteção. No fim do laço, o runtime soma as cópias na variável
// original, uma vez por thread (não uma vez por célula).
//
// Dentro do kernel, cada linha é contada num contador local (registrador) e
// somada à cópia privada. `Counter` decide a forma do incremento:
//   LocalCounter      : if (contado) ++n    (estrutura uniforme)
//   BranchlessCounter : n += contado        (sem desvio; só possível porque
//                                            o acumulador é privado)
template <CountTarget Target, class Counter>
std::int64_t count_private(const StepArgs& a) {
    std::int64_t count = 0;

    // parallel for : cria a equipe de threads e divide as iterações (linhas).
    // schedule(runtime): a política vem de omp_set_schedule() (ver omp_step),
    //     assim um único laço serve para static, dynamic e guided.
    // default(none): obriga a declarar como cada variável é compartilhada;
    //     nada fica compartilhado "por acidente".
#pragma omp parallel for schedule(runtime) default(none) shared(a) reduction(+ : count)
    for (int y = 0; y < a.height; ++y) {
        // Dentro da região, `count` é a cópia privada desta thread.
        count += update_row<Target>(a.in, a.out, a.stride, a.width, y, a.step, a.rng, Counter{}).n;
    }
    // Barreira implícita aqui: todas as linhas estão escritas e as cópias
    // privadas já foram somadas em `count`.
    return count;
}

// ===========================================================================
// Família B: UMA variável compartilhada, sincronizada a cada incremento
// ===========================================================================
//
// Cada emissor guarda um ponteiro para o mesmo `total`. Observação importante
// para a corrida ser real: o kernel escreve a grade por `uint8_t*`, e a regra
// de aliasing do C++ permite que um ponteiro de char aponte para qualquer
// objeto. Logo o compilador NÃO pode manter `*total` num registrador entre
// uma célula e outra: cada incremento é um ler-somar-escrever na memória.

// none: ++ sem proteção. Ler, somar 1 e escrever são passos separados; se duas
// threads leem o mesmo valor, ambas escrevem valor+1 e um incremento se perde.
// Mesmo que o compilador gere uma única instrução `add` na memória, sem o
// prefixo `lock` ela não é atômica entre núcleos. É uma condição de corrida
// (comportamento indefinido): fica aqui de propósito, para a demonstração.
struct RacyIncrement {
    std::int64_t* total;
    void operator()() const { ++*total; }
};

// critical: exclusão mútua. Só uma thread por vez executa o bloco; as outras
// esperam na entrada. É genérica (protege qualquer bloco de código), mas cada
// entrada e saída é uma operação do runtime sobre um mutex. O nome
// (fire_counter) separa esta seção de outras `critical` do programa: seções
// sem nome compartilham um único mutex global.
struct CriticalIncrement {
    std::int64_t* total;
    void operator()() const {
#pragma omp critical(fire_counter)
        ++*total;
    }
};

// lock: a mesma exclusão mútua, explícita, com omp_lock_t. Permite escolher
// QUAL lock protege QUAL dado (por exemplo, um lock por região da grade);
// aqui há um só, então o custo é comparável ao do critical.
struct LockIncrement {
    std::int64_t* total;
    omp_lock_t* lock;
    void operator()() const {
        omp_set_lock(lock);
        ++*total;
        omp_unset_lock(lock);
    }
};

// atomic: o incremento vira uma única instrução atômica do processador
// (`lock add` no x86). Não há mutex nem espera no runtime, mas a linha de
// cache do contador ainda precisa "viajar" entre os núcleos a cada incremento.
struct AtomicIncrement {
    std::int64_t* total;
    void operator()() const {
#pragma omp atomic update
        ++*total;
    }
};

template <CountTarget Target, class Emitter>
void sweep_shared(const StepArgs& a, const Emitter& emit) {
    // `emit` (e o `total` para o qual ele aponta) é compartilhado por todas as
    // threads: é exatamente esse compartilhamento que cada estratégia protege.
#pragma omp parallel for schedule(runtime) default(none) shared(a, emit)
    for (int y = 0; y < a.height; ++y) {
        (void)update_row<Target>(a.in, a.out, a.stride, a.width, y, a.step, a.rng, emit);
    }
}

template <CountTarget Target>
std::int64_t count_shared(const StepArgs& a, CounterKind kind) {
    std::int64_t total = 0;  // UMA variável para todas as threads
    switch (kind) {
        case CounterKind::None:
            sweep_shared<Target>(a, RacyIncrement{&total});
            break;
        case CounterKind::Critical:
            sweep_shared<Target>(a, CriticalIncrement{&total});
            break;
        case CounterKind::Lock: {
            omp_lock_t lock;
            omp_init_lock(&lock);
            sweep_shared<Target>(a, LockIncrement{&total, &lock});
            omp_destroy_lock(&lock);
            break;
        }
        case CounterKind::Atomic:
            sweep_shared<Target>(a, AtomicIncrement{&total});
            break;
        default:
            break;
    }
    return total;
}

// ===========================================================================
// Família C: um contador por thread num array, somado no fim
// ===========================================================================
//
// Cada thread só escreve na sua posição do array (índice omp_get_thread_num),
// então não há corrida e não é preciso sincronizar. Mas o hardware não
// enxerga variáveis, enxerga LINHAS DE CACHE (64 bytes). Sem padding, os
// contadores de 8 threads cabem na mesma linha: cada incremento de uma thread
// invalida a cópia dessa linha no cache das outras (protocolo de coerência), e
// a linha fica pulando entre os núcleos. Isso é FALSE SHARING: nenhum dado é
// realmente compartilhado, mas o custo é como se fosse.
//
// Com alignas(64), cada contador ocupa a sua própria linha de cache.
// Padded e unpadded usam o MESMO emissor e, portanto, o mesmo código de
// máquina; a única diferença é o layout na memória.
struct Slot {
    std::int64_t n = 0;
};
struct alignas(64) PaddedSlot {
    std::int64_t n = 0;
};
static_assert(sizeof(Slot) == 8, "sem padding: 8 contadores por linha de cache");
static_assert(sizeof(PaddedSlot) == 64, "com padding: um contador por linha de cache");

struct SlotIncrement {
    std::int64_t* slot;
    void operator()() const { ++*slot; }
};

template <CountTarget Target, class SlotT>
std::int64_t count_slots(const StepArgs& a) {
    // Uma posição por thread possível (com ajuste dinâmico desligado, a equipe
    // tem exatamente omp_get_max_threads() threads).
    std::vector<SlotT> slots(static_cast<std::size_t>(omp_get_max_threads()));
    SlotT* const s = slots.data();

#pragma omp parallel for schedule(runtime) default(none) shared(a, s)
    for (int y = 0; y < a.height; ++y) {
        std::int64_t* const mine = &s[omp_get_thread_num()].n;
        (void)update_row<Target>(a.in, a.out, a.stride, a.width, y, a.step, a.rng,
                                 SlotIncrement{mine});
    }

    // Depois da barreira implícita, uma única thread soma as posições.
    std::int64_t total = 0;
    for (const SlotT& slot : slots) total += slot.n;
    return total;
}

// ===========================================================================

template <CountTarget Target>
std::int64_t count_with(CounterKind kind, const StepArgs& a) {
    switch (kind) {
        case CounterKind::Reduction:
            return count_private<Target, LocalCounter>(a);
        case CounterKind::ReductionBranchless:
            return count_private<Target, BranchlessCounter>(a);
        case CounterKind::None:
        case CounterKind::Critical:
        case CounterKind::Lock:
        case CounterKind::Atomic:
            return count_shared<Target>(a, kind);
        case CounterKind::Padded:
            return count_slots<Target, PaddedSlot>(a);
        case CounterKind::Unpadded:
            return count_slots<Target, Slot>(a);
    }
    return 0;
}

}  // namespace

std::int64_t omp_step(const Config& cfg, const Grid& src, Grid& dst, std::uint32_t step) {
    // Define a política que `schedule(runtime)` vai usar nas próximas regiões.
    // chunk <= 0 significa "tamanho padrão": static = um bloco contíguo por
    // thread; dynamic = 1 linha por vez; guided = blocos decrescentes.
    omp_set_schedule(to_omp(cfg.schedule), cfg.chunk);

    const StepArgs a{src.data(), dst.data(), src.stride(), src.width,
                     src.height, step,       HashRng{cfg.seed, cfg.p_spread}};
    switch (cfg.count) {
        case CountTarget::Ignitions:
            return count_with<CountTarget::Ignitions>(cfg.counter, a);
        case CountTarget::Trees:
            return count_with<CountTarget::Trees>(cfg.counter, a);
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
