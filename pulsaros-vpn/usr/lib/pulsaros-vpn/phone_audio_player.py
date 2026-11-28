#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Play the phone's raw PCM stream through the PC's default output.

This runs outside WebKit so it does not depend on the browser autoplay policy,
and it deliberately does not select a device: PulseAudio/PipeWire uses whatever
the user has configured as the default sink.
"""

import argparse
import array
import os
import signal
import subprocess
import sys
import time
import urllib.error
import urllib.request

CHUNK_SIZE = 4096
RECONNECT_DELAY = 1.0

_running = True


def _stop(_signum, _frame):
    global _running
    _running = False


def play(url: str, rate: int, channels: int, gain: float) -> None:
    cmd = [
        "paplay",
        "--raw",
        "--format=s16le",
        f"--rate={rate}",
        f"--channels={channels}",
        "--latency-msec=80",
    ]
    request = urllib.request.Request(url, headers={"User-Agent": "PulsarPhoneAudio/1.0"})
    player = None
    stream = None
    try:
        while _running:
            try:
                if player is None or player.poll() is not None:
                    player = subprocess.Popen(cmd, stdin=subprocess.PIPE)
                if stream is None:
                    stream = urllib.request.urlopen(request, timeout=10)
                chunk = stream.read(CHUNK_SIZE)
                if not chunk:
                    stream.close()
                    stream = None
                    continue
                if gain != 1.0:
                    samples = array.array("h")
                    samples.frombytes(chunk)
                    scaled = array.array(
                        "h",
                        (max(-32768, min(32767, int(v * gain))) for v in samples),
                    )
                    chunk = scaled.tobytes()
                player.stdin.write(chunk)
                player.stdin.flush()
            except (BrokenPipeError, OSError, urllib.error.URLError) as e:
                print(f"phone audio retry: {e}", file=sys.stderr, flush=True)
                if stream is not None:
                    try:
                        stream.close()
                    except Exception:
                        pass
                    stream = None
                if player is not None:
                    try:
                        player.stdin.close()
                    except Exception:
                        pass
                    try:
                        player.terminate()
                    except Exception:
                        pass
                    player = None
                if _running:
                    time.sleep(RECONNECT_DELAY)
    finally:
        if stream is not None:
            try:
                stream.close()
            except Exception:
                pass
        if player is not None:
            try:
                player.stdin.close()
            except Exception:
                pass
            try:
                player.terminate()
                player.wait(timeout=2)
            except Exception:
                try:
                    player.kill()
                except Exception:
                    pass


def main() -> int:
    parser = argparse.ArgumentParser(description="Pulsar phone audio player")
    parser.add_argument("--url", required=True, help="Raw PCM stream URL")
    parser.add_argument("--rate", type=int, default=44100)
    parser.add_argument("--channels", type=int, default=2)
    parser.add_argument(
        "--gain",
        type=float,
        default=float(os.environ.get("PULSAR_PHONE_AUDIO_GAIN", "0.45")),
        help="Output gain (the phone capture is normally near full scale)",
    )
    args = parser.parse_args()

    signal.signal(signal.SIGTERM, _stop)
    signal.signal(signal.SIGINT, _stop)
    play(args.url, args.rate, args.channels, max(0.0, min(1.0, args.gain)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
