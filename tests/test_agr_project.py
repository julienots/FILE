"""Run with AGR_BIN set to the folder containing the compiled editor and player."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

COMMAND = Path(__file__).resolve().parents[1] / "agr"


@unittest.skipUnless(os.environ.get("AGR_BIN"), "AGR_BIN required")
class ProjectCommands(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name)
        self.env = dict(os.environ, AGR_BIN=str(Path(os.environ["AGR_BIN"]).resolve()))
        self.cli("new", "Test")
        self.scene = self.root / "Test/scenes/main.agrscene"

    def cli(self, *args, success=True):
        result = subprocess.run([COMMAND, *args], env=self.env, cwd=self.root, text=True,
                                capture_output=True, timeout=160)
        self.assertEqual(result.returncode == 0, success, result.stderr)
        return result.stdout

    def test_edit(self):
        self.assertIn("AGR Mark", self.cli("info", "Test"))
        initial = self.scene.read_bytes()
        self.cli("new", "Test", success=False)
        command = ("set", "Test", "AGR Mark", "Transform", "position")
        for value in ("[1]", "[false,0,0]", "[NaN,0,0]", "{}"):
            self.cli(*command, value, success=False)
        self.assertEqual(self.scene.read_bytes(), initial)
        self.cli(*command, "[3,0,0]")
        entities = json.loads(self.scene.read_text())["entities"]
        logo = next(e["components"] for e in entities if "SpriteRenderer" in e["components"])
        self.assertEqual(logo["Transform"]["position"], [3, 0, 0])

    def test_web(self):
        self.cli("web", "Test", "game.html")
        content = (self.root / "game.html").read_text()
        self.assertIn("window.agrGame=JSON.parse(", content)
        self.assertIn("data:image/png;base64,", content)
        self.assertNotIn("<script src=", content)
        self.assertIn("FENGARI-LICENSE", content)
        self.cli("web", "Test", "game.html", success=False)
        self.assertEqual((self.root / "game.html").read_text(), content)

    @unittest.skipUnless(os.getenv("AGR_PREVIEW"), "Mesa EGL required")
    def test_preview(self):
        self.cli("preview", "Test", "before.png")
        self.cli("set", "Test", "AGR Mark", "Transform", "position", "[3,0,0]")
        self.cli("preview", "Test", "after.png")
        self.assertNotEqual((self.root / "before.png").read_bytes(),
                            (self.root / "after.png").read_bytes())


if __name__ == "__main__":
    unittest.main()
