#!/usr/bin/env python3
"""Run existing A/B socket suites on separate temporary servers/databases."""
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]


def run_suite(script):
    with tempfile.TemporaryDirectory(prefix="it4062-integration-") as directory:
        database = str(Path(directory) / "test.db")
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        with open(Path(directory) / "server.log", "w+") as log:
            server = subprocess.Popen([str(ROOT / "bin/server"), str(port), database],
                                      stdout=log, stderr=log)
            try:
                for _ in range(100):
                    try:
                        with socket.create_connection(("127.0.0.1", port), timeout=0.1):
                            break
                    except OSError:
                        if server.poll() is not None:
                            raise RuntimeError("Server failed to start")
                        time.sleep(0.02)
                else:
                    raise RuntimeError("Server startup timeout")
                print(f"\n=== {script} ===", flush=True)
                result = subprocess.run([sys.executable, str(ROOT / "tests" / script), str(port), database],
                                        cwd=ROOT, timeout=60)
                if result.returncode:
                    log.seek(0)
                    print(log.read(), file=sys.stderr)
                return result.returncode
            finally:
                if server.poll() is None:
                    server.terminate()
                server.wait(timeout=5)


if __name__ == "__main__":
    results = [run_suite(script) for script in ("smoke_test.py", "test_b.py")]
    sys.exit(any(results))
