"""pytest setup: make `pulsar_uikit` and the examples importable, and run UI scenarios in a private session."""
import os
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

os.environ["UIKIT_LANGUAGE"] = "en"  # tests compare English source strings

HERE = Path(__file__).resolve().parent
PACKAGE_ROOT = HERE.parent  # bindings/python
sys.path.insert(0, str(PACKAGE_ROOT))
sys.path.insert(0, str(PACKAGE_ROOT / "examples"))

# tests/isolated-session.sh lives at the toolkit root: <root>/bindings/python/tests -> <root>/tests
SESSION = PACKAGE_ROOT.parent.parent / "tests" / "isolated-session.sh"


def run_scenario(name: str, timeout: int = 90) -> subprocess.CompletedProcess:
    """Runs tests/scenario_runner.py <name> inside an isolated Xvfb + dbus session (see tests/isolated-session.sh)."""
    if not SESSION.exists() or not shutil.which("Xvfb") or not shutil.which("dbus-run-session"):
        pytest.skip("needs Xvfb, dbus-run-session and tests/isolated-session.sh")
    env = dict(os.environ)
    env["PYTHONPATH"] = os.pathsep.join([str(PACKAGE_ROOT), str(PACKAGE_ROOT / "examples")])
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    env["PYTHONFAULTHANDLER"] = "1"
    return subprocess.run(
        [str(SESSION), sys.executable, str(HERE / "scenario_runner.py"), name],
        env=env, capture_output=True, text=True, timeout=timeout, cwd=str(PACKAGE_ROOT),
    )


@pytest.fixture
def scenario():
    return run_scenario
