#!/usr/bin/env python3
"""The smallest PulsarUI app: a glass window, a form and live controls."""

from pulsarui import App, Button, HStack, Label, Row, Section, Slider, Spacer, Toggle, VStack

state = {"wifi": True, "volume": 0.6, "greeting": "Hello, Pulsar."}

app = App("PulsarUI", width=680, height=460)


def view():
    return VStack(
        [
            Label("PulsarUI", font="largeTitle"),
            Label(state["greeting"], color="secondary"),
            Section(
                "Settings",
                [
                    Row("Wi-Fi", Toggle(state["wifi"], id="wifi"), "Connected to Pulsar-5G"),
                    Row("Volume", Slider(state["volume"], id="volume")),
                ],
            ),
            HStack([Spacer(), Button("Quit", id="quit")]),
        ],
        spacing=16,
        padding=(28, 32),
    )


@app.on("wifi")
def _wifi(value):
    state["wifi"] = bool(value)
    state["greeting"] = "Wi-Fi on" if state["wifi"] else "Wi-Fi off"


@app.on("volume")
def _volume(value):
    state["volume"] = float(value)


@app.on("quit")
def _quit(_value):
    app.close()


if __name__ == "__main__":
    raise SystemExit(app.run(view))
