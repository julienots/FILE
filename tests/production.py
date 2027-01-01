"""End-to-end tests for AGR production tools. Run with agr_editor and agr_player as arguments."""
import argparse
import contextlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import time

from remote_session import test_inspector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from matchmaker import Lobby, server

PLAYER = """local Player={properties={speed=1}}
function Player:onUpdate(dt)
    local axis=agr.input.axis("horizontal")
    self.entity:translate(axis*self.speed*dt,0,0)
    if agr.input.mouseDown(0) then self.entity:translate(0,dt,0) end
end
return Player
"""


def component(filename, **props):
    return dict(script="assets://scripts/" + filename, properties=json.dumps(props), enabled=True, connections="")


def create_project(editor, project):
    subprocess.run([editor, "--create-project", project, "--template", "empty2d",
                    "--name", "WebPlayer"], check=True)
    (project / "assets/scripts").mkdir(exist_ok=True)
    (project / "assets/scripts/player.lua").write_text(PLAYER)
    path = project / "scenes/main.agrscene"
    scene = json.loads(path.read_text())
    scene["entities"][1]["components"]["Script"] = component("player.lua", speed=3)
    path.write_text(json.dumps(scene))
    (project / "game.json").write_text(json.dumps(dict(name="WebDemo", version=1,
        startupScene="scenes/main.agrscene", splashSeconds=0, serverTickRate=60, targetFps=60)))


def test_lobby():
    now = [0]
    lobby = Lobby(lambda: now[0], capacity=3)

    def enroll(queue):
        status, response = lobby.request("POST", "/tickets", "127.0.0.1", {"queue":queue})
        assert status == 201
        return "/tickets/" + response["ticket"]

    def get(key):
        return lobby.request("GET", key, "127.0.0.1")[1]["status"]

    a, b = enroll("first"), enroll("second")
    assert get(a) == get(b) == "waiting"
    assert lobby.request("GET", a, "127.0.0.2")[0] == 404
    c = enroll("second")
    assert get(b) == "host" and get(c) == "starting"
    assert lobby.request("POST", b, "127.0.0.1", {"port":65536})[0] == 400
    assert lobby.request("POST", "/tickets", "127.0.0.1", {"queue":"first"})[0] == 503
    lobby.request("DELETE", c, "127.0.0.1")
    assert get(b) == "cancelled"
    now[0] = 21
    assert lobby.request("GET", a, "127.0.0.1")[0] == 404
    assert not lobby.tickets


@contextlib.contextmanager
def local_player(player, game, user):
    user.mkdir()
    with (user / "log.txt").open("w") as log:
        proc = subprocess.Popen([player, "--game", game, "--user", user, "--server", "--frames", "720"],
                                stdout=log, stderr=subprocess.STDOUT)
        try:
            yield
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=10)


def test_match(player, project, dest):
    with server(port=0) as httpd:
        task = threading.Thread(target=httpd.serve_forever, daemon=True)
        task.start()
        try:
            game = dest / "match"
            shutil.copytree(project, game)
            source = (ROOT / "examples/agr_matchmaker.lua").read_text()
            source = source.replace('agr.log("AGR match connected", agr.net.role())',
                                    'agr.file.write("user://matched.txt", agr.net.role())')
            (game / "assets/scripts/player.lua").write_text(source)
            path = game / "scenes/main.agrscene"
            scene = json.loads(path.read_text())
            scene["entities"][1]["components"]["Script"] = component(
                "player.lua", url="http://127.0.0.1:" + str(httpd.server_port))
            path.write_text(json.dumps(scene))
            users = [dest / "user1", dest / "user2"]
            with local_player(player,game,users[0]), local_player(player,game,users[1]):
                for _ in range(100):
                    if all((d / "matched.txt").is_file() for d in users):
                        break
                    time.sleep(.1)
                else:
                    raise RuntimeError([ (d / "log.txt").read_text()[-1400:] for d in users ])
                assert { (d / "matched.txt").read_text() for d in users } == {"client","host"}
            print("Two players joined the same match")
        finally:
            httpd.shutdown()
            task.join()


def test_sequence(player, project, dest):
    game = dest / "cinematic"
    shutil.copytree(project, game)
    shutil.copy(ROOT / "editor/resources/agr_sequence.lua", game / "assets/scripts/player.lua")
    (game / "assets/audio").mkdir(exist_ok=True)
    shutil.copy(ROOT / "editor/resources/templates/assets/audio/click.wav", game / "assets/audio")
    (game / "assets/cinematics").mkdir()
    tracks = [dict(kind="audio", start=.05, duration=.1, volume=.5, asset="assets://audio/click.wav"),
              dict(kind="move", start=.05, duration=.65, target="AGR Mark", to=[4,0,0], **{"from":[0,0,0]})]
    (game / "assets/cinematics/intro.json").write_text(json.dumps(dict(format="agr.sequence.1", tracks=tracks)))
    (game / "assets/scripts/probe.lua").write_text("""
local Probe={}
function Probe:onUpdate(dt)
    local x=agr.find("AGR Mark"):position()
    if x>0 and x<4 then self.seen=true end
    if self.seen and x==4 then agr.file.write("user://moved.txt", "done") end
end
return Probe
""")
    path = game / "scenes/main.agrscene"
    scene = json.loads(path.read_text())
    scene["entities"][0]["components"]["Script"] = component("probe.lua")
    scene["entities"][1]["components"]["Script"] = component("player.lua")
    path.write_text(json.dumps(scene))
    user = dest / "seq_user"
    user.mkdir()
    proc = subprocess.run([player, "--game", game, "--user", user, "--opengl", "--frames", "90"],
                          timeout=100, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if proc.returncode or not (user / "moved.txt").exists() or "stack traceback" in proc.stdout or "WARN  [Script]" in proc.stdout:
        raise RuntimeError(proc.stdout[-2000:])
    print("Cinematic ran with audio and interpolated positions")


def test_lightmap(editor, dest):
    from PIL import Image
    model = dest / "shadow.obj"
    model.write_text("""o shadow
v 0 0 0
v 2 0 0
v 2 2 0
v 0 2 0
v 1 0 1
v 2 0 1
v 2 2 1
v 1 2 1
vt 0 0
vt 0.5 0
vt 0.5 1
vt 0 1
vt 0.5 0
vt 1 0
vt 1 1
vt 0.5 1
vn 0 0 1
f 1/1/1 2/2/1 3/3/1
f 1/1/1 3/3/1 4/4/1
f 5/5/1 6/6/1 7/7/1
f 5/5/1 7/7/1 8/8/1
""")
    atlas = dest / "shadow.png"
    cmd = [editor, "--bake-lightmap", model, "--resolution", "32", "--sun", "0,0,1", "--output"]
    subprocess.run(cmd + [atlas], check=True)
    with Image.open(atlas) as image:
        assert image.size == (32,32)
        row = [image.getpixel((x, 12))[0] for x in (4,12,24)]
        assert row[0] > 240 and 55 < row[1] < 105 and row[2] > 240, row
    assert subprocess.run(cmd + [atlas]).returncode != 0
    model.write_text(model.read_text() + "f 1/1/1 2/2/1 3/3/1\n")
    assert subprocess.run(cmd + [dest / "invalid.png"]).returncode != 0
    assert not (dest / "invalid.png").exists()
    print("Lightmap shadow samples, overlapping UVs and no overwrite OK", row)


def test_exports(editor, player, project, dest, browser):
    web = dest / "web"
    cmd = [editor, "--project", project, "--export", "web", "--output"]
    subprocess.run(cmd + [web], check=True)
    for file in ("index.html", "player.js", "game.js", "fengari-web.js", "FENGARI-LICENSE.txt"):
        assert (web / file).stat().st_size > 100
    assert "agr.input.axis" in (web / "game.js").read_text()
    if browser:
        subprocess.run(["node", ROOT / "tests/web_player.cjs", web], check=True, timeout=100)
    assert subprocess.run(cmd + [web]).returncode != 0
    invalid = dest / "invalid"
    shutil.copytree(project, invalid)
    path = invalid / "scenes/main.agrscene"
    scene = json.loads(path.read_text())
    scene["entities"][0]["components"]["RigidBody2D"] = {}
    path.write_text(json.dumps(scene))
    assert subprocess.run([editor, "--project", invalid, "--export", "web",
                           "--output", dest / "unused"]).returncode != 0
    assert not (dest / "unused").exists()
    desktop = dest / "desktop"
    subprocess.run([editor, "--project", project, "--export", "desktop", "--output", desktop], check=True)
    game, = desktop.rglob("game.json")
    test_inspector(player, game.parent)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("player", type=Path)
    parser.add_argument("--browser", action="store_true", help="also verify input and pixels in Chromium")
    args = parser.parse_args()
    editor, player = args.editor.resolve(), args.player.resolve()
    with tempfile.TemporaryDirectory() as work:
        dest = Path(work)
        project = dest / "game"
        test_lobby()
        test_lightmap(editor, dest)
        create_project(editor, project)
        test_exports(editor, player, project, dest, args.browser)
        test_match(player, project, dest)
        test_sequence(player, project, dest)


if __name__ == "__main__":
    main()
