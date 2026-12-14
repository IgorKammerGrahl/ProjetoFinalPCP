#!/usr/bin/env python3
"""Medições rápidas isoladas do benchmark: elas vêm logo depois de execuções de 1 thread?

Uma medição com 4+ threads é "rápida" se ficou abaixo de 0,9x a mediana da sua
configuração. A posição de cada medição na rodada é a coluna `order`.

Uso:
    python3 analysis/outliers.py            # lê results/benchmark.csv
"""
from __future__ import annotations

import sys
from pathlib import Path

import pandas as pd

CSV = Path(__file__).resolve().parent.parent / "results" / "benchmark.csv"
CONFIG = ["bench", "impl", "counter", "count", "schedule", "threads"]
MIN_THREADS = 4
FAST = 0.9
WINDOWS = {1: "logo depois de 1 thread", 2: "até 2 posições depois"}


def main() -> int:
    df = pd.read_csv(CSV).sort_values("order")
    if list(df["order"]) != list(range(len(df))):
        sys.exit("coluna order com falhas ou repetições: a distância entre medições não vale")

    # dropna=False: counter e schedule são vazios no serial.
    median = df.groupby(CONFIG, dropna=False)["time_s"].transform("median")
    df["fast"] = df["time_s"] < FAST * median
    df["distance"] = df["order"] - df["order"].where(df["threads"] == 1).ffill()

    # O grupo sync fica separado: dois terços das medições dele duram menos de
    # 0,1 s, e nessa escala o ruído sozinho passa de 10% com frequência.
    for bench, group in df[df["threads"] >= MIN_THREADS].groupby("bench"):
        fast, normal = group[group["fast"]], group[~group["fast"]]
        print(f"{bench}: {len(group)} medições com {MIN_THREADS}+ threads, "
              f"{len(fast)} rápidas e {len(normal)} normais")
        for window, label in WINDOWS.items():
            print(f"  {label:<25}"
                  f"rápidas {(fast['distance'] <= window).sum():>2} de {len(fast)}   "
                  f"normais {(normal['distance'] <= window).sum():>2} de {len(normal)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
