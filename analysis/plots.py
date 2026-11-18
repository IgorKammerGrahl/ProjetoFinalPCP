#!/usr/bin/env python3
"""Gráficos do projeto (matplotlib), gerados a partir dos CSVs em results/.

Uso:
    python3 analysis/plots.py percolation   # results/percolation.csv -> results/plots/percolation.png
    python3 analysis/plots.py all

Os gráficos de desempenho (tempo, speedup, eficiência, contadores, schedules,
RNGs) entram aqui na etapa (e).
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")  # só gera arquivos; não precisa de janela
import matplotlib.pyplot as plt  # noqa: E402
import pandas as pd  # noqa: E402
from matplotlib.ticker import FuncFormatter  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
RESULTS = ROOT / "results"
PLOTS = RESULTS / "plots"

# Paleta: superfície clara, tinta neutra, 3 cores categóricas validadas como
# conjunto (seguras para daltonismo em todos os pares). Cor segue a entidade:
# a mesma série tem sempre a mesma cor em todos os gráficos.
SURFACE = "#fcfcfb"
INK = "#0b0b0b"
INK_2 = "#52514e"
MUTED = "#8a8984"
GRID = "#e6e5e0"
SERIES = ["#2a78d6", "#eb6834", "#1baf7a"]

SITE_PERCOLATION_THRESHOLD = 0.592746  # rede quadrada, vizinhança de von Neumann


def setup_style() -> None:
    plt.rcParams.update({
        "figure.facecolor": SURFACE,
        "axes.facecolor": SURFACE,
        "savefig.facecolor": SURFACE,
        "axes.edgecolor": GRID,
        "axes.labelcolor": INK_2,
        "axes.titlecolor": INK,
        "axes.titlesize": 12,
        "axes.titleweight": "bold",
        "axes.titlelocation": "left",
        "axes.grid": True,
        "axes.spines.top": False,
        "axes.spines.right": False,
        "grid.color": GRID,
        "grid.linewidth": 0.8,
        "xtick.color": INK_2,
        "ytick.color": INK_2,
        "xtick.major.size": 0,
        "ytick.major.size": 0,
        "font.size": 10,
        "legend.frameon": False,
        "lines.linewidth": 2,
    })


def decimal_comma(x: float, _pos: int | None = None) -> str:
    return f"{x:g}".replace(".", ",")


def fmt(x: float) -> str:
    return decimal_comma(x)


# ---------------------------------------------------------------------------
# Percolação: fração queimada e duração do incêndio x densidade
# ---------------------------------------------------------------------------
def plot_percolation(csv: Path, out: Path, default_density: float = 0.85,
                     default_p: float = 0.7) -> Path:
    df = pd.read_csv(csv)
    df["burned"] = (df["initial_trees"] - df["final_trees"]) / df["initial_trees"]
    size = int(df["width"].iloc[0])
    seeds = df.groupby(["p_spread", "density"]).size().max()

    stats = (df.groupby(["p_spread", "density"])
               .agg(burned_med=("burned", "median"),
                    burned_q1=("burned", lambda s: s.quantile(0.25)),
                    burned_q3=("burned", lambda s: s.quantile(0.75)),
                    gen_med=("generations", "median"),
                    gen_q1=("generations", lambda s: s.quantile(0.25)),
                    gen_q3=("generations", lambda s: s.quantile(0.75)))
               .reset_index())

    p_values = sorted(stats["p_spread"].unique())
    fig, (ax_b, ax_g) = plt.subplots(1, 2, figsize=(12, 4.6), constrained_layout=True)

    for i, p in enumerate(p_values):
        s = stats[stats["p_spread"] == p]
        color = SERIES[i % len(SERIES)]
        label = f"p_spread = {fmt(p)}"
        ax_b.fill_between(s["density"], s["burned_q1"], s["burned_q3"], color=color,
                          alpha=0.18, linewidth=0)
        ax_b.plot(s["density"], s["burned_med"], color=color, label=label)
        ax_g.fill_between(s["density"], s["gen_q1"], s["gen_q3"], color=color, alpha=0.18,
                          linewidth=0)
        ax_g.plot(s["density"], s["gen_med"], color=color, label=label)

        # Rótulo direto ao lado da subida de cada curva (identidade sem depender só da cor).
        crossing = s[s["burned_med"] >= 0.5].iloc[0]
        ax_b.annotate(f"p = {fmt(p)}", (crossing["density"], 0.5), xytext=(6, -38),
                      textcoords="offset points", color=INK_2, fontsize=9,
                      arrowprops=dict(arrowstyle="-", color=color, lw=1))
        peak = s.loc[s["gen_med"].idxmax()]
        ax_g.annotate(f"p = {fmt(p)}", (peak["density"], peak["gen_q3"]), xytext=(6, 0),
                      textcoords="offset points", ha="left", va="center", color=INK_2,
                      fontsize=9)

    for ax in (ax_b, ax_g):
        ax.axvline(SITE_PERCOLATION_THRESHOLD, color=MUTED, linestyle=(0, (4, 3)), linewidth=1)
        ax.xaxis.set_major_formatter(FuncFormatter(decimal_comma))
        ax.yaxis.set_major_formatter(FuncFormatter(decimal_comma))
        ax.set_xlabel("densidade inicial de árvores")
        ax.set_xlim(stats["density"].min(), stats["density"].max())

    ax_b.text(SITE_PERCOLATION_THRESHOLD - 0.006, 0.97,
              "limiar de percolação\nde sítios (0,593)", ha="right", va="top", color=MUTED,
              fontsize=8.5)
    ax_b.set_ylim(0, 1.02)
    ax_b.set_ylabel("fração das árvores que queimou")
    ax_b.set_title("Quanto da floresta queima")
    ax_b.legend(loc="center left", labelcolor=INK_2)

    # Marca o padrão escolhido para o simulador.
    d = stats[(stats["p_spread"] == default_p) & (stats["density"].round(4) == default_density)]
    if not d.empty:
        y = float(d["burned_med"].iloc[0])
        ax_b.plot([default_density], [y], marker="o", markersize=8, color=INK,
                  markeredgecolor=SURFACE, markeredgewidth=2, zorder=5)
        ax_b.annotate(f"padrão do simulador\n(densidade {fmt(default_density)}, "
                      f"p = {fmt(default_p)})", (default_density, y), xytext=(0, -46),
                      textcoords="offset points", ha="center", color=INK, fontsize=8.5,
                      arrowprops=dict(arrowstyle="-", color=INK_2, lw=0.8))

    ax_g.set_ylim(bottom=0)
    ax_g.set_ylabel("gerações até o fogo apagar")
    ax_g.set_title("Quanto tempo o incêndio dura")

    fig.suptitle(f"Transição de percolação — grade {size}×{size}, {seeds} sementes por ponto "
                 f"(linha = mediana, faixa = quartis)", x=0.01, ha="left", color=INK_2,
                 fontsize=9.5)
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out, dpi=200)
    plt.close(fig)
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("which", choices=["percolation", "all"])
    args = ap.parse_args()
    setup_style()

    if args.which in ("percolation", "all"):
        print(plot_percolation(RESULTS / "percolation.csv", PLOTS / "percolation.png"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
