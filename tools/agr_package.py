"""Create and check a collection of AGR kits. Building uses the real editor, never a custom archive writer."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def require(condition, message):
    if not condition:
        raise ValueError(message)


def valid_name(value):
    return isinstance(value, str) and re.fullmatch(r"[a-z0-9][a-z0-9._-]{0,63}", value) and not value.endswith(".")


def init(root, name, author, description):
    require(valid_name(name), "Nom invalide")
    require(author.strip() and description.strip(), "Auteur et description requis")
    folder = root / name
    folder.mkdir(parents=True, exist_ok=False)
    kit = folder / "assets/kits" / name
    kit.mkdir(parents=True)
    metadata = dict(name=name, version="1.0.0", author=author, description=description, dependencies=[])
    (folder / "package.json").write_text(json.dumps(metadata, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    (kit / "main.lua").write_text('local M = {}\nfunction M.double(n) return 2 * n end\nreturn M\n', encoding="utf-8")
    (folder / "README.md").write_text(
        f'# {name}\n\n{description}\n\n```lua\nlocal kit = require("assets://kits/{name}/main.lua")\n'
        'assert(kit.double(3) == 6)\n```\n', encoding="utf-8")
    print(folder)


def metadata(root):
    """Check all sources together so collisions and unresolved dependencies fail before packing."""
    kits, owners = {}, {}
    for folder in sorted(root.iterdir()):
        require(not folder.is_symlink(), f"Lien symbolique interdit dans les sources, {folder}")
        if not folder.is_dir() or folder.name.startswith("."):
            continue
        name = folder.name
        manifest, assets = folder / "package.json", folder / "assets"
        require(valid_name(name) and not manifest.is_symlink() and not assets.is_symlink(), f"Dossier invalide, {folder}")
        m = json.loads(manifest.read_text(encoding="utf-8"))
        require(isinstance(m, dict) and m.get("name") == name, f"Nom différent du dossier {name}")
        require(all(isinstance(m.get(k), str) and m[k].strip() for k in ("author", "description", "version")),
                f"Métadonnées incomplètes pour {name}")
        require(re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", m["version"]), f"Version x.y.z requise pour {name}")
        deps = m.get("dependencies")
        require(isinstance(deps, list) and all(valid_name(d) for d in deps) and len(set(deps)) == len(deps),
                f"Dépendances incorrectes pour {name}")
        files = []
        for path in sorted(assets.rglob("*")):
            require(not path.is_symlink(), f"Lien symbolique interdit, {path}")
            if path.is_dir():
                continue
            relative = path.relative_to(assets).as_posix()
            require(path.is_file() and relative.startswith("kits/") and len(relative.split("/")) >= 3
                    and not any(c in relative for c in ("\\", ":", "\n", "\r")), f"Chemin de kit invalide, {path}")
            require(relative.casefold() not in owners, f"Chemin en double, {relative}")
            owners[relative.casefold()] = name
            files.append(relative)
        require(files, f"Aucune ressource dans {assets}/kits")
        kits[name] = m, files
    require(kits, "Aucun paquet")
    done = set()

    def visit(name, chain):
        if name in done:
            return
        require(name in kits, f"Dépendance absente, {name}")
        require(name not in chain, "Cycle de dépendances, " + " → ".join(chain + [name]))
        for dep in kits[name][0]["dependencies"]:
            visit(dep, chain + [name])
        done.add(name)

    for name in kits:
        visit(name, [])
    return kits


def verify(root, directory):
    kits = metadata(root)
    index = json.loads((directory / "index.json").read_text(encoding="utf-8"))
    require(index.get("format") == "agr.repository" and index.get("version") == 1, "Format d’index inconnu")
    entries = index["packages"]
    require(sorted(r["name"] for r in entries) == sorted(kits), "Entrée manquante, en double ou sans sources")
    require(set(p.name for p in directory.glob("*.agrpkg")) == {r["file"] for r in entries}, "Archives inattendues")
    for row in entries:
        name = row["name"]
        meta, files = kits[name]
        filename = f'{name}-{meta["version"]}.agrpkg'
        require(row["file"] == filename and not (directory / filename).is_symlink(), f"Fichier inattendu pour {name}")
        data = (directory / filename).read_bytes()
        require(row["size"] == len(data) and row["sha256"] == hashlib.sha256(data).hexdigest(),
                f"Taille ou SHA-256 incorrect pour {name}")
        offset = 12 + int.from_bytes(data[8:12], "little")
        require(data[:8] == b"AGRPKG01" and 12 < offset <= len(data), f"Archive invalide, {name}")
        manifest = json.loads(data[12:offset])
        require(manifest["format"] == "agr.package" and manifest["version"] == 1, f"Manifeste invalide, {name}")
        for key in ("name", "version", "author", "description", "dependencies"):
            require(row[key] == meta[key] == manifest["packageVersion" if key == "version" else key],
                    f"Désaccord sur {key} dans {name}")
        require(sorted(f["path"] for f in manifest["files"]) == sorted(files), f"Liste de fichiers incorrecte, {name}")
        for f in manifest["files"]:
            source = (root / name / "assets" / f["path"]).read_bytes()
            end = offset + len(source)
            require(f["size"] == len(source) and data[offset:end] == source, f"Source modifiée, {name}/{f['path']}")
            offset = end
        require(offset == len(data), f"Données en trop, {name}")
    return kits


def build(root, directory, editor, title):
    kits = metadata(root)
    require(not directory.exists(), "Choisir un nouveau dossier de sortie")
    directory.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=directory.parent) as tmp:
        stage, project = Path(tmp) / "output", Path(tmp) / "Kit"
        stage.mkdir()

        def run(*args):
            subprocess.run([editor, *args], check=True)

        run("--create-project", project, "--template", "empty2d")
        for name, (m, files) in kits.items():
            dest = project / "assets/kits"
            shutil.copytree(root / name / "assets/kits", dest)
            run("--project", project, "--create-package", name, "--version", m["version"],
                "--author", m["author"], "--description", m["description"], "--depends", ",".join(m["dependencies"]),
                "--include", "kits", "--output", stage / f'{name}-{m["version"]}.agrpkg')
            shutil.rmtree(dest)  # Only the temporary project's copy.
        run("--package-index", stage, "--name", title)
        verify(root, stage)
        stage.rename(directory)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path("packages"))
    commands = parser.add_subparsers(dest="action", required=True)
    starter = commands.add_parser("init")
    starter.add_argument("name")
    starter.add_argument("--author", required=True)
    starter.add_argument("--description", required=True)
    check = commands.add_parser("check")
    check.add_argument("--index", type=Path, help="Dossier contenant index.json et les archives")
    pack = commands.add_parser("build")
    pack.add_argument("output", type=Path)
    pack.add_argument("--editor", default="agr_editor")
    pack.add_argument("--title", default="Kits AGR")
    args = parser.parse_args()
    try:
        if args.action == "init":
            init(args.root, args.name, args.author, args.description)
        elif args.action == "check":
            kits = verify(args.root, args.index) if args.index else metadata(args.root)
            print(f"{len(kits)} paquets vérifiés")
        else:
            build(args.root, args.output, args.editor, args.title)
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as err:
        parser.exit(1, f"Échec du contrôle AGR — {err}\n")


if __name__ == "__main__":
    main()
