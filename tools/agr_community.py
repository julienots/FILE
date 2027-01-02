"""Assemble the offline community kit from a trusted, unpacked AGR Linux release."""
import argparse
import html
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import zipfile

from agr_package import verify

ROOT = Path(__file__).resolve().parents[1]
COMMUNITY = ROOT / "community"
INDEX = ROOT / "editor/resources/packages"


def catalogue():
    docs = (COMMUNITY / "README.md").read_text(encoding="utf-8")
    index = re.search(r"https://raw\.githubusercontent\.com/\S+/index\.json", docs).group()
    prefix = index.split("/editor/resources/")[0]
    issues = re.findall(r"^- \[(.+?)\]\((https://github\.com/\S+/issues/new\?\S+)\)$", docs, re.M)
    if len(issues) != 4:
        raise ValueError("Liens de participation incomplets")
    links = "".join(f'<a href="{html.escape(url)}">{html.escape(label)} ↗</a>' for label, url in issues)
    data = json.loads((INDEX / "index.json").read_text(encoding="utf-8"))["packages"]
    cards = []
    featured = ["tap-challenge", "countdown", "combo-score", "local-scores"]
    data.sort(key=lambda m: featured.index(m["name"]) if m["name"] in featured else len(featured))
    for item in data:
        name = item["name"]
        deps = ", ".join(item["dependencies"])
        location = prefix.replace("raw.githubusercontent.com/julienots/FILE/", "github.com/julienots/FILE/tree/")
        command = f"agr_editor --project MonJeu --install-package {name} --repository {index}"
        cards.append(f"""<article data-demo="{int(name in featured)}">
        <small>v{html.escape(item["version"])} {" · ÉCLATS" if name in featured else ""}</small>
        <h3>{name}</h3><p>{html.escape(item["description"])}</p>
        <span>{html.escape("Dépendances · " + deps) if deps else "Sans dépendance"}</span>
        <footer><button data-copy="{html.escape(command)}">Copier la commande</button>
        <a href="{location}/packages/{name}">Source ↗</a></footer></article>""")
    template = (COMMUNITY / "catalogue.html").read_text(encoding="utf-8")
    return (template.replace("@ISSUES@", links).replace("@INDEX@", html.escape(index))
            .replace("@TOTAL@", str(len(data))).replace("@CARDS@", "\n".join(cards)))


def build(engine, output):
    verify(ROOT / "packages", INDEX)
    demo = engine / "examples/Eclats"
    if (demo / "assets/scripts/eclats.lua").read_bytes() != (COMMUNITY / "eclats.lua").read_bytes():
        raise ValueError("La démonstration et le script source diffèrent")
    with tempfile.TemporaryDirectory() as temp:
        game = Path(temp) / "Eclats.html"
        subprocess.run([engine / "agr", "web", demo, game], check=True)
        page = catalogue()
        archive = Path(temp) / "pack.zip"
        with zipfile.ZipFile(archive, "x", zipfile.ZIP_DEFLATED, strict_timestamps=False) as z:
            z.writestr("index.html", page)
            z.write(game, game.name)
            z.write(ROOT / "tools/agr_package.py", "tools/agr_package.py")
            z.write(ROOT / "CONTRIBUTING.md", "CONTRIBUTING.md")
            z.write(ROOT / "docs/PRODUCTION.md", "docs/PRODUCTION.md")
            z.write(ROOT / "docs/brand/agr-logo.svg", "agr-logo.svg")
            for name in ["README.md", "CLAUDE.md", "ASSISTANTS.md", "eclats.lua"]:
                z.write(COMMUNITY / name, f"community/{name}")
            for folder, target in [(demo, "Eclats"), (INDEX, "catalogue"), (ROOT / "packages", "packages")]:
                for f in sorted(folder.rglob("*")):
                    if f.is_symlink() or f.name.startswith(".") or not f.is_file():
                        continue
                    if folder == demo and f.relative_to(folder).parts[0] not in (
                            "project.agrproject", "assets", "scenes", "packages"):
                        continue
                    z.write(f, Path(target) / f.relative_to(folder))
        with archive.open("rb") as src, output.open("xb") as dest:
            shutil.copyfileobj(src, dest)


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("engine", type=Path)
    args.add_argument("output", type=Path)
    opts = args.parse_args()
    build(opts.engine.resolve(), opts.output)
