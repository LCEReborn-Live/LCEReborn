"""Check two Windows clients racing to take items from one dedicated-server chest."""

import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time


def wait_for(path, pattern, process, timeout=75):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if path.exists() and (match := re.search(pattern, path.read_text(encoding="utf-8", errors="replace"))):
            return match
        if process.poll() is not None:
            raise RuntimeError(f"Process exited before {pattern}; see {path}")
        time.sleep(0.1)
    raise TimeoutError(f"Missing {pattern}; see {path}")


def main():
    root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=root / "build/pc")
    parser.add_argument("--content-dir", type=Path, required=True)
    parser.add_argument("--resource-dir", type=Path, default=root / "resources/pc")
    parser.add_argument("--packs-dir", type=Path, default=root / "packs")
    parser.add_argument("--port", type=int, default=25593)
    args = parser.parse_args()
    if os.name != "nt":
        parser.error("this runner requires Windows")

    work = Path(tempfile.mkdtemp(prefix="inventory-lan-", dir=args.build_dir.resolve().parent))
    print(f"Logs are in {work}", flush=True)
    saves = work / "saves"
    saves.mkdir()
    (saves / "server.properties").write_text(
        f"port={args.port}\nlan-visible=false\nallow-cheats=true\nlevel-seed=54\nview-distance=4\ndifficulty=peaceful\n",
        encoding="utf-8")
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 0
    server_log = work / "server.txt"
    with server_log.open("wb") as log:
        server = subprocess.Popen(
            [str(args.build_dir.resolve() / "LCERebornServer.exe"), "--content-dir", str(args.content_dir.resolve()),
             "--save-dir", str(saves), "--packs-dir", str(args.packs_dir.resolve()), "--log-dir", str(work / "logs")],
            stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT, text=True, cwd=work, startupinfo=startup)
        clients = []

        def command(line):
            server.stdin.write(line + "\n")
            server.stdin.flush()

        try:
            wait_for(server_log, "Ready for players", server)
            for i, name in enumerate(("InventoryAlpha", "InventoryBeta")):
                client_dir = work / name
                launch_log = (work / (name + ".txt")).open("wb")
                env = os.environ.copy()
                if i == 0:
                    env["LCE_INVENTORY_TEST_DEPOSITOR"] = "1"
                process = subprocess.Popen(
                    [sys.executable, str(root / "tools/tests/run_texture_pack_regression.py"),
                     "--build-dir", str(args.build_dir.resolve()), "--content-dir", str(args.content_dir.resolve()),
                     "--resource-dir", str(args.resource_dir.resolve()), "--packs-dir", str(args.packs_dir.resolve()),
                     "--output-dir", str(client_dir), "--username", name, "--poll",
                     "--check-header", str(root / "tools/tests/inventory_lan_runtime_check.hpp"),
                     "--check-function", "PollInventoryLan", "--completion-marker", "PASS: LAN shared chest",
                     "--game-arg=--join", f"--game-arg=127.0.0.1:{args.port}"],
                    stdout=launch_log, stderr=subprocess.STDOUT, startupinfo=startup, env=env)
                clients.append((name, client_dir, process, launch_log))

            for name, _, _, _ in clients:
                wait_for(server_log, f"UUID of player {name}", server)
            time.sleep(2)
            command("tp InventoryBeta InventoryAlpha")
            command("execute at InventoryAlpha run setblock ~1 ~ ~ chest")
            for name, _, _, _ in clients:
                command(f"clear {name}")
            command("give InventoryAlpha stick 64")
            for _, client_dir, process, _ in clients:
                wait_for(client_dir / "console.txt", "READY shared chest has 64 sticks", process, 25)
            for _, client_dir, _, _ in clients:
                (client_dir / "runtime" / "race-go").touch()
            client_counts = {}
            server_counts = {}
            for name, client_dir, process, _ in clients:
                match = wait_for(client_dir / "console.txt", r"PASS: LAN shared chest empty, client inventory has (\d+) sticks", process, 15)
                client_counts[name] = int(match[1])
                command(f"clear {name} stick -1 0")
                match = wait_for(server_log, rf"{name} has (\d+) items? that match the criteria", server, 8)
                server_counts[name] = int(match[1])
            if client_counts != server_counts or sorted(server_counts.values()) != [0, 64]:
                raise AssertionError(f"client={client_counts}, server={server_counts}")
            for _, client_dir, process, _ in clients:
                (client_dir / "runtime" / "race-finish").touch()
                if process.wait(timeout=15):
                    raise RuntimeError(f"Client failed, see {client_dir}")
            print(f"PASS: dedicated server and two clients agree on all 64 sticks: {server_counts}")
        finally:
            for _, client_dir, process, log_file in clients:
                if (client_dir / "runtime").exists():
                    (client_dir / "runtime" / "race-abort").touch()
                if process.poll() is None:
                    try:
                        process.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        process.terminate()
                log_file.close()
            if server.poll() is None:
                command("stop")
                try:
                    server.wait(timeout=15)
                except subprocess.TimeoutExpired:
                    server.terminate()


if __name__ == "__main__":
    main()
