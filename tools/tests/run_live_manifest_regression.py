"""Check real game startup with an isolated launcher Live-account manifest."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory(prefix="lce-live-manifest-") as temporary:
    session = Path(temporary)
    for digit in "12345":
        account = session / "accounts" / (digit * 32)
        account.mkdir(parents=True)
        (account / "auth.state").write_text("ready", encoding="ascii")
    env = dict(os.environ, LCE_PROFILE_ID="primary", LCE_LIVE_DIR=str(session))
    result = subprocess.run([
        sys.executable, str(root / "tools/tests/run_texture_pack_regression.py"),
        "--check-header", str(root / "tools/tests/live_manifest_runtime_check.hpp"),
        "--check-function", "RunLiveManifestRegression",
        "--completion-marker", "PASS: launcher manifest",
        "--game-arg=--profiles", "--game-arg=" + str(root / "tools/tests/live_manifest.json"),
        *sys.argv[1:],
    ], env=env)
sys.exit(result.returncode)
