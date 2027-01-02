"""Run from the root with python3 tests/test_community.py, optionally with AGR_EDITOR set."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import agr_package as kit


class Collection(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "packages"

    def new(self, name):
        kit.init(self.root, name, "Test", "Test")
        return self.root / name

    def depends(self, name, deps):
        p = self.root / name / "package.json"
        m = json.loads(p.read_text())
        m["dependencies"] = deps
        p.write_text(json.dumps(m))

    def test_collection(self):
        names = kit.verify(ROOT / "packages", ROOT / "editor/resources/packages")
        self.assertIn("tap-challenge", names)

    def test_names_and_existing_sources(self):
        for name in ("..", "../outside", "bad/name", "Bad name", ""):
            with self.assertRaises(ValueError):
                self.new(name)
        self.new("demo")
        with self.assertRaises(FileExistsError):
            self.new("demo")

    def test_dependencies(self):
        self.new("a")
        self.depends("a", ["b"])
        with self.assertRaisesRegex(ValueError, "absente"):
            kit.metadata(self.root)
        self.new("b")
        self.depends("b", ["a"])
        with self.assertRaisesRegex(ValueError, "Cycle"):
            kit.metadata(self.root)

    def test_duplicate_files_and_symlinks(self):
        a = self.new("alpha")
        b = self.new("beta")
        path = b / "assets/kits"
        (path / "beta").rename(path / "Alpha")
        with self.assertRaisesRegex(ValueError, "double"):
            kit.metadata(self.root)
        (path / "Alpha").rename(path / "beta")
        if os.name == "posix":
            (path / "link").symlink_to(a / "assets/kits/alpha/main.lua")
            with self.assertRaisesRegex(ValueError, "symbolique"):
                kit.metadata(self.root)

    @unittest.skipUnless(os.getenv("AGR_EDITOR"), "Set AGR_EDITOR for integration tests")
    def test_real_archives_and_install(self):
        editor = str(Path(os.environ["AGR_EDITOR"]).resolve())
        base = self.root.parent
        self.new("demo")
        out = base / "out"
        kit.build(self.root, out, editor, "Test")
        with self.assertRaises(ValueError):
            kit.build(self.root, out, editor, "Test")
        file = out / "demo-1.0.0.agrpkg"
        file.write_bytes(file.read_bytes()[:-1])
        with self.assertRaisesRegex(ValueError, "SHA-256"):
            kit.verify(self.root, out)
        game = base / "Project"
        subprocess.run([editor, "--create-project", game, "--template", "empty2d"], check=True)
        args = [editor, "--project", game, "--install-package", "tap-challenge",
                "--repository", (ROOT / "editor/resources/packages").as_uri()]
        subprocess.run(args, check=True)
        registry = json.loads((game / "assets/packages.json").read_text())
        self.assertEqual({m["name"] for m in registry["packages"]},
                         {"tap-challenge", "countdown", "local-scores", "combo-score"})
        for m in registry["packages"]:
            path = Path("assets/kits") / m["name"] / "main.lua"
            self.assertEqual((game / path).read_bytes(), (ROOT / "packages" / m["name"] / path).read_bytes())


if __name__ == "__main__":
    unittest.main()
