#!/usr/bin/env python3
"""Converte os frames PPM gravados pelo firesim (--frames-every) num GIF animado.

Os frames já vêm coloridos do C++ (EMPTY marrom, TREE verde, BURNING laranja,
BURNT cinza escuro); este script só redimensiona e monta a animação.

Exemplo:
    ./build/firesim --size 512 --density 0.85 --steps 400 --reps 1 \\
        --frames-every 4 --frames-dir frames
    python3 scripts/make_gif.py frames results/fire.gif
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

from PIL import Image


def fit(im: Image.Image, size: int) -> Image.Image:
    """Ajusta o maior lado a ~`size` px: BOX para reduzir, fator inteiro para ampliar."""
    longest = max(im.size)
    if longest > size:
        scale = size / longest
        new = (max(1, round(im.width * scale)), max(1, round(im.height * scale)))
        return im.resize(new, Image.Resampling.BOX)
    factor = size // longest
    if factor >= 2:
        return im.resize((im.width * factor, im.height * factor), Image.Resampling.NEAREST)
    return im


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("frames_dir", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--fps", type=float, default=15.0)
    ap.add_argument("--size", type=int, default=512, help="maior lado do GIF em pixels")
    ap.add_argument("--hold", type=float, default=2.0, help="segundos parado no último frame")
    args = ap.parse_args()

    paths = sorted(args.frames_dir.glob("frame_*.ppm"))
    if not paths:
        sys.exit(f"nenhum frame_*.ppm em {args.frames_dir}")

    frames = []
    for path in paths:
        with Image.open(path) as im:
            # GIF guarda no máximo 256 cores por frame. Sem redução há só 4
            # cores (os estados); com redução BOX surgem misturas nas bordas
            # do fogo, que a quantização por median cut aproxima bem.
            frames.append(fit(im.convert("RGB"), args.size).quantize(
                colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE))

    durations = [round(1000 / args.fps)] * len(frames)
    durations[-1] += round(args.hold * 1000)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(args.output, save_all=True, append_images=frames[1:], duration=durations,
                   loop=0, disposal=1)
    print(f"{args.output}: {len(frames)} frames, {frames[0].width}x{frames[0].height}px")
    return 0


if __name__ == "__main__":
    sys.exit(main())
