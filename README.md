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
./build/firesim --csv-header                       # paralelo, 4096², 500 gerações, aquecimento + 3 repetições
OMP_NUM_THREADS=6 OMP_PLACES=cores OMP_PROC_BIND=close ./build/firesim --schedule dynamic --chunk 16
./build/firesim --impl serial --size 2048 --steps 200 --reps 5
./build/firesim --impl serial --size 512 --until-extinct --reps 1 --no-warmup
OMP_NUM_THREADS=8 ./build/firesim --demo-race 5 --size 1024 --steps 100 --count trees   # condições de corrida
./build/firesim --help
```

O número de threads vem de `OMP_NUM_THREADS`. A coluna `threads` do CSV
registra o tamanho real da equipe.

| opção | significado |
|---|---|
| `--width N`, `--height N`, `--size N` | tamanho da grade (padrão 4096×4096) |
| `--density D`, `--p-spread P`, `--seed S` | parâmetros do modelo (padrão 0.85, 0.7, 42) |
| `--steps N` | número fixo de gerações (padrão 500), para que o trabalho seja comparável |
| `--until-extinct` | roda até o fogo apagar (usado na varredura de percolação) |
| `--impl serial\|omp` | implementação (padrão `omp`) |
| `--update double\|inplace` | double buffering (correto) ou leitura e escrita na mesma grade (com bug, para demonstração) |
| `--rng hash` | RNG baseado em contador |
| `--count ignitions\|trees` | evento contado dentro do laço |
| `--counter K` | sincronização do contador (só `omp`): `none`, `critical`, `lock`, `atomic`, `reduction` (padrão), `reduction-branchless`, `padded`, `unpadded` |
| `--schedule static\|dynamic\|guided`, `--chunk N` | distribuição das linhas entre threads (só `omp`); `--chunk 0` = padrão do schedule |
| `--reps N`, `--no-warmup` | repetições medidas; por padrão há 1 execução de aquecimento descartada |
| `--frames-every K`, `--frames-dir D` | grava um frame PPM a cada K gerações |
| `--csv-header` | imprime o cabeçalho do CSV |
| `--demo-race N` | demonstração das condições de corrida, com N execuções de cada |

### Saída

Cada repetição imprime uma linha CSV:

```
impl,update,counter,count,schedule,chunk,rng,width,height,density,p_spread,seed,steps,
until_extinct,threads,omp_places,omp_proc_bind,rep,time_s,generations,initial_trees,
initial_burning,final_trees,count_total,checksum
```

- `counter`, `schedule` e `chunk` ficam vazios nas linhas da versão serial.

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

Os GIFs da variante in-place usam `--update inplace --frames-every 1`, com
`--impl serial` ou com 8 threads, e `--fps 4`.

`results/slides/` tem versões curtas para apresentação (320×320, 11 a 13 s):
serial correto, in-place serial e in-place com 8 threads. As três usam
`--frames-every 3`, `--fps 20` e `--size 320`, então o fogo avança na mesma
escala de tempo e elas podem ser comparadas lado a lado.

## Varredura de percolação

```sh
python3 bench/percolation_sweep.py        # ~1 min em 16 threads; grava results/percolation.csv
python3 analysis/plots.py percolation     # results/plots/percolation.png
```

## Versão paralela

`src/sim_omp.cpp` distribui as **linhas** da grade entre as threads com
`#pragma omp parallel for schedule(runtime)`. O schedule escolhido na linha de
comando entra por `omp_set_schedule()`, de modo que um único laço serve para
`static`, `dynamic` e `guided`.

Com double buffering, a grade não precisa de nenhuma sincronização:

1. A geração atual só é **lida** durante o passo. É um dado imutável, e
   leituras concorrentes nunca formam uma condição de corrida.
2. A próxima geração é escrita, mas cada linha tem **um único escritor** (a
   iteração `y`), então as escritas são disjuntas.
3. O RNG é um hash sem estado, então não há nada compartilhado nele.
4. O único ponto de coordenação é a troca dos buffers. A **barreira
   implícita** no fim do `parallel for` garante que todas as linhas foram
   escritas antes do `swap`.

A única variável escrita por todas as threads é o contador.

### Estratégias do contador

Em todas as estratégias o incremento acontece **dentro do laço**, uma vez por
célula contada, com a mesma estrutura: `if (contado) emit();`. Assim, a
diferença de tempo entre duas delas vem só do que `emit()` faz.

| `--counter` | onde o contador mora | como é protegido |
|---|---|---|
| `none` | uma variável compartilhada | **não é**: condição de corrida proposital |
| `critical` | uma variável compartilhada | `#pragma omp critical`: uma thread por vez no bloco |
| `lock` | uma variável compartilhada | a mesma exclusão mútua, explícita, com `omp_lock_t` |
| `atomic` | uma variável compartilhada | `#pragma omp atomic`: uma instrução atômica do processador |
| `reduction` | cópia privada por thread | não precisa; o runtime soma as cópias no fim |
| `unpadded` | array com uma posição por thread | não precisa, mas há **false sharing**: 8 contadores na mesma linha de cache |
| `padded` | array com uma posição por thread | não precisa; `alignas(64)` dá uma linha de cache a cada contador |

`reduction-branchless` é a exceção proposital à estrutura uniforme: faz
`n += contado`, sem desvio. Isso só é possível com um acumulador privado,
porque somar 0 num contador compartilhado custaria uma sincronização por
célula.

### Condição de corrida

`--demo-race N` mostra duas corridas diferentes. Saída resumida com 8 threads,
`--size 1024 --steps 100 --count trees`:

**1. Contador sem proteção** (`--counter none`). `++` é ler, somar e escrever;
quando duas threads leem o mesmo valor, um incremento se perde.

```
esperado (calculado com reduction): 88842597

execução          obtido        perdidos     perda   grade
1                11607570        77235027   86.935%   idêntica
2                11537074        77305523   87.014%   idêntica
3                11351008        77491589   87.223%   idêntica
```

A grade continua idêntica à correta, porque só o contador é compartilhado.

**2. Grade atualizada in-place** (`--update inplace`). Sem o segundo buffer,
há dois problemas distintos:

- **Viés direcional, mesmo no serial.** A varredura vai de cima para baixo e da
  esquerda para a direita, então as células de cima e da esquerda já estão na
  geração nova quando são lidas como vizinhas. O fogo pode avançar
  muitas células para baixo e para a direita numa única geração. O resultado é
  determinístico, mas errado.
- **Corrida, no paralelo.** Uma thread lê as linhas vizinhas enquanto outra
  escreve nelas, e o resultado muda a cada execução:

```
execução           checksum        contador
1           1de82c98a204a1e1        88986362
2           4db19b8ca3f678c5        88999115
3           a0b695b651ce084d        89061376
```

| in-place serial | in-place com 8 threads |
|---|---|
| ![in-place serial](results/fire_512_inplace_serial.gif) | ![in-place com 8 threads](results/fire_512_inplace_omp8.gif) |

A parte 2 usa sempre `static,1`, que entrega linhas vizinhas a threads
diferentes. Com o `static` padrão, as threads só disputam as linhas de
fronteira entre os blocos, e em execuções curtas como essa os checksums saíram
todos iguais. **Uma corrida que não aparece no teste continua sendo uma
corrida.**

### Schedules

O `schedule` decide qual thread processa quais linhas. Ele nunca muda o
resultado, só o tempo.

| `--schedule` | com `--chunk 0` (padrão) | custo e benefício |
|---|---|---|
| `static` | um bloco contíguo de linhas por thread, decidido antes do laço | custo quase zero; não corrige desequilíbrio |
| `dynamic` | 1 linha por vez, para a thread que ficar livre | equilibra a carga; uma operação atômica do runtime por bloco de linhas |
| `guided` | blocos grandes no começo, que diminuem até 1 linha | equilibra com menos pedidos ao runtime que o `dynamic` |

O trabalho por linha é quase uniforme: toda célula é lida e escrita, e o
sorteio extra só acontece na frente do fogo. Numa CPU com núcleos iguais, isso
favoreceria o `static`. A CPU dos testes (i7-13620H) é **híbrida**, e o
desequilíbrio vem dos núcleos, não dos dados. Com `OMP_PLACES=cores` e
`OMP_PROC_BIND=close`, as threads ocupam os núcleos nesta ordem (conferido com
`OMP_DISPLAY_AFFINITY=true`):

| threads | onde rodam |
|---|---|
| 1 a 6 | uma em cada P-core (até 4,9 GHz) |
| 7 a 10 | uma em cada E-core (até 3,6 GHz) |
| 11 a 16 | a segunda thread de cada P-core (hyperthreading) |

A partir de 7 threads, o `static` dá a mesma quantidade de linhas a núcleos de
velocidades diferentes, e a barreira no fim da geração espera o mais lento.

### Teste de correção

`tests/test_parallel.cpp` compara o paralelo com o serial em **1312
combinações**, exigindo o mesmo checksum da grade final, o mesmo contador e o
mesmo número de gerações.

**Threads × schedules, com `reduction`** (560 combinações):

- threads: 1, 2, 3, 4, 7, N e 2N, em que N é o número de CPUs;
- 8 schedules: `static` com chunk padrão, 1 e 7; `dynamic` com padrão, 3 e
  64; `guided` com padrão e 5;
- 5 grades, incluindo uma com menos linhas do que threads, uma de linha
  única e uma de célula única;
- os dois modos de contagem.

**Estratégias de contador** (672): todas, menos `none`, com 1, 3, N e 2N
threads e 4 schedules, em 3 grades menores.

**In-place com 1 thread** (80): tem que ser igual ao in-place serial. Com mais
threads não há resultado certo para comparar.

A matriz de 560 foi validada injetando bugs de propósito. Sem a cláusula `reduction`,
246 das 560 comparações falham, com o contador perdendo até 38% dos
incrementos. Esquecendo a última linha, falham 504.

## Desempenho

```sh
powerprofilesctl set performance      # o script se recusa a medir em outro perfil
python3 bench/benchmark.py            # ~15 min; grava results/benchmark.csv e benchmark_env.txt
python3 analysis/plots.py benchmark   # results/plots/{sync,schedule,speedup}.png
python3 bench/measure_clock.py        # ~4 min, precisa do perf; grava results/clock.csv
python3 analysis/outliers.py          # medições rápidas isoladas do benchmark.csv
```

**Método.** São 7 medições por configuração e vale a mediana. Cada medição é um
processo separado, com uma execução de aquecimento descartada, e a ordem das
273 medições é embaralhada. `OMP_PLACES=cores` e `OMP_PROC_BIND=close` valem
para todas, inclusive as do serial, que assim fica preso a um P-core. O script
confere que todas as execuções do mesmo problema dão a mesma grade e o mesmo
contador.

**Temperatura.** Com 6 threads, a CPU fria do notebook sustenta 3,8 GHz por
~15 s, chega a 95 °C e cai para 2,3 a 2,6 GHz. Numa primeira rodada, o
`dynamic` com 6 threads caiu 3 de 7 vezes nessa fase fria e pareceu ter
speedup de 4,8×; em regime sustentado, ele tem 3,0×. Por isso o script aplica
60 s de carga antes da primeira medição.

**Medições rápidas isoladas.** Mesmo assim, algumas medições saem bem mais
rápidas que as outras da mesma configuração. A mediana as absorve, e são elas as
barras de erro longas para cima nos gráficos de schedule e speedup, que vão do
mínimo ao máximo das 7 medições. Nesses gráficos, com 4 threads ou mais, 10 das
126 medições ficaram abaixo de 0,9× a mediana da sua configuração. Elas se
concentram depois das execuções de 1 thread (`analysis/outliers.py`):

| posição na rodada | rápidas | normais |
|---|---|---|
| logo depois de uma execução de 1 thread | 8 de 10 | 1 de 116 |
| até 2 posições depois | 10 de 10 | 13 de 116 |

*Hipótese, ainda não confirmada:* o orçamento de potência do turbo. A CPU pode
passar do limite sustentado (PL1) e ir até o limite de curta duração (PL2)
enquanto a média recente de consumo estiver baixa. Uma execução de 1 thread
consome pouco e devolveria essa folga para a medição seguinte. Falta medir a
potência (RAPL) para confirmar: a ordem das medições, sozinha, não separa esse
efeito do simples resfriamento da CPU. No grupo da sincronização a relação é
mais fraca, 10 de 20 rápidas contra 9 de 78 normais até 2 posições depois; 17
dessas 20 duram menos de 0,1 s, em que o ruído pesa mais.

### Custo da sincronização

![tempo por estratégia de sincronização](results/plots/sync.png)

- **O que custa caro é a frequência, não a estratégia em si.** Com `ignitions`
  há só 1.749 incrementos em 50 gerações, e as sete estratégias empatam dentro
  do ruído (as medições vão de 17 a 32 ms). Com `trees` são 178 milhões, e a
  diferença chega a centenas de vezes.
- **`critical` e `lock` empatam**, porque são a mesma exclusão mútua: ~94 ns
  por incremento, 158× o tempo do `reduction`. As threads passam quase todo o
  tempo esperando umas pelas outras.
- **`atomic` é 6× mais rápido que `critical`**, mas ainda 25× mais lento que
  `reduction`: não há mutex, mas a linha de cache do contador viaja entre os
  núcleos a cada incremento.
- **False sharing custa 3×.** Os arrays com e sem padding executam o mesmo
  código e não compartilham nenhum dado; só muda a distância entre os
  contadores na memória.
- **`reduction` e array com padding são equivalentes**: as faixas de medição se
  sobrepõem. Nos dois, cada thread soma no seu próprio contador.
- **Sem desvio, o `reduction` fica 3,6× mais rápido**, por causa da previsão de
  desvios. ~15% das células não são árvores, espalhadas ao acaso, e o
  `if (contado)` não tem como acertar sempre. Medido com `perf stat`
  ([`results/branch_misses.txt`](results/branch_misses.txt)):

  | por célula | `reduction` | `reduction-branchless` |
  |---|---|---|
  | desvios executados | 4,1 | 3,1 |
  | desvios previstos errado | **0,183** | **0,004** |
  | instruções | 17,3 | 18,4 |
  | ciclos | 8,0 | 2,8 |

  A única diferença é um desvio a mais por célula, e ele erra em 18% delas. A
  versão sem desvio executa *mais* instruções e mesmo assim gasta 2,8× menos
  ciclos: são ~29 ciclos a mais por erro de previsão.

  ```sh
  for c in reduction reduction-branchless; do
    OMP_NUM_THREADS=6 OMP_PLACES=cores OMP_PROC_BIND=close perf stat -r 5 \
      -o results/branch_misses.txt --append \
      -e cpu_core/cycles/u,cpu_core/instructions/u,cpu_core/branches/u,cpu_core/branch-misses/u \
      build/firesim --size 2048 --steps 50 --count trees --counter $c --reps 20 --no-warmup
  done
  ```

### Schedule

![speedup por schedule e número de threads](results/plots/schedule.png)

Todas as curvas usam a mesma base, o tempo do serial (1,69 s).

- **Até 6 threads, só P-cores:** os núcleos são iguais e o `dynamic` é o mais
  lento, de 4% a 9% atrás do `static`. Ele faz um pedido ao runtime por linha
  e não há desequilíbrio para corrigir.
- **Com 8 threads, entram 2 E-cores e o `static` piora**: o speedup cai de 3,2×
  para 2,6×. Cada thread recebe 1/8 das linhas, e os P-cores terminam antes e
  esperam os E-cores na barreira. `dynamic` (3,2×) e `guided` (3,1×) dão menos
  linhas aos núcleos lentos e evitam a queda. A diferença está fora do ruído:
  a medição mais rápida do `static` (544 ms) perde para a mais lenta do
  `dynamic` (535 ms).
- **Com 10 threads**, o `dynamic` chega a 3,5×, contra 3,0× do `static`.
- **Com hyperthreading, o ganho é pequeno**: o melhor resultado, `guided` com 16
  threads, é 3,6×, contra 3,4× do próprio `guided` com 6.

### Speedup e eficiência

![speedup e eficiência](results/plots/speedup.png)

Com 1 thread, o paralelo leva o mesmo tempo que o serial: o OpenMP não
acrescenta custo mensurável. Com 6 threads, a eficiência é de 54%, e **quase
toda a perda vem do clock**, não do algoritmo. Sozinho, um P-core roda a
4,5 GHz; com mais núcleos ativos, todos dividem o mesmo limite de energia e
temperatura:

| threads | clock dos P-cores | speedup máximo com esse clock | speedup medido |
|---|---|---|---|
| 1 | 4,5 GHz | 1,0 | 1,0 |
| 2 | 3,9 GHz | 1,7 | 1,7 |
| 4 | 3,0 GHz | 2,7 | 2,6 |
| 6 | 2,5 GHz | 3,4 | 3,2 |

O clock vem de [`results/clock.csv`](results/clock.csv), gravado por
`bench/measure_clock.py`: é a frequência efetiva, isto é, ciclos divididos por
tempo de CPU segundo o `perf stat`, na mediana de 7 medições em regime
sustentado. O speedup máximo é `threads × clock / 4,5`. Descontada a queda do
clock, o paralelismo aproveita 95% do possível com 6 threads.

## Decisões de implementação

- **Grade contígua com borda.** Um único `std::vector<uint8_t>` de
  (W+2)×(H+2), acessado por índice linear. A borda é sempre `EMPTY` e nunca é
  escrita, então o laço interno lê os 4 vizinhos sem nenhum teste de limite.
- **Double buffering.** Cada geração lê só da grade atual, tratada como
  imutável, e escreve só na próxima; depois as duas são trocadas com
  `std::swap`, que troca ponteiros em O(1). É isso que permite paralelizar
  sem nenhuma sincronização na grade.
- **Regra de transição pura e compartilhada** (`src/cell.hpp`). A mesma função
  é usada no serial e em todas as variantes paralelas, e o mesmo kernel de
  linha também (`src/kernel.hpp`).
- **Um baseline rápido e honesto.** Um serial lento infla o speedup
  artificialmente. O kernel passou por três versões, todas medidas no serial
  com 4096²:

  | versão | ns/célula |
  |---|---|
  | `switch` pelo estado | 3,7 |
  | só um desvio, raro ("árvore com vizinho em chamas") | 1,3 |
  | + bit exclusivo de `BURNING` + kernel `noinline` | **0,6** |

  - **Por que o `switch` era lento:** `TREE` e `EMPTY` aparecem misturados ao
    acaso, então o desvio "é árvore?" errava a previsão em ~40% das células.
  - **Bit exclusivo:** `BURNING` é o único estado com o bit de valor 2 ligado,
    então "algum vizinho em chamas" vira `(a|b|c|d) & BURNING`, sem
    comparações encadeadas.
  - **Kernel `noinline`:** com o kernel inlinado, o GCC escolhia modos de
    endereçamento diferentes conforme quem chamava. No serial, as 4
    comparações usavam endereço indexado, que vira 2 micro-operações na CPU:
    o `perf` mostrou o dobro de "heavy ops" e 26% de front-end bound, contra
    12%. Com isso o paralelo com 1 thread era **19% mais rápido que o serial**,
    só por sorte de codegen. Sem inline, o serial e o `reduction` executam a
    mesma instanciação do kernel, ou seja, os mesmos bytes de código de máquina.
- **Serial sem OpenMP.** `src/sim_serial.cpp` está na biblioteca `fire_core`,
  compilada **sem** `-fopenmp`. A medição de tempo (`omp_get_wtime`) fica em
  `src/runner.cpp`, fora dela.
- **Medição.** As cópias da grade inicial são feitas fora do cronômetro e já
  tocam todas as páginas de memória, então nenhum page fault entra no tempo
  medido. Há uma execução de aquecimento descartada antes das repetições.

## Estrutura

```
src/        cell.hpp (estados + regra), rng.hpp (hash), kernel.hpp (atualiza uma linha),
            grid.*, sim_serial.*, sim_omp.* (OpenMP), runner.* (laço de gerações + cronômetro),
            demo.* (--demo-race), cli.cpp, main.cpp
tests/      test_serial.cpp: regra, RNG, frente de fogo analítica, conservação, determinismo,
            viés direcional do in-place
            test_parallel.cpp: paralelo == serial (threads x schedules x contadores x grades)
bench/      percolation_sweep.py, benchmark.py, measure_clock.py
analysis/   plots.py, outliers.py
scripts/    make_gif.py
results/    CSVs, gráficos e GIFs versionados
```

## Andamento

- [x] (a) serial + visualização + GIF + varredura de percolação
- [x] (b) paralelo com double buffer + teste de correção (paralelo == serial)
- [x] (c) variantes de contador e de update + demonstração da condição de corrida
- [x] (d) variantes de schedule
- [x] (e) benchmark + gráficos de desempenho
