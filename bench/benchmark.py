#!/usr/bin/env python3
"""Benchmark de desempenho: sincronização do contador, schedules e speedup.

Dois experimentos (coluna `bench` do CSV):

  sync     estratégias do contador, 6 threads (só P-cores), --count ignitions e
           trees, grade 2048², 50 gerações
  scaling  serial + static/dynamic/guided com 1 a 16 threads, --count
           ignitions, reduction, grade 4096², 200 gerações

Cada medição é um processo separado com 1 execução de aquecimento descartada e
1 medida. A lista (configuração x repetição) é EMBARALHADA: se a CPU esquentar
e baixar a frequência no meio do caminho, o efeito se espalha por todas as
configurações em vez de penalizar sempre as últimas. A mediana é calculada
depois, em analysis/plots.py.

Antes da primeira medição há 60 s de carga descartada. Fria, a CPU do notebook
sustenta ~3,8 GHz com 6 threads por uns 15 s, bate no limite térmico e cai para
~2,3 GHz. Sem essa carga, as primeiras medições saem até 45% mais rápidas, e
embaralhar não basta: com 7 repetições, uma configuração sorteada várias vezes
no começo fica com a mediana errada.

OMP_PLACES=cores e OMP_PROC_BIND=close valem para todas as execuções. No serial
isso prende o processo ao núcleo 0 (P-core): sem isso ele poderia cair num
E-core, e a base de todos os speedups ficaria errada.

Saída: results/benchmark.csv (linhas do firesim + colunas bench e order) e
results/benchmark_env.txt (hardware, energia e compilador).
"""
from __future__ import annotations

import argparse
import csv
import os
import platform
import random
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
AFFINITY = {"OMP_PLACES": "cores", "OMP_PROC_BIND": "close"}
COUNTERS = ["critical", "lock", "atomic", "unpadded", "padded", "reduction",
            "reduction-branchless"]
SCHEDULES = ["static", "dynamic", "guided"]
# 6 = último ponto só com P-cores; 10 = último sem hyperthreading; 12 = logo depois.
THREADS = [1, 2, 4, 6, 8, 10, 12, 16]
PREHEAT_S = 60


def configs(quick: bool) -> list[tuple[str, int, list[str]]]:
    """Lista de (experimento, threads, argumentos do firesim)."""
    sync_size, sync_steps, size, steps = (256, 10, 512, 20) if quick else (2048, 50, 4096, 200)
    sync = ["--size", str(sync_size), "--steps", str(sync_steps)]
    scaling = ["--size", str(size), "--steps", str(steps), "--count", "ignitions"]
    return (
        [("sync", 6, [*sync, "--count", count, "--counter", counter])
         for count in ("ignitions", "trees") for counter in COUNTERS]
        + [("scaling", 1, [*scaling, "--impl", "serial"])]
        + [("scaling", t, [*scaling, "--schedule", s]) for s in SCHEDULES for t in THREADS]
    )


def run(binary: Path, threads: int, args: list[str]) -> dict[str, str]:
    env = {**os.environ, **AFFINITY, "OMP_NUM_THREADS": str(threads)}
    out = subprocess.run([str(binary), *args, "--reps", "1", "--csv-header"], check=True,
                         capture_output=True, text=True, env=env).stdout
    [row] = csv.DictReader(out.splitlines())
    if int(row["threads"]) != threads:
        sys.exit(f"equipe com {row['threads']} threads, pedidas {threads}: {args}")
    return row


def output_of(*cmd: str) -> str:
    try:
        return subprocess.run(cmd, check=True, capture_output=True, text=True,
                              env={**os.environ, "LC_ALL": "C"}).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return "desconhecido"


def environment() -> str:
    cpu = next((line.split(":", 1)[1].strip() for line in output_of("lscpu").splitlines()
                if line.startswith("Model name")), "desconhecido")
    governor = Path("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor")
    mains = [p.read_text().strip() for p in Path("/sys/class/power_supply").glob("*/online")
             if (p.parent / "type").read_text().strip() == "Mains"]
    return "\n".join([
        f"data: {time.strftime('%Y-%m-%d %H:%M')}",
        f"cpu: {cpu} ({os.cpu_count()} CPUs lógicas)",
        f"kernel: {platform.system()} {platform.release()}",
        f"compilador: {output_of('c++', '--version').splitlines()[0]}",
        f"perfil de energia: {output_of('powerprofilesctl', 'get')}",
        f"governor: {governor.read_text().strip() if governor.exists() else 'desconhecido'}",
        f"na tomada: {'sim' if '1' in mains else 'não'}",
        *(f"{k}: {v}" for k, v in AFFINITY.items()),
    ]) + "\n"


def require_performance(env: str) -> None:
    if "perfil de energia: performance" not in env:
        sys.exit("perfil de energia não é performance: rode `powerprofilesctl set performance`")


def preheat(binary: Path) -> None:
    """Carga descartada com 6 threads, para medir no regime sustentado da CPU."""
    heat = next(c for c in configs(quick=False) if c[0] == "scaling" and c[1] == 6)
    print(f"aquecendo a CPU por {PREHEAT_S} s...", file=sys.stderr)
    start = time.monotonic()
    while time.monotonic() - start < PREHEAT_S:
        run(binary, heat[1], heat[2])


def check_results(rows: list[dict[str, str]]) -> None:
    """Toda execução do mesmo problema tem que dar a mesma grade e o mesmo contador."""
    seen: dict[tuple[str, str], set[tuple[str, str]]] = {}
    for r in rows:
        seen.setdefault((r["bench"], r["count"]), set()).add((r["checksum"], r["count_total"]))
    wrong = {k: v for k, v in seen.items() if len(v) != 1}
    if wrong:
        sys.exit(f"ERRO: resultados divergentes, tempos não são comparáveis: {wrong}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bin", type=Path, default=ROOT / "build" / "firesim")
    ap.add_argument("--reps", type=int, default=7, help="medições por configuração (padrão 7)")
    ap.add_argument("--out", type=Path, default=ROOT / "results" / "benchmark.csv")
    ap.add_argument("--quick", action="store_true",
                    help="grades minúsculas, só para testar o script")
    args = ap.parse_args()

    if not args.bin.exists():
        sys.exit(f"binário não encontrado: {args.bin} (compile antes com cmake --build build)")

    env = environment()
    print(env, file=sys.stderr)
    if not args.quick:
        require_performance(env)

    jobs = configs(args.quick) * args.reps
    random.Random(2026).shuffle(jobs)  # semente fixa: a mesma ordem pode ser repetida

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.with_name(args.out.stem + "_env.txt").write_text(env)
    rows: list[dict[str, str]] = []

    if not args.quick:
        preheat(args.bin)

    start = time.monotonic()
    with args.out.open("w", newline="") as f:
        writer = None
        for order, (bench, threads, sim_args) in enumerate(jobs):
            row = {"bench": bench, "order": str(order), **run(args.bin, threads, sim_args)}
            if writer is None:
                writer = csv.DictWriter(f, fieldnames=list(row), lineterminator="\n")
                writer.writeheader()
            writer.writerow(row)
            f.flush()  # uma interrupção não perde o que já foi medido
            rows.append(row)
            if (order + 1) % 20 == 0 or order + 1 == len(jobs):
                print(f"  {order + 1}/{len(jobs)}  {time.monotonic() - start:.0f} s",
                      file=sys.stderr)
    check_results(rows)
    print(f"gravado: {args.out}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
