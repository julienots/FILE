"""Exercise unmodified AGR templates in a browser and compare a two-boot save with Godot 4."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile


SAVE = """local Probe = {}
function Probe:onStart()
    local map = agr.find("Map")
    assert(map:tile(1,1)==2 and map:tile(2,2)==3 and map:tile(0,0)==-1)
    map:setTile(1,1,7)
    map:setTile(0,1,5)
    local clone = agr.clone(map)
    assert(clone:tile(1,1)==7)
    clone:setTile(1,1,0)
    assert(map:tile(1,1)==7 and clone:tile(1,1)==0)
    clone:destroy()
    map:setTiles({{0,1,2},{2,3,4}}, {[0]=8,[2]=-1})
    local w,h = map:tilemapSize()
    assert(w==3 and h==2 and map:tile(1,1)==8 and map:tile(3,1)==-1 and map:tile(3,2)==4)
    assert(not pcall(function() map:setTiles({{0,1},{2}}) end) and map:tile(1,1)==8)
    local state = agr.save.get("campaign", { visits=0, items={"potion","coin"}, cleared=false })
    assert(state.items[2]=="coin" and state.cleared==false)
    state.visits = state.visits+1
    agr.save.set("campaign", state)
    agr.save.set("temporary", false)
    assert(agr.save.has("temporary") and agr.save.get("temporary", true)==false)
    agr.save.remove("temporary")
    assert(not agr.save.has("temporary"))
    agr.save.flush()
    agr.file.write("user://proof.txt", tostring(state.visits))
end
return Probe
"""

GODOT_SAVE = """extends SceneTree
func _initialize():
    var state = {"visits":0,"items":["potion","coin"],"cleared":false}
    if FileAccess.file_exists("user://campaign.save"):
        var reader = FileAccess.open("user://campaign.save", FileAccess.READ)
        state = reader.get_var()
        reader.close()
    if state.items[1] != "coin" or state.cleared != false:
        quit(1)
        return
    state.visits += 1
    var writer = FileAccess.open("user://campaign.save", FileAccess.WRITE)
    writer.store_var(state)
    writer.close()
    print("VISITS=",state.visits)
    quit()
"""


def run(*args, **kwargs):
    return subprocess.run(args, check=True, timeout=120, **kwargs)


def test_godot(binary, base):
    data = base / "godot"
    data.mkdir()
    (data / "project.godot").write_text('config_version=5\n[application]\nconfig/name="SaveTest"\n')
    (data / "save.gd").write_text(GODOT_SAVE)
    run(binary, "--version")
    env = dict(os.environ, XDG_DATA_HOME=str(data), XDG_CONFIG_HOME=str(data), XDG_CACHE_HOME=str(data))
    for n in (1, 2):
        result = run(binary, "--headless", "--path", data, "--script", "res://save.gd",
                     env=env, stdout=subprocess.PIPE, text=True)
        assert f"VISITS={n}" in result.stdout.splitlines(), result.stdout
    print("Godot native: persistent counter 1 -> 2, nested array and boolean OK")


def test_scenes(editor, base):
    """Follow a cycle through scripts, without shipping drafts or invalid scenes."""
    project = base / "Levels"
    run(editor, "--create-project", project, "--template", "empty2d")
    scenes = project / "scenes"
    scene = json.loads((scenes / "main.agrscene").read_text())
    actor = scene["entities"][1]["components"]
    # Deliberately reuse entity IDs, as when duplicating a scene in the editor.
    for current, target in (("main", "one"), ("one", "two"), ("two", "main")):
        actor["Name"]["name"] = current
        actor["Script"] = {"script": f"assets://scripts/{current}.lua", "properties": "{}", "enabled": True}
        destination = f'"game://scenes/{target}.agrscene"'
        if current == "main":
            actor["Script"]["properties"] = json.dumps({"scenes": "game://scenes/one.agrscene;"})
            destination = 'self.scenes:match("[^;]+")'
        (scenes / f"{current}.agrscene").write_text(json.dumps(scene))
        (project / "assets/scripts" / f"{current}.lua").write_text(f"""
local Level = {{properties = {{scenes = ""}}}}
function Level:onStart()
    assert(agr.find("{current}"))
    assert(not agr.find("changed"))
    assert(not pcall(agr.loadScene, "game://scenes/" .. "absent.agrscene"))
    agr.file.write("user://active", "{current}")
end
function Level:onUpdate()
    if agr.input.keyPressed("Space") then
        agr.loadScene({destination})
        agr.find("{current}"):setName("changed")
    end
end
function Level:onDestroy()
    agr.save.set("exits", agr.save.get("exits", 0) + 1)
end
return Level
""")
    (scenes / "draft.agrscene").write_text("never include this")
    command = [editor, "--project", project, "--export", "web-zip", "--output"]
    archive = base / "Levels.zip"
    run(*command, archive)
    with zipfile.ZipFile(archive) as z:
        assert b"never include this" not in z.read("web/game.js")
        z.extractall(base / "unpacked/Levels")
    actor["TilemapCollider2D"] = {}
    (scenes / "two.agrscene").write_text(json.dumps(scene))
    (project / "private.agrscene").write_bytes((scenes / "main.agrscene").read_bytes())
    for path in ("game://scenes/two.agrscene", "game://scenes/../private.agrscene", "game://scenes/lost.agrscene"):
        (project / "assets/scripts/one.lua").write_text(f'agr.loadScene("{path}")')
        bad = base / "invalid-level.zip"
        assert subprocess.run([*command, bad], timeout=30).returncode != 0 and not bad.exists()


def test_game(editor, base, template, name):
    project = base / name
    run(editor, "--create-project", project, "--template", template, "--name", name)
    if template == "empty2d":
        path = project / "scenes/main.agrscene"
        scene = json.loads(path.read_text())
        scene["entities"][1]["components"]["Script"] = {
            "script":"assets://scripts/check.lua", "properties":"{}", "enabled":True, "connections":""}
        scene["entities"].append({
            "id":"4000000000000001", "parent":None, "components":{
                "Name":{"name":"Map"}, "State":{"active":True},
                "Transform":scene["entities"][1]["components"]["Transform"],
                "Tilemap":{"width":2,"height":2,"dataWidth":2,"tiles":{"rle":[2,3,3,1]},
                           "tileset":"assets://games/topdown_tiles.agrsheet","cellSize":[1,1],
                           "color":[1,1,1,1],"sortingLayer":0,"orderInLayer":0}
            }})
        path.write_text(json.dumps(scene))
        (project / "assets/scripts/check.lua").write_text(SAVE)
        run(editor, "--project", project, "--export", "desktop", "--output", base / "linux")
        user = base / "user"
        user.mkdir()
        for n in (1, 2):
            run(base / "linux" / name / name, "--user", user, "--opengl", "--frames", "12",
                stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
            assert float((user / "proof.txt").read_text()) == n
        print("AGR Linux: tile edits, clone, resize, persistent counter 1 -> 2, nested array and boolean OK")
    archive = base / (name + ".zip")
    command = [editor, "--project", project, "--export", "web-zip", "--output", archive]
    run(*command)
    saved = archive.read_bytes()
    assert subprocess.run(command, timeout=30).returncode != 0 and archive.read_bytes() == saved
    with zipfile.ZipFile(archive) as z:
        assert z.testzip() is None
        assert {"web/index.html","web/game.js","web/fengari-web.js","web/FENGARI-LICENSE.txt",
                "web/player.js","web/ui.js"}.issubset(z.namelist())
        assert not any("project.agrproject" in p or "keystore" in p for p in z.namelist())
        z.extractall(base / "unpacked" / name)
    if template == "empty2d":
        (project / "assets/scripts/check.lua").write_text('return require("assets://../private.lua")')
        (project / "private.lua").write_text('return {}')
        assert subprocess.run([*command[:-1], base / "bad.zip"], timeout=30).returncode != 0
        assert not (base / "bad.zip").exists()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("--godot", help="optional Godot 4 executable, e.g. godot")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        if args.godot:
            test_godot(args.godot, root)
        test_scenes(args.editor.resolve(), root)
        for template, name in (("empty2d", "Probe"), ("cards", "Cards"), ("idle", "Idle"),
                               ("farm", "Farm"), ("tycoon", "Tycoon"), ("towerdefense", "Towers")):
            test_game(args.editor.resolve(), root, template, name)
        run("node", Path(__file__).with_suffix(".cjs"), root / "unpacked")
