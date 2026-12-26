"""UI tests: every scenario runs in its own process inside a private Xvfb + D-Bus session (fake HOME)."""
import pytest

SCENARIOS = ["hello", "counter", "form", "list", "callbacks", "threads", "app", "lifecycle"]


@pytest.mark.parametrize("name", SCENARIOS)
def test_scenario(name, scenario):
    result = scenario(name)
    noise = ("dbus-daemon", "xdg-desktop-portal", "atk-bridge", "AT-SPI", "RealtimeKit", "Non-compatible display")
    output = "\n".join(line for line in (result.stdout + result.stderr).splitlines() if line.strip() and not any(n in line for n in noise))
    assert result.returncode == 0 and f"SCENARIO OK {name}" in result.stdout, output
