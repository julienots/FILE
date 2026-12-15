#!/usr/bin/env python3
"""Computes AGR's overall score against Godot from docs/COMPARAISON_GODOT.md.

The first table of that document lists each element with its weight and its percentage:

    | Élément | Poids | AGR / Godot | Ce qu'AGR a | Ce qui manque face à Godot |

Two averages, weighted by "Poids":
  * bounded: each element counts at most 100 % (AGR being ahead on one element does not
    make up for a gap elsewhere). This is the headline score.
  * unbounded: elements where AGR is ahead count above 100 %.

Usage: python3 tools/score_godot.py [path/to/COMPARAISON_GODOT.md] [--check]
--check fails (exit 1) when the score written in the document ("**NN %** borné") differs
from the computed one, so the document cannot drift from its table.
"""
import re
import sys
from pathlib import Path


def parse(text: str):
    rows = []
    header_seen = False
    for line in text.splitlines():
        if not line.startswith("|"):
            if header_seen and rows:
                break  # end of the first table
            continue
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if not header_seen:
            if len(cells) >= 3 and cells[0] == "Élément" and cells[1] == "Poids":
                header_seen = True
            continue
        if set(cells[0]) <= set("-: "):
            continue  # separator row
        weight = int(cells[1])
        pct = int(re.search(r"(\d+)\s*%", cells[2]).group(1))
        rows.append((cells[0].replace("**", ""), weight, pct))
    if not rows:
        raise SystemExit("no '| Élément | Poids | AGR / Godot |' table found")
    return rows


def main(argv):
    check = "--check" in argv
    paths = [a for a in argv if not a.startswith("--")]
    path = Path(paths[0]) if paths else Path(__file__).resolve().parent.parent / "docs" / "COMPARAISON_GODOT.md"
    text = path.read_text(encoding="utf-8")
    rows = parse(text)
    total = sum(w for _, w, _ in rows)
    bounded = sum(w * min(p, 100) for _, w, p in rows) / total
    unbounded = sum(w * p for _, w, p in rows) / total
    print(f"{len(rows)} éléments, poids total {total}")
    print(f"score borné (chaque élément plafonné à 100 %) : {bounded:.1f} %")
    print(f"score non borné : {unbounded:.1f} %")
    print("plus gros gains possibles :")
    gaps = sorted(((w * (100 - p) / total, n, w, p) for n, w, p in rows if p < 100), reverse=True)
    for gain, name, w, p in gaps[:6]:
        print(f"  {name[:48]:48s} poids {w:2d}  {p:3d} %  -> +{gain:.1f} pt si 100 %")
    if check:
        m = re.search(r"\*\*(\d+)\s*%\*\*\s*borné", text)
        if not m:
            print("--check: no '**NN %** borné' in the document")
            return 1
        if int(m.group(1)) != int(bounded):  # the document gives the truncated value
            print(f"--check: the document says {m.group(1)} %, the table gives {bounded:.1f} %")
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
