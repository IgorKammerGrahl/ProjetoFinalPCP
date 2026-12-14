// Testes da versão serial: regra, RNG, frente de fogo analítica, determinismo
// e conservação. Sem framework: cada CHECK que falha imprime a linha e o
// programa termina com código 1.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "cell.hpp"
#include "config.hpp"
#include "grid.hpp"
#include "rng.hpp"
#include "runner.hpp"

using namespace fire;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            ++g_failures;                                                             \
        }                                                                             \
    } while (0)

Config small_config(int w, int h, double density, double p_spread) {
    Config c;
    c.impl = Impl::Serial;
    c.width = w;
    c.height = h;
    c.density = density;
    c.p_spread = p_spread;
    c.seed = 7;
    c.reps = 1;
    c.warmup = false;
    return c;
}

void test_transition() {
    int calls = 0;
    auto yes = [&] { ++calls; return true; };
    auto no = [&] { ++calls; return false; };

    CHECK(transition(EMPTY, true, yes) == EMPTY);
    CHECK(transition(BURNT, true, yes) == BURNT);
    CHECK(transition(BURNING, true, yes) == BURNT);
    CHECK(transition(TREE, false, yes) == TREE);
    CHECK(calls == 0);  // o sorteio só acontece para árvore com vizinho em chamas
    CHECK(transition(TREE, true, yes) == BURNING);
    CHECK(transition(TREE, true, no) == TREE);
    CHECK(calls == 2);

    static_assert(transition(BURNING, false, [] { return false; }) == BURNT);
}

void test_hash_rng() {
    CHECK(hash_uniform(1, 2, 3) == hash_uniform(1, 2, 3));
    CHECK(hash_uniform(1, 2, 3) != hash_uniform(1, 2, 4));
    CHECK(hash_uniform(1, 2, 3) != hash_uniform(1, 3, 3));
    CHECK(hash_uniform(1, 2, 3) != hash_uniform(2, 2, 3));

    constexpr std::uint32_t n = 1'000'000;
    double sum = 0.0, lo = 1.0, hi = 0.0;
    for (std::uint32_t i = 0; i < n; ++i) {
        const double u = hash_uniform(42, 7, i);
        sum += u;
        lo = std::min(lo, u);
        hi = std::max(hi, u);
    }
    // Desvio-padrão da média de n uniformes = 0.2887/sqrt(n) ~ 0.0003.
    CHECK(sum / n > 0.499 && sum / n < 0.501);
    CHECK(lo >= 0.0 && hi < 1.0);
}

// Floresta cheia (density = 1) e p_spread = 1: o fogo fica determinístico e
// avança exatamente uma célula por geração na distância de Manhattan até o
// quadrado de ignição. Compara a grade inteira com essa solução analítica,
// o que testa regra, vizinhança de von Neumann e a borda (fora = EMPTY).
void test_full_forest_front() {
    const std::pair<int, int> sizes[] = {{37, 23}, {8, 8}, {1, 50}, {50, 1}};
    for (const auto& [w, h] : sizes) {
        Config c = small_config(w, h, 1.0, 1.0);
        const Grid initial = make_initial_grid(c);
        const int side = std::min({kIgnitionSide, w, h});
        const int x0 = (w - side) / 2;
        const int y0 = (h - side) / 2;
        auto dist = [&](int x, int y) {
            const int dx = std::max({0, x0 - x, x - (x0 + side - 1)});
            const int dy = std::max({0, y0 - y, y - (y0 + side - 1)});
            return dx + dy;
        };

        for (int t = 0; t <= w + h; ++t) {
            c.steps = t;
            const RunResult r = run_simulation(c, initial, false);
            int mismatches = 0;
            std::int64_t expected_ignitions = 0;
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const int d = dist(x, y);
                    const std::uint8_t expected = d == t ? BURNING : (d < t ? BURNT : TREE);
                    if (r.final_grid.at(x, y) != expected) ++mismatches;
                    if (d >= 1 && d <= t) ++expected_ignitions;
                }
            }
            CHECK(mismatches == 0);
            CHECK(r.count_total == expected_ignitions);
            CHECK(r.generations == static_cast<std::uint32_t>(t));
        }
    }
}

void test_determinism_and_conservation() {
    Config c = small_config(200, 150, 0.8, 0.7);
    c.steps = 300;
    const Grid initial = make_initial_grid(c);
    const RunResult a = run_simulation(c, initial, false);
    const RunResult b = run_simulation(c, initial, false);
    CHECK(checksum(a.final_grid) == checksum(b.final_grid));
    CHECK(a.count_total == b.count_total);

    // Toda árvore que pegou fogo deixou de ser TREE:
    // árvores iniciais (sem contar as acesas na ignição) = árvores finais + ignições.
    const Census i = census(initial);
    const Census f = census(a.final_grid);
    CHECK(i.tree == f.tree + a.count_total);
    CHECK(i.empty == f.empty);  // EMPTY nunca muda
    CHECK(f.burnt + f.burning == i.burning + a.count_total);

    c.seed = 8;
    const RunResult other = run_simulation(c, make_initial_grid(c), false);
    CHECK(checksum(other.final_grid) != checksum(a.final_grid));
}

void test_count_trees() {
    Config c = small_config(64, 48, 0.8, 0.7);
    c.count = CountTarget::Trees;
    const Grid initial = make_initial_grid(c);

    // count_total = soma, geração a geração, das árvores de pé após cada passo.
    std::int64_t expected = 0;
    for (int t = 1; t <= 20; ++t) {
        c.steps = t;
        expected += census(run_simulation(c, initial, false).final_grid).tree;
    }
    c.steps = 20;
    CHECK(run_simulation(c, initial, false).count_total == expected);
}

void test_no_spread() {
    Config c = small_config(64, 64, 0.9, 0.0);
    c.steps = 10;
    const Grid initial = make_initial_grid(c);
    const RunResult r = run_simulation(c, initial, false);
    const Census i = census(initial);
    const Census f = census(r.final_grid);
    CHECK(i.burning > 0);
    CHECK(r.count_total == 0);
    CHECK(f.burning == 0);
    CHECK(f.burnt == i.burning);
}

void test_until_extinct() {
    Config c = small_config(128, 128, 0.7, 0.8);
    c.until_extinct = true;
    const Grid initial = make_initial_grid(c);
    const RunResult r = run_simulation(c, initial, false);
    CHECK(r.generations >= 1);
    CHECK(!any_burning(r.final_grid));

    // Uma geração antes ainda havia fogo: parou exatamente na extinção.
    c.until_extinct = false;
    c.steps = static_cast<int>(r.generations) - 1;
    CHECK(any_burning(run_simulation(c, initial, false).final_grid));
}

// In-place serial: determinístico, mas com VIÉS DIRECIONAL. A grade é varrida
// de cima para baixo e da esquerda para a direita; quando uma célula é lida
// como vizinha, as de cima e da esquerda já estão na geração nova. Uma árvore
// que acabou de pegar fogo acende a de baixo e a da direita NA MESMA geração,
// e o fogo atravessa a grade inteira para baixo num único passo, enquanto
// para cima continua andando uma célula por geração.
void test_inplace_directional_bias() {
    Config c = small_config(37, 23, 1.0, 1.0);  // floresta cheia, p = 1: sem acaso
    c.steps = 1;
    const Grid initial = make_initial_grid(c);  // quadrado de ignição nas linhas 7..14

    const RunResult dbl = run_simulation(c, initial, false);
    c.update = Update::InPlace;
    const RunResult inp = run_simulation(c, initial, false);
    CHECK(checksum(run_simulation(c, initial, false).final_grid) == checksum(inp.final_grid));

    auto row_has = [](const Grid& g, int y, std::uint8_t state) {
        for (int x = 0; x < g.width; ++x) {
            if (g.at(x, y) == state) return true;
        }
        return false;
    };
    const int last = c.height - 1;

    // Double buffering: exatamente a frente de distância 1 (4 lados x 8 células).
    CHECK(dbl.count_total == 32);
    CHECK(!row_has(dbl.final_grid, last, BURNING));

    // In-place: muito mais ignições numa só geração, o fogo chega à última
    // linha (8 linhas abaixo do quadrado), mas não à primeira (7 acima).
    CHECK(inp.count_total > 4 * dbl.count_total);
    CHECK(row_has(inp.final_grid, last, BURNING));
    CHECK(!row_has(inp.final_grid, 0, BURNING) && !row_has(inp.final_grid, 0, BURNT));
    CHECK(checksum(inp.final_grid) != checksum(dbl.final_grid));
}

}  // namespace

int main() {
    test_transition();
    test_hash_rng();
    test_full_forest_front();
    test_determinism_and_conservation();
    test_count_trees();
    test_no_spread();
    test_until_extinct();
    test_inplace_directional_bias();

    if (g_failures != 0) {
        std::fprintf(stderr, "%d verificação(ões) falharam\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("test_serial: tudo certo");
    return EXIT_SUCCESS;
}
