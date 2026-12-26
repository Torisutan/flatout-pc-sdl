#!/usr/bin/env python3
"""Compares pictures of the original and the port: pictures.py ORIGINAL PORT [OUT.png]

ORIGINAL and PORT are folders with files of the same names, saved with FO_SHOTS (see README.md). OUT.png shows both and their
difference four times as strong. Needs numpy and Pillow."""
import pathlib
import sys

import numpy as np
from PIL import Image


def load(path):
    return np.asarray(Image.open(path).convert('RGB')).astype(int)


rows = []
for path in sorted(pathlib.Path(sys.argv[1]).glob('*.bmp')):
    other = pathlib.Path(sys.argv[2]) / path.name
    if not other.exists():
        print(f'{path.name}: missing')
        continue
    a, b = load(path), load(other)
    if a.shape != b.shape:
        print(f'{path.name}: other size')
        continue
    difference = abs(a - b)
    worst = difference.max(2)
    print(f'{path.name}: mean {difference.mean():.2f} of 255, more than 8: {(worst > 8).mean():.2%}, more than 32: {(worst > 32).mean():.2%}')
    rows.append(np.hstack([a, b, np.clip(difference * 4, 0, 255)]))
if len(sys.argv) > 3 and rows:
    Image.fromarray(np.vstack(rows).astype('uint8')).save(sys.argv[3])
