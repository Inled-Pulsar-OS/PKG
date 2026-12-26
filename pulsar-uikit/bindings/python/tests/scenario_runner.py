"""Runs one scenario of scenarios.py in this process (inside an isolated session): `python scenario_runner.py <name>`.

Exit code 0 and a final line "SCENARIO OK <name>" mean every check passed.
"""
import sys
import traceback
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import pulsar_uikit as ui  # noqa: E402
import scenarios  # noqa: E402


def main(name: str) -> int:
    failures: list = []

    def remember(exc: BaseException) -> None:
        failures.append(exc)
        traceback.print_exception(type(exc), exc, exc.__traceback__)

    ui.set_exception_handler(remember)
    app = ui.App(f"pytest-{name}", f"org.pulsar.PytestUikit{name.title()}")
    try:
        check = getattr(scenarios, f"scenario_{name}")(app)

        def run_check() -> None:
            try:
                check()
            except BaseException as exc:  # noqa: BLE001 (assertion failures must end the loop)
                remember(exc)
            app.quit(1 if failures else 0)

        app.after(0.5, run_check)
        code = app.run()
        after = getattr(check, "after_run", None)
        if after:
            after()
    except BaseException as exc:  # noqa: BLE001
        remember(exc)
        code = 1
    finally:
        app.close()
    if failures or code:
        print(f"SCENARIO FAILED {name}: {len(failures)} error(s), exit code {code}")
        return 1
    print(f"SCENARIO OK {name}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1]))
