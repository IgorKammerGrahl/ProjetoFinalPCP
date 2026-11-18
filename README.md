# Propagação de incêndio florestal com OpenMP

Projeto final de Programação Paralela. Um autômato celular simula um incêndio
florestal numa grade 2D. O tema central é **sincronização**: o mesmo kernel
roda em variantes que mostram condição de corrida, dados imutáveis e exclusão
mútua (seções críticas, locks, atômicos, redução), com medições de desempenho
de cada uma.

![incêndio numa grade 512×512](results/fire_512.gif)

## O modelo

Grade W×H (padrão 4096×4096), um byte por célula, com quatro estados:
`EMPTY`, `TREE`, `BURNING` e `BURNT`.

- **Inicialização:** cada célula vira `TREE` com probabilidade `density`
  (padrão 0.85) ou fica `EMPTY`. As árvores de um quadrado central de 8×8
  células viram `BURNING`.
- **Regras de uma geração** (vizinhança de von Neumann, 4 vizinhos; fora da grade conta como `EMPTY`):
  - `BURNING` → `BURNT`
  - `TREE` com ao menos um vizinho `BURNING` → `BURNING` com probabilidade `p_spread` (padrão 0.7)
  - `EMPTY` e `BURNT` não mudam
- **Contador:** a cada geração conta-se, célula a célula e *dentro do laço*,
  um evento (`--count`):
  - `ignitions`: árvores que pegaram fogo. É um evento raro, só na frente do
    fogo: cerca de 0,002% das células por geração em 4096².
  - `trees`: árvores que continuam de pé. É um evento frequente, ~85% das células.

  Os dois regimes existem para mostrar que o custo de uma estratégia de
  sincronização depende de quantas vezes a seção crítica é executada.

### Aleatoriedade determinística

O sorteio de cada célula é `u = hash(seed, geração, índice_da_célula)`
(splitmix64 → double em [0,1)). Não existe estado: a mesma célula na mesma
geração recebe sempre o mesmo número, seja qual for a thread que a processa,
a ordem ou o schedule. Por isso a versão paralela pode ser comparada **bit a
bit** com a serial pelo checksum da grade final.

### Por que density = 0.85 (e não 0.6)

Com `p_spread = 0.7`, a densidade 0.6 fica abaixo do **limiar de percolação**
e o fogo se apaga perto da ignição. A varredura abaixo (grade 512², 20
sementes por ponto, cada simulação **até o fogo apagar**) mostra a transição
de fase:

![transição de percolação](results/plots/percolation.png)

- Com `p_spread = 1`, o modelo é a percolação de sítios clássica. A transição
  medida fica entre 0,58 e 0,60, bate com o valor teórico 0,5927 e serve de
  validação do simulador.
- Com `p_spread = 0.85` o limiar sobe para ≈0,68, e com `p_spread = 0.7`, para ≈0,80.
- Perto do limiar, o fogo percorre caminhos tortuosos e leva quase o dobro de
  gerações para apagar (*critical slowing down*).
- A densidade 0.85 é claramente supercrítica e ainda deixa bolsões de floresta intactos.

## Compilar

Requisitos: CMake ≥ 3.20, um compilador C++20 com OpenMP (testado com GCC 16.2)
e Python 3 com Pillow, matplotlib e pandas para os scripts.

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release   # -O2 -fopenmp -Wall -Wextra
cmake --build build -j
ctest --test-dir build --output-on-failure
```

## Rodar

```sh
./build/firesim --csv-header                       # 4096², 500 gerações, aquecimento + 3 repetições
./build/firesim --size 2048 --steps 200 --reps 5
./build/firesim --size 512 --until-extinct --reps 1 --no-warmup
./build/firesim --help
```

| opção | significado |
|---|---|
| `--width N`, `--height N`, `--size N` | tamanho da grade (padrão 4096×4096) |
| `--density D`, `--p-spread P`, `--seed S` | parâmetros do modelo (padrão 0.85, 0.7, 42) |
| `--steps N` | número fixo de gerações (padrão 500), para que o trabalho seja comparável |
| `--until-extinct` | roda até o fogo apagar (usado na varredura de percolação) |
| `--impl serial` | implementação |
| `--update double` | double buffering |
| `--rng hash` | RNG baseado em contador |
| `--count ignitions\|trees` | evento contado dentro do laço |
| `--reps N`, `--no-warmup` | repetições medidas; por padrão há 1 execução de aquecimento descartada |
| `--frames-every K`, `--frames-dir D` | grava um frame PPM a cada K gerações |
| `--csv-header` | imprime o cabeçalho do CSV |

### Saída

Cada repetição imprime uma linha CSV:

```
impl,update,rng,count,width,height,density,p_spread,seed,steps,until_extinct,threads,
omp_places,omp_proc_bind,rep,time_s,generations,initial_trees,initial_burning,
final_trees,count_total,checksum
```

- `time_s` cobre só o laço de gerações, medido com `omp_get_wtime()`. Ficam de
  fora a inicialização, a escrita de frames e o teste de extinção.
- `checksum` é o FNV-1a de 64 bits da grade final.
- `count_total` é a soma do contador em todas as gerações.
- `omp_places` e `omp_proc_bind` registram as variáveis de ambiente de
  afinidade em vigor.

## Visualização

```sh
./build/firesim --size 512 --until-extinct --reps 1 --no-warmup \
    --frames-every 4 --frames-dir frames
python3 scripts/make_gif.py frames results/fire_512.gif     # --fps, --size, --hold
```

Os frames são PPM binários (P6) já coloridos: `EMPTY` marrom, `TREE` verde,
`BURNING` laranja e `BURNT` cinza escuro. Use grades pequenas, porque cada
frame de 4096² tem 50 MB. O script reduz frames grandes para no máximo
`--size` pixels.

## Varredura de percolação

```sh
python3 bench/percolation_sweep.py        # ~1 min em 16 threads; grava results/percolation.csv
python3 analysis/plots.py percolation     # results/plots/percolation.png
```

## Decisões de implementação

- **Grade contígua com borda.** Um único `std::vector<uint8_t>` de
  (W+2)×(H+2), acessado por índice linear. A borda é sempre `EMPTY` e nunca é
  escrita, então o laço interno lê os 4 vizinhos sem nenhum teste de limite.
- **Double buffering.** Cada geração lê só da grade atual, tratada como
  imutável, e escreve só na próxima; depois as duas são trocadas com
  `std::swap`, que troca ponteiros em O(1). É isso que vai permitir paralelizar
  sem nenhuma sincronização na grade.
- **Regra de transição pura e compartilhada** (`src/cell.hpp`). A mesma função
  é usada no serial e em todas as variantes paralelas, e o mesmo kernel de
  linha também (`src/kernel.hpp`).
- **Regra escrita sem desvios no caso comum.** A primeira versão usava um
  `switch` pelo estado. Como `TREE` e `EMPTY` aparecem misturados ao acaso, o
  desvio "é árvore?" erra a previsão em ~40% das células. Agora o único desvio
  é "árvore com vizinho em chamas", que é raro e bem previsto. O serial caiu
  de **3,7 para 1,3 ns por célula** (4096², density 0.6). Otimizar o baseline
  antes de paralelizar evita um speedup inflado artificialmente.
- **Serial sem OpenMP.** `src/sim_serial.cpp` está na biblioteca `fire_core`,
  compilada **sem** `-fopenmp`. A medição de tempo (`omp_get_wtime`) fica em
  `src/runner.cpp`, fora dela.
- **Medição.** As cópias da grade inicial são feitas fora do cronômetro e já
  tocam todas as páginas de memória, então nenhum page fault entra no tempo
  medido. Há uma execução de aquecimento descartada antes das repetições.

## Estrutura

```
src/        cell.hpp (estados + regra), rng.hpp (hash), kernel.hpp (atualiza uma linha),
            grid.*, sim_serial.*, runner.* (laço de gerações + cronômetro), cli.cpp, main.cpp
tests/      test_serial.cpp: regra, RNG, frente de fogo analítica, conservação, determinismo
bench/      percolation_sweep.py
analysis/   plots.py
scripts/    make_gif.py
results/    CSVs, gráficos e GIFs versionados
```

## Andamento

- [x] (a) serial + visualização + GIF + varredura de percolação
- [ ] (b) paralelo com double buffer + teste de correção (paralelo == serial)
- [ ] (c) variantes de contador e de update + demonstração da condição de corrida
- [ ] (d) variantes de schedule e de RNG
- [ ] (e) benchmark + gráficos de desempenho
