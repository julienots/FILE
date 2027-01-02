#!/usr/bin/env python3
"""Piloter AGR Engine depuis un terminal, avec ou sans écran."""
import argparse
import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from agr_html import regrouper

BIN = Path(os.environ.get("AGR_BIN", Path(__file__).resolve().parents[1])).resolve()


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def run(program, *args, work):
    env = dict(os.environ, SDL_VIDEO_DRIVER="offscreen", SDL_AUDIO_DRIVER="dummy",
               EGL_PLATFORM="surfaceless", XDG_RUNTIME_DIR=str(work))
    env.setdefault("SDL_OPENGL_LIBRARY", "libGL.so.1")
    env.setdefault("LIBGL_ALWAYS_SOFTWARE", "1")
    proc = subprocess.run([BIN / program, *args], env=env, cwd=work, text=True,
                          stderr=subprocess.STDOUT, stdout=subprocess.PIPE,
                          errors="replace", timeout=120)
    print(proc.stdout, file=sys.stderr, end="")
    if proc.returncode or "ERROR " in proc.stdout or "FATAL " in proc.stdout:
        raise ValueError(f"{program} a signalé une erreur (code {proc.returncode})")


def scene(project):
    meta = read(project / "project.agrproject")
    path = (project / meta["startupScene"]).resolve()
    if project not in path.parents or path.suffix != ".agrscene":
        raise ValueError("Scène de départ en dehors du projet ou format inconnu")
    data = read(path)
    if data["format"] != "agr.scene":
        raise ValueError("Scène AGR attendue")
    return path, data


def compatible(old, new):
    if isinstance(old, list):
        return (isinstance(new, list) and len(old) == len(new)
                and all(compatible(a, b) for a, b in zip(old, new)))
    if type(old) in (float, int):
        return type(new) in (float, int) and math.isfinite(new)
    return type(old) in (bool, str) and type(old) is type(new)


def edit(project, args):
    path, data = scene(project)
    matches = []
    for e in data["entities"]:
        c = e["components"]
        name = c.get("Name", {}).get("name", "")
        if args.command == "info":
            print(e["id"], name, ", ".join(c), sep="\t")
        elif args.entity in (name, e["id"]):
            matches.append(c)
    if args.command == "info":
        return
    if len(matches) != 1:
        raise ValueError("Indiquez un identifiant ou un nom d’entité unique (voir info)")
    fields = matches[0][args.component]
    old = fields[args.field]
    value = json.loads(args.value)
    if not compatible(old, value):
        raise ValueError(f"Type ou dimension incompatible avec {old!r}")
    fields[args.field] = value
    text = json.dumps(data, indent=2, ensure_ascii=False, allow_nan=False)
    with tempfile.TemporaryDirectory(dir=path.parent) as temp:
        new = Path(temp) / path.name
        new.write_text(text + "\n", encoding="utf-8")
        new.chmod(path.stat().st_mode & 0o777)
        new.replace(path)
    print(f"{path}  {old!r} → {value!r}")


def export(project, args, work):
    dest = args.output
    if dest.exists() or dest.is_symlink():
        raise FileExistsError(dest)
    out = work / "out"
    web = args.command == "web"
    run("agr_editor", "--project", project, "--export", "web" if web else "desktop",
        "--output", out, work=work)
    if web:
        html = regrouper(out)
        with dest.open("x", encoding="utf-8") as f:
            f.write(html)
    else:
        manifests = list(out.glob("*/game/game.json"))
        if len(manifests) != 1:
            raise ValueError("Export natif introuvable")
        manifest = manifests[0]
        meta = read(manifest)
        meta["splashSeconds"] = 0
        manifest.write_text(json.dumps(meta), encoding="utf-8")
        user = work / "user"
        user.mkdir()
        run("agr_player", "--game", manifest.parent, "--user", user, "--opengl",
            "--frames", str(args.frame + 2), "--screenshot", "user://shot.png",
            "--screenshot-frame", str(args.frame), work=work)
        shot = (user / "shot.png").read_bytes()
        if not shot.startswith(b"\x89PNG\r\n\x1a\n"):
            raise ValueError("Capture PNG invalide")
        with dest.open("xb") as f:
            f.write(shot)
    print(dest.absolute())


def main():
    parser = argparse.ArgumentParser(description=__doc__, prog="agr")
    subs = parser.add_subparsers(dest="command", required=True)
    for name, desc in [
        ("new", "Créer un projet dans un nouveau dossier"),
        ("info", "Lister les entités de la scène de départ"),
        ("set", "Modifier un champ avec une valeur JSON"),
        ("install", "Installer un kit du catalogue local et ses dépendances"),
        ("preview", "Exécuter un projet de confiance et produire un PNG"),
        ("web", "Générer une page HTML 2D autonome")]:
        p = subs.add_parser(name, help=desc)
        p.add_argument("project", type=Path)
        if name == "new":
            p.add_argument("--template", default="empty2d")
        elif name == "set":
            for key in ("entity", "component", "field", "value"):
                p.add_argument(key)
        elif name == "install":
            p.add_argument("package")
        elif name in ("web", "preview"):
            p.add_argument("output", type=Path)
            if name == "preview":
                p.add_argument("--frame", default=20, type=int)
    args = parser.parse_args()
    project = args.project.resolve()
    if args.command in ("info", "set"):
        return edit(project, args)
    with tempfile.TemporaryDirectory(prefix="agr-") as temp:
        work = Path(temp).resolve()
        if args.command == "new":
            if project.exists() or args.project.is_symlink():
                raise FileExistsError(project)
            return run("agr_editor", "--create-project", project, "--name", project.name,
                       "--template", args.template, work=work)
        if not (project / "project.agrproject").is_file():
            raise ValueError("Dossier de projet introuvable")
        if args.command == "install":
            repo = (BIN / "editor_resources/packages").as_uri()
            return run("agr_editor", "--project", project, "--install-package", args.package,
                       "--repository", repo, work=work)
        if args.command == "preview" and not 1 <= args.frame <= 3600:
            parser.error("--frame doit être entre 1 et 3600")
        export(project, args, work)


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, TypeError, ValueError, OverflowError, subprocess.TimeoutExpired) as exc:
        sys.exit(f"AGR · {exc}")
