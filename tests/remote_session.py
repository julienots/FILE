"""Exercise the player inspector with a real Lua VM, via the same loopback port as adb forward."""
import argparse
import json
import secrets
import socket
import subprocess
import tempfile
import time


def test_inspector(player, project):
    code = secrets.token_hex(16)
    with tempfile.TemporaryDirectory() as work:
        proc = subprocess.Popen([player, "--game", project, "--user", work, "--server",
                                 "--inspect", code, "--frames", "600"])
        try:
            for _ in range(150):
                try:
                    sock = socket.create_connection(("127.0.0.1", 47683), timeout=5)
                    break
                except ConnectionRefusedError:
                    if proc.poll() is not None:
                        raise RuntimeError("Player exited")
                    time.sleep(.025)
            else:
                raise TimeoutError("Inspector unavailable")
            with sock, sock.makefile("rb") as stream:
                def send(op, **fields):
                    sock.sendall((json.dumps(dict(op=op, **fields)) + "\n").encode())

                def read(kind):
                    for _ in range(25):
                        event = json.loads(stream.readline())
                        if event["type"] == kind:
                            return event
                    raise AssertionError(kind)
                send("hello", ticket=code)
                read("ready")
                send("profile", on=True)
                for _ in range(8):
                    frame = read("profile")
                    if frame["rows"] and frame["ms"] > 0:
                        break
                assert frame["rows"] and frame["ms"] > 0, frame
                send("breakpoint", uri="assets://scripts/player.lua", line=4)
                read("set")
                stop = read("break")
                assert stop["line"] == 4 and stop["stack"][0]["locals"], stop
                send("clear")
                send("step")
                read("running")
                next_stop = read("break")
                assert next_stop["line"] != 4
                send("continue")
                read("running")
                read("profile")
                send("pause")
                read("break")
            # Closing the debugger must release a suspended player.
            time.sleep(.3)
            assert proc.poll() is None
            with socket.create_connection(("127.0.0.1", 47683), timeout=4) as invalid:
                invalid.sendall(b'{"op":"hello","ticket":"wrong"}\n')
                assert invalid.recv(64) == b""
            print("Remote profiler, breakpoint with locals, step, resume, pause, disconnect and invalid ticket OK")
        finally:
            if proc.poll() is None:
                proc.terminate()
            proc.wait(timeout=10)


if __name__ == "__main__":
    args = argparse.ArgumentParser()
    args.add_argument("player")
    args.add_argument("game")
    options = args.parse_args()
    test_inspector(options.player, options.game)
