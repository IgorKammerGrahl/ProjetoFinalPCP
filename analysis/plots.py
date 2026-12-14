#!/usr/bin/env python3
"""Gráficos do projeto (matplotlib), gerados a partir dos CSVs em results/.

Uso:
    python3 analysis/plots.py percolation   # results/percolation.csv -> results/plots/percolation.png
    python3 analysis/plots.py benchmark     # results/benchmark.csv -> sync.png, schedule.png, speedup.png
    python3 analysis/plots.py all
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
        "axes.axisbelow": True,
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
    return save(fig, out)


# ---------------------------------------------------------------------------
# Desempenho (results/benchmark.csv, gravado por bench/benchmark.py)
# ---------------------------------------------------------------------------
COUNTER_LABELS = {
    "critical": "critical", "lock": "lock", "atomic": "atomic",
    "unpadded": "array sem\npadding", "padded": "array com\npadding",
    "reduction": "reduction", "reduction-branchless": "reduction\nsem desvio",
}


def describe(df: pd.DataFrame) -> str:
    r = df.iloc[0]
    reps = df.groupby(["impl", "counter", "count", "schedule", "threads"], dropna=False).size()
    return (f"grade {r['width']}×{r['height']}, {r['steps']} gerações, "
            f"mediana de {reps.min()} medições")


def plot_sync(df: pd.DataFrame, out: Path) -> Path:
    """Tempo por estratégia de sincronização do contador, em escala log."""
    df = df[df["bench"] == "sync"]
    ms = df.groupby(["count", "counter"])["time_s"].median() * 1000
    fig, axes = plt.subplots(1, 2, figsize=(13, 4.8), sharey=True, constrained_layout=True)
    for ax, count, title in zip(axes, ("ignitions", "trees"), (
            "Evento raro: ignições", "Evento frequente: árvores de pé")):
        values = ms[count].reindex(COUNTER_LABELS)
        bars = ax.bar(list(COUNTER_LABELS.values()), values, width=0.62, color=SERIES[0])
        ax.bar_label(bars, [f"{v:.0f}" if v >= 10 else decimal_comma(round(v, 1))
                            for v in values], padding=3, color=INK, fontsize=9.5)
        ax.set_yscale("log")
        ax.yaxis.set_major_formatter(FuncFormatter(decimal_comma))
        ax.grid(axis="x", visible=False)
        ax.tick_params(axis="x", labelsize=8.5)
        ax.set_title(title)
    axes[0].set_ylim(ms.min() / 2, ms.max() * 2)
    axes[0].set_ylabel("tempo (ms, escala log)")
    threads = df["threads"].iloc[0]
    fig.suptitle(f"Custo da sincronização do contador — {describe(df)}, {threads} threads",
                 x=0.01, ha="left", color=INK_2, fontsize=9.5)
    return save(fig, out)


def speedups(df: pd.DataFrame) -> pd.DataFrame:
    """Speedup (mediana, mínimo e máximo) por schedule e threads.

    Todas as curvas usam a MESMA base, a mediana do serial. Dividir cada uma
    pelo próprio tempo com 1 thread esconderia o custo do schedule em si.
    """
    df = df[df["bench"] == "scaling"]
    serial = df.loc[df["impl"] == "serial", "time_s"].median()
    time_s = df[df["impl"] == "omp"].groupby(["schedule", "threads"])["time_s"]
    return pd.DataFrame({"med": serial / time_s.median(), "lo": serial / time_s.max(),
                         "hi": serial / time_s.min()})


def thread_axis(ax: plt.Axes, threads: list[int]) -> None:
    """Eixo X de threads, com as fronteiras da CPU híbrida (i7-13620H).

    Com OMP_PLACES=cores e OMP_PROC_BIND=close, as threads 1 a 6 ocupam os
    P-cores, 7 a 10 os E-cores, e a 11ª em diante volta aos P-cores (HT).
    """
    ax.set_xticks(threads)
    ax.set_xlim(0.5, max(threads) + 0.5)
    ax.set_xlabel("threads")
    ax.grid(axis="x", visible=False)  # deixa visíveis só as fronteiras tracejadas
    for x, text in ((6, "P-cores → E-cores"), (10, "início do hyperthreading")):
        ax.axvline(x, color=INK_2, linestyle=(0, (5, 3)), linewidth=1, zorder=1)
        ax.annotate(text, (x, 0), xycoords=("data", "axes fraction"), xytext=(4, 6),
                    textcoords="offset points", color=INK_2, fontsize=8.5)


def draw_ideal(ax: plt.Axes, top: float) -> None:
    """Reta y = x, cortada no topo do gráfico para não achatar as curvas medidas."""
    ax.plot([0, top], [0, top], color=INK_2, linewidth=1.2, linestyle=(0, (1, 2)),
            label="ideal (y = x)", zorder=2)
    ax.set_ylim(0, top)


def draw_curve(ax: plt.Axes, s: pd.DataFrame, color: str, marker: str, label: str,
               scale: pd.Series | float = 1.0, dx: float = 0.0) -> None:
    """Mediana com barra de erro do mínimo ao máximo das repetições.

    `dx` desloca a curva na horizontal para as barras de curvas diferentes não
    ficarem umas sobre as outras.
    """
    med = s["med"] * scale
    ax.errorbar(s.index + dx, med, yerr=[med - s["lo"] * scale, s["hi"] * scale - med],
                color=color, marker=marker, markersize=8, markeredgecolor=SURFACE,
                markeredgewidth=1.5, elinewidth=1.4, capsize=3.5, label=label, zorder=3)


def plot_schedule(df: pd.DataFrame, out: Path) -> Path:
    sp = speedups(df)
    fig, ax = plt.subplots(figsize=(9, 5.4), constrained_layout=True)
    draw_ideal(ax, sp["hi"].max() * 1.2)
    for schedule, color, marker, dx in zip(("static", "dynamic", "guided"), SERIES, "osD",
                                           (-0.14, 0, 0.14)):
        draw_curve(ax, sp.loc[schedule], color, marker, schedule, dx=dx)
    thread_axis(ax, list(sp.loc["static"].index))
    ax.yaxis.set_major_formatter(FuncFormatter(decimal_comma))
    ax.set_ylabel("speedup sobre o serial")
    ax.set_title("Schedule por número de threads")
    ax.legend(loc="upper left", labelcolor=INK_2)
    fig.suptitle(f"{describe(df[df['bench'] == 'scaling'])}, barras = mínimo e máximo; mesma base "
                 "(serial) para todas as curvas", x=0.01, ha="left", color=INK_2, fontsize=9.5)
    return save(fig, out)


def plot_speedup(df: pd.DataFrame, out: Path) -> Path:
    s = speedups(df).loc["static"]
    threads = list(s.index)
    fig, (ax_s, ax_e) = plt.subplots(1, 2, figsize=(13, 5), constrained_layout=True)

    draw_ideal(ax_s, s["hi"].max() * 1.3)
    draw_curve(ax_s, s, SERIES[0], "o", "medido (static)")
    ax_s.set_ylabel("speedup sobre o serial")
    ax_s.set_title("Speedup")

    percent = 100 / s.index.to_series()
    ax_e.axhline(100, color=INK_2, linewidth=1.2, linestyle=(0, (1, 2)), label="ideal (100%)",
                 zorder=2)
    draw_curve(ax_e, s, SERIES[0], "o", "medido (static)", percent)
    ax_e.set_ylim(0, max(110, (s["hi"] * percent).max() * 1.05))
    ax_e.set_ylabel("eficiência = speedup / threads (%)")
    ax_e.set_title("Eficiência")

    # Rótulo fora da curva: no speedup, acima nos picos e abaixo no resto; na
    # eficiência, que só cai, sempre acima.
    peak = (s["med"] > s["med"].shift(1)) & ~(s["med"] < s["med"].shift(-1))
    for ax, values, text, above in (
            (ax_s, s["med"], lambda v: f"{v:.1f}".replace(".", ","), peak),
            (ax_e, s["med"] * percent, lambda v: f"{v:.0f}%", peak | True)):
        thread_axis(ax, threads)
        ax.yaxis.set_major_formatter(FuncFormatter(decimal_comma))
        for t, v in values.items():
            ax.annotate(text(v), (t, v), xytext=(14, 7) if above[t] else (8, -15), textcoords="offset points",
                        ha="center", color=INK, fontsize=9)
    ax_s.legend(loc="lower right", bbox_to_anchor=(1, 0.08), labelcolor=INK_2)
    ax_e.legend(loc="lower left", bbox_to_anchor=(0, 0.06), labelcolor=INK_2)
    fig.suptitle(f"{describe(df[df['bench'] == 'scaling'])}, barras = mínimo e máximo", x=0.01,
                 ha="left", color=INK_2, fontsize=9.5)
    return save(fig, out)


def save(fig: plt.Figure, out: Path) -> Path:
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out, dpi=200)
    plt.close(fig)
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("which", choices=["percolation", "benchmark", "all"])
    ap.add_argument("--csv", type=Path, default=RESULTS / "benchmark.csv",
                    help="CSV do benchmark (padrão results/benchmark.csv)")
    ap.add_argument("--out-dir", type=Path, default=PLOTS)
    args = ap.parse_args()
    setup_style()

    if args.which in ("percolation", "all"):
        print(plot_percolation(RESULTS / "percolation.csv", args.out_dir / "percolation.png"))
    if args.which in ("benchmark", "all"):
        df = pd.read_csv(args.csv)
        print(plot_sync(df, args.out_dir / "sync.png"))
        print(plot_schedule(df, args.out_dir / "schedule.png"))
        print(plot_speedup(df, args.out_dir / "speedup.png"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
