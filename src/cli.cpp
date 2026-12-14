// Parser de argumentos propositalmente simples: "--opção valor" e flags.
#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

#include "config.hpp"

namespace fire {

namespace {

[[noreturn]] void fail(const std::string& msg) { throw std::runtime_error(msg); }

template <class T>
T parse_number(std::string_view opt, std::string_view text) {
    T value{};
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || ptr != text.data() + text.size()) {
        fail("valor inválido para " + std::string(opt) + ": '" + std::string(text) + "'");
    }
    return value;
}

template <class E, std::size_t N>
E parse_enum(std::string_view opt, std::string_view text, const NameTable<E, N>& table) {
    for (const auto& [name, e] : table) {
        if (name == text) return e;
    }
    std::string valid;
    for (const auto& [name, e] : table) {
        valid += (valid.empty() ? "" : "|") + std::string(name);
    }
    fail("valor inválido para " + std::string(opt) + ": '" + std::string(text) + "' (use " +
         valid + ")");
}

void validate(const Config& c) {
    if (c.width < 1 || c.height < 1) fail("--width e --height devem ser >= 1");
    // O índice lógico da célula vai no hash como uint32: limita W*H.
    if (static_cast<std::int64_t>(c.width) * c.height >= (std::int64_t{1} << 31)) {
        fail("grade grande demais: W*H deve ser < 2^31");
    }
    if (!(c.density >= 0.0 && c.density <= 1.0)) fail("--density deve estar em [0, 1]");
    if (!(c.p_spread >= 0.0 && c.p_spread <= 1.0)) fail("--p-spread deve estar em [0, 1]");
    if (c.steps < 0) fail("--steps deve ser >= 0");
    if (c.reps < 1) fail("--reps deve ser >= 1");
    if (c.frames_every < 0) fail("--frames-every deve ser >= 0");
    if (c.chunk < 0) fail("--chunk deve ser >= 0 (0 = padrão do schedule)");
    if (c.demo_race < 0) fail("--demo-race deve ser >= 1");
}

}  // namespace

Config parse_args(int argc, char** argv) {
    Config cfg;
    for (int i = 1; i < argc; ++i) {
        const std::string_view opt = argv[i];
        auto value = [&]() -> std::string_view {
            if (i + 1 >= argc) fail("faltou o valor de " + std::string(opt));
            return argv[++i];
        };

        if (opt == "-h" || opt == "--help") cfg.help = true;
        else if (opt == "--width") cfg.width = parse_number<int>(opt, value());
        else if (opt == "--height") cfg.height = parse_number<int>(opt, value());
        else if (opt == "--size") cfg.width = cfg.height = parse_number<int>(opt, value());
        else if (opt == "--density") cfg.density = parse_number<double>(opt, value());
        else if (opt == "--p-spread") cfg.p_spread = parse_number<double>(opt, value());
        else if (opt == "--seed") cfg.seed = parse_number<std::uint64_t>(opt, value());
        else if (opt == "--steps") cfg.steps = parse_number<int>(opt, value());
        else if (opt == "--until-extinct") cfg.until_extinct = true;
        else if (opt == "--impl") cfg.impl = parse_enum(opt, value(), kImplNames);
        else if (opt == "--update") cfg.update = parse_enum(opt, value(), kUpdateNames);
        else if (opt == "--rng") cfg.rng = parse_enum(opt, value(), kRngNames);
        else if (opt == "--count") cfg.count = parse_enum(opt, value(), kCountNames);
        else if (opt == "--counter") cfg.counter = parse_enum(opt, value(), kCounterNames);
        else if (opt == "--schedule") cfg.schedule = parse_enum(opt, value(), kScheduleNames);
        else if (opt == "--chunk") cfg.chunk = parse_number<int>(opt, value());
        else if (opt == "--reps") cfg.reps = parse_number<int>(opt, value());
        else if (opt == "--no-warmup") cfg.warmup = false;
        else if (opt == "--frames-every") cfg.frames_every = parse_number<int>(opt, value());
        else if (opt == "--frames-dir") cfg.frames_dir = std::string(value());
        else if (opt == "--csv-header") cfg.csv_header = true;
        else if (opt == "--demo-race") cfg.demo_race = parse_number<int>(opt, value());
        else fail("opção desconhecida: " + std::string(opt));
    }
    validate(cfg);
    return cfg;
}

std::string usage() {
    return R"(uso: firesim [opções]

Modelo
  --width N, --height N   tamanho da grade (padrão 4096 x 4096)
  --size N                atalho para --width N --height N
  --density D             probabilidade de cada célula ser árvore (padrão 0.85)
  --p-spread P            probabilidade de o fogo passar para a árvore vizinha (padrão 0.7)
  --seed S                semente (padrão 42)

Execução
  --steps N               número fixo de gerações (padrão 500)
  --until-extinct         roda até o fogo apagar (ignora --steps)
  --impl serial|omp       implementação (padrão omp; threads via OMP_NUM_THREADS)
  --update double|inplace double buffering (correto) ou mesma grade (com bug)
  --rng hash              RNG baseado em contador: hash(seed, geração, célula)
  --count ignitions|trees o que o contador conta dentro do laço (padrão ignitions)
  --counter K             sincronização do contador (só omp; padrão reduction):
                          none | critical | lock | atomic | reduction |
                          reduction-branchless | padded | unpadded
  --schedule static|dynamic|guided
                          distribuição das linhas entre threads (só omp; padrão static)
  --chunk N               linhas por bloco; 0 = padrão do schedule (padrão 0)

Medição e saída
  --reps N                repetições medidas (padrão 3), cada uma = 1 linha CSV
  --no-warmup             não faz a execução de aquecimento descartada
  --csv-header            imprime o cabeçalho do CSV antes das linhas
  --frames-every K        grava um frame PPM a cada K gerações (só na 1ª repetição)
  --frames-dir DIR        pasta dos frames (padrão ./frames)

Demonstração
  --demo-race N           roda N vezes com --counter none e N vezes com --update
                          inplace e mostra esperado x obtido (usa as demais opções;
                          sugestão: --size 1024 --steps 100 --count trees)
)";
}

}  // namespace fire
