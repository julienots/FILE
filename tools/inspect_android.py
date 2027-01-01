"""Start a debuggable AGR game and forward its inspector over USB."""
import argparse
import re
import secrets
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", help="Android application ID")
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--serial", help="serial shown by adb devices")
    parser.add_argument("--stop", action="store_true", help="close the inspector tunnel")
    args = parser.parse_args()
    if not re.fullmatch(r"[a-zA-Z][a-zA-Z0-9_]*(\.[a-zA-Z][a-zA-Z0-9_]*)+", args.package):
        parser.error("invalid Android application ID")
    adb = [args.adb] + (["-s", args.serial] if args.serial else [])
    endpoint = "tcp:47683"

    def run(*cmd, **kwargs):
        return subprocess.run(adb + list(cmd), check=True, text=True, **kwargs)

    if args.stop:
        run("forward", "--remove", endpoint)
        return
    package = args.package
    run("shell", "run-as", package, "id")
    run("forward", "--no-rebind", endpoint, endpoint)
    try:
        # A non-exported, one-use token. Never expose it via an activity intent.
        run("shell", "am", "force-stop", package)
        code = secrets.token_hex(16)
        run("shell", f"run-as {package} sh -c 'mkdir -p files && cat > files/agr.inspect'", input=code + "\n")
        run("shell", "am", "start", "-W", "-n", package + "/.AgrActivity")
    except (subprocess.CalledProcessError, KeyboardInterrupt):
        run("forward", "--remove", endpoint)
        raise
    print("AGR inspector session code", code)


if __name__ == "__main__":
    main()
