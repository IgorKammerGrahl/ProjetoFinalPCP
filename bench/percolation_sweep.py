#!/usr/bin/env python3
"""Varredura de percolação: fração da floresta queimada x densidade.

Cada execução roda ATÉ O FOGO APAGAR (--until-extinct), e não por um número
fixo de gerações: com gerações fixas a curva mediria o limite de gerações, e
não a percolação. Perto do limiar crítico o fogo anda por caminhos tortuosos
e pode levar milhares de gerações para apagar; é exatamente esse efeito que
queremos ver.

Cada simulação é serial (1 thread). Várias rodam ao mesmo tempo como
processos independentes, então não há nada compartilhado entre elas.

Saída: as linhas CSV do firesim, sem alteração, em results/percolation.csv.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def frange(start: float, stop: float, step: float) -> list[float]:
    n = round((stop - start) / step)
    return [round(start + i * step, 6) for i in range(n + 1)]


def firesim(binary: Path, *args: str) -> str:
    env = {**os.environ, "OMP_NUM_THREADS": "1"}
    result = subprocess.run([str(binary), *args], check=True, capture_output=True, text=True,
                            env=env)
    return result.stdout


def run_one(binary: Path, size: int, density: float, p_spread: float, seed: int) -> str:
    return firesim(binary, "--impl", "serial", "--size", str(size), "--density", str(density),
                   "--p-spread", str(p_spread), "--seed", str(seed), "--until-extinct",
                   "--reps", "1", "--no-warmup").strip()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bin", type=Path, default=ROOT / "build" / "firesim")
    ap.add_argument("--size", type=int, default=512, help="lado da grade (padrão 512)")
    ap.add_argument("--dmin", type=float, default=0.40)
    ap.add_argument("--dmax", type=float, default=1.00)
    ap.add_argument("--dstep", type=float, default=0.01)
    ap.add_argument("--p-spread", type=float, nargs="+", default=[0.7, 0.85, 1.0])
    ap.add_argument("--seeds", type=int, default=20, help="sementes por ponto (padrão 20)")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--out", type=Path, default=ROOT / "results" / "percolation.csv")
    args = ap.parse_args()

    if not args.bin.exists():
        sys.exit(f"binário não encontrado: {args.bin} (compile antes com cmake --build build)")

    header = firesim(args.bin, "--csv-header", "--size", "1", "--steps", "0", "--reps", "1",
                     "--no-warmup").splitlines()[0]

    jobs = [(d, p, s) for p in args.p_spread
            for d in frange(args.dmin, args.dmax, args.dstep)
            for s in range(1, args.seeds + 1)]
    print(f"{len(jobs)} simulações {args.size}x{args.size} em {args.jobs} processos...",
          file=sys.stderr)

    rows: dict[tuple[float, float, int], str] = {}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = {pool.submit(run_one, args.bin, args.size, d, p, s): (d, p, s)
                   for d, p, s in jobs}
        for done, fut in enumerate(as_completed(futures), 1):
            rows[futures[fut]] = fut.result()
            if done % 250 == 0 or done == len(jobs):
                print(f"  {done}/{len(jobs)}", file=sys.stderr)

    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("w") as f:
        f.write(header + "\n")
        for key in sorted(rows):
            f.write(rows[key] + "\n")
    print(f"gravado: {args.out}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
