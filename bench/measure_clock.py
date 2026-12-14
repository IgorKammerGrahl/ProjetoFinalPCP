#!/usr/bin/env python3
"""Frequência efetiva dos P-cores com 1 (serial), 2, 4 e 6 threads.

Frequência efetiva = ciclos / tempo de CPU, os dois contados pelo `perf stat`
só para o processo do firesim e somados em todas as threads. É a média real
durante a execução, sem amostragem.

O problema é o do experimento `scaling` de benchmark.py (4096², ignitions,
reduction, static), com 1000 gerações numa execução só: assim a inicialização e
o checksum, que rodam em 1 thread, quase não pesam na média. Como no benchmark,
há 60 s de carga antes e a ordem é embaralhada.

`speedup_max` = threads x clock / clock do serial: o que se conseguiria se a
única perda fosse a queda da frequência.

Precisa do `perf`. O evento cpu_core/cycles/ conta só os P-cores da CPU híbrida.

Saída: results/clock.csv, uma linha por medição.
"""
from __future__ import annotations

import csv
import os
import random
import statistics
import subprocess
import sys

from benchmark import AFFINITY, ROOT, environment, preheat, require_performance

THREADS = [1, 2, 4, 6]
REPS = 7
BINARY = ROOT / "build" / "firesim"
OUT = ROOT / "results" / "clock.csv"


def measure(threads: int) -> dict[str, str | int]:
    impl = "serial" if threads == 1 else "omp"
    env = {**os.environ, **AFFINITY, "OMP_NUM_THREADS": str(threads), "LC_ALL": "C"}
    result = subprocess.run(
        ["perf", "stat", "-x", ";", "-e", "task-clock:u,cpu_core/cycles/u", str(BINARY),
         "--impl", impl, "--size", "4096", "--steps", "1000", "--reps", "1", "--no-warmup",
         "--csv-header"], check=True, capture_output=True, text=True, env=env)
    [row] = csv.DictReader(result.stdout.splitlines())
    # perf -x: valor;unidade;evento;...  (task-clock em ms)
    cpu_ms, cycles = (float(line.split(";")[0]) for line in result.stderr.splitlines())
    return {"impl": impl, "threads": threads, "time_s": row["time_s"], "cpu_ms": f"{cpu_ms:.2f}",
            "cycles": f"{cycles:.0f}", "ghz": f"{cycles / cpu_ms / 1e6:.3f}"}


def main() -> int:
    if not BINARY.exists():
        sys.exit(f"binário não encontrado: {BINARY} (compile antes com cmake --build build)")
    require_performance(environment())
    preheat(BINARY)

    jobs = THREADS * REPS
    random.Random(2026).shuffle(jobs)
    rows = []
    with OUT.open("w", newline="") as f:
        for order, threads in enumerate(jobs):
            row = {"order": order, **measure(threads)}
            if not rows:
                writer = csv.DictWriter(f, fieldnames=list(row), lineterminator="\n")
                writer.writeheader()
            writer.writerow(row)
            f.flush()
            rows.append(row)

    ghz = {t: statistics.median(float(r["ghz"]) for r in rows if r["threads"] == t)
           for t in THREADS}
    print("threads  clock (GHz)  speedup_max")
    for t in THREADS:
        print(f"{t:7}  {ghz[t]:11.2f}  {t * ghz[t] / ghz[1]:11.2f}")
    print(f"gravado: {OUT}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
