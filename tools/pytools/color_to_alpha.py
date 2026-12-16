#!/usr/bin/env python3
"""Color to Alpha: make a chosen colour in a PNG fully transparent.

Pixels matching the key colour (within --tolerance) get alpha 0. With
--defringe, anti-aliased edge pixels bordering those areas are "unblended":
the key colour's contribution is removed from their RGB and turned into
partial transparency, so no coloured halo ("ghosting") is left along
diagonals and curves.

Run with:  python3 color_to_alpha.py input.png (-c "#ff00ff" | --top-left) [-o out.png] [--fill] [--defringe]
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image


def parse_color(text: str) -> tuple[int, int, int]:
    """Parse '#rrggbb', 'rrggbb', '#rgb' or 'r,g,b' into an (r, g, b) tuple."""
    s = text.strip()
    if "," in s:
        parts = [int(p) for p in s.split(",")]
        if len(parts) != 3 or not all(0 <= p <= 255 for p in parts):
            raise ValueError(f"invalid colour: {text!r}")
        return tuple(parts)  # type: ignore[return-value]
    s = s.lstrip("#")
    if len(s) == 3:
        s = "".join(c * 2 for c in s)
    if len(s) != 6:
        raise ValueError(f"invalid colour: {text!r}")
    try:
        return tuple(int(s[i : i + 2], 16) for i in (0, 2, 4))  # type: ignore[return-value]
    except ValueError:
        raise ValueError(f"invalid colour: {text!r}") from None


def top_left_color(img: Image.Image) -> tuple[int, int, int]:
    """Return the (r, g, b) colour of the image's top-left pixel."""
    return img.convert("RGB").getpixel((0, 0))


def _flood_region(mask: np.ndarray, seed: tuple[int, int] = (0, 0)) -> np.ndarray:
    """Return the part of boolean `mask` 4-connected to `seed` (x, y), like a
    paint-bucket fill. Works on horizontal runs of True pixels rather than
    single pixels, so it stays fast on large images."""
    h, w = mask.shape
    sx, sy = seed
    region = np.zeros_like(mask)
    if not mask[sy, sx]:
        return region

    # Runs per row as half-open [start, end) column ranges.
    padded = np.zeros((h, w + 2), dtype=np.int8)
    padded[:, 1:-1] = mask
    edges = np.diff(padded, axis=1)
    starts = [np.flatnonzero(edges[y] == 1) for y in range(h)]
    ends = [np.flatnonzero(edges[y] == -1) for y in range(h)]

    seen = [np.zeros(len(r), dtype=bool) for r in starts]
    first = int(np.searchsorted(ends[sy], sx, side="right"))
    seen[sy][first] = True
    stack = [(sy, first)]
    while stack:
        y, i = stack.pop()
        x0, x1 = starts[y][i], ends[y][i]
        region[y, x0:x1] = True
        for ny in (y - 1, y + 1):
            if not 0 <= ny < h or len(starts[ny]) == 0:
                continue
            # Runs in the neighbouring row that overlap columns [x0, x1).
            lo = int(np.searchsorted(ends[ny], x0, side="right"))
            hi = int(np.searchsorted(starts[ny], x1, side="left"))
            for j in range(lo, hi):
                if not seen[ny][j]:
                    seen[ny][j] = True
                    stack.append((ny, j))
    return region


def _dilate(mask: np.ndarray, radius: int) -> np.ndarray:
    """Grow a boolean mask by `radius` pixels (8-connected / square neighbourhood)."""
    out = mask.copy()
    for _ in range(radius):
        grown = out.copy()
        grown[1:, :] |= out[:-1, :]
        grown[:-1, :] |= out[1:, :]
        grown[:, 1:] |= out[:, :-1]
        grown[:, :-1] |= out[:, 1:]
        grown[1:, 1:] |= out[:-1, :-1]
        grown[1:, :-1] |= out[:-1, 1:]
        grown[:-1, 1:] |= out[1:, :-1]
        grown[:-1, :-1] |= out[1:, 1:]
        out = grown
    return out


def _unblend(rgb: np.ndarray, key: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Treat each pixel as a blend of an unknown colour F over the key colour K:
    P = a*F + (1-a)*K. Return the smallest alpha a (per pixel) that explains P,
    and the recovered F. Works on floats in 0..1. (Same idea as GIMP's
    "Color to Alpha".)"""
    diff = rgb - key
    # Per channel: how far P is from K relative to the furthest it could be.
    up = np.where(key < 1.0, diff / np.maximum(1.0 - key, 1e-12), 0.0)
    down = np.where(key > 0.0, -diff / np.maximum(key, 1e-12), 0.0)
    per_channel = np.where(diff > 0, up, np.where(diff < 0, down, 0.0))
    alpha = np.clip(per_channel.max(axis=-1), 0.0, 1.0)
    safe = np.maximum(alpha, 1e-12)[..., None]
    fg = np.clip(key + diff / safe, 0.0, 1.0)
    return alpha, fg


def color_to_alpha(
    img: Image.Image,
    color: tuple[int, int, int],
    tolerance: int = 0,
    defringe: int = 0,
    fill: bool = False,
) -> Image.Image:
    """Return an RGBA copy of `img` with `color` made transparent.

    tolerance: max per-channel difference (0-255) for a pixel to count as the key colour.
    defringe:  width in pixels of the edge band around keyed areas in which
               anti-aliased pixels are unblended from the key colour (0 = off).
    fill:      only affect key-coloured pixels connected to the top-left pixel
               (4-connected, like a paint-bucket fill), leaving enclosed areas alone.
    """
    rgba = np.asarray(img.convert("RGBA"), dtype=np.float64) / 255.0
    rgb, alpha = rgba[..., :3], rgba[..., 3]
    key = np.asarray(color, dtype=np.float64) / 255.0

    dist = np.abs(np.rint(rgb * 255) - np.asarray(color)).max(axis=-1)
    keyed = dist <= tolerance
    if fill:
        keyed = _flood_region(keyed, (0, 0))

    new_rgb = rgb.copy()
    new_alpha = alpha.copy()
    new_alpha[keyed] = 0.0

    if defringe > 0:
        band = _dilate(keyed, defringe) & ~keyed
        if band.any():
            a, fg = _unblend(rgb[band], key)
            new_rgb[band] = fg
            new_alpha[band] = alpha[band] * a

    # Fully transparent pixels: zero RGB so the key colour can't bleed back in
    # through resampling or premultiplication in other software.
    new_rgb[new_alpha == 0.0] = 0.0

    out = np.dstack([new_rgb, new_alpha])
    return Image.fromarray(np.rint(out * 255).astype(np.uint8), "RGBA")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="Make a colour in a PNG fully transparent.",
    )
    ap.add_argument("input", type=Path, help="input image (PNG)")
    key = ap.add_mutually_exclusive_group(required=True)
    key.add_argument(
        "-c", "--color",
        help="colour to remove: '#rrggbb', '#rgb' or 'r,g,b'",
    )
    key.add_argument(
        "-l", "--top-left", action="store_true",
        help="use the colour of the image's top-left pixel as the colour to remove",
    )
    ap.add_argument(
        "-o", "--output", type=Path,
        help="output PNG (default: <input>_transparent.png)",
    )
    ap.add_argument(
        "-f", "--fill", action="store_true",
        help="only remove key-coloured pixels connected to the top-left pixel "
             "(like a paint-bucket fill), keeping enclosed areas",
    )
    ap.add_argument(
        "-t", "--tolerance", type=int, default=0, metavar="N",
        help="per-channel difference (0-255) still treated as the key colour (default 0)",
    )
    ap.add_argument(
        "-d", "--defringe", type=int, nargs="?", const=1, default=0, metavar="PX",
        help="remove anti-aliasing ghosting in a band PX pixels wide around "
             "transparent areas (default band 1 when given without a value)",
    )
    args = ap.parse_args(argv)

    color = None
    if args.color is not None:
        try:
            color = parse_color(args.color)
        except ValueError as e:
            ap.error(str(e))
    if not 0 <= args.tolerance <= 255:
        ap.error("--tolerance must be between 0 and 255")
    if args.defringe < 0:
        ap.error("--defringe must be >= 0")

    output = args.output or args.input.with_name(f"{args.input.stem}_transparent.png")
    try:
        with Image.open(args.input) as img:
            if color is None:
                color = top_left_color(img)
                print("using top-left colour #{:02x}{:02x}{:02x}".format(*color))
            if args.fill and max(
                abs(a - b) for a, b in zip(top_left_color(img), color)
            ) > args.tolerance:
                print("warning: top-left pixel isn't the key colour, so --fill changes nothing",
                      file=sys.stderr)
            result = color_to_alpha(img, color, args.tolerance, args.defringe, args.fill)
    except (OSError, ValueError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    result.save(output, "PNG")
    print(f"wrote {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
