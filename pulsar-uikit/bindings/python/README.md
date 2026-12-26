# pulsar_uikit (Python)

Python bindings for [pulsar-uikit](../../README.md). Pure Python over `ctypes`: nothing is compiled on your machine.
It needs the system library `libuikit_c.so.1` (package `pulsar-uikit`).

Documentation: [`../../docs/bindings/python.md`](../../docs/bindings/python.md).

```sh
python examples/hello.py                      # with libuikit_c installed
UIKIT_C_LIBRARY=/path/to/libuikit_c.so.1 python examples/hello.py
PYTHONPATH=. python -m pytest tests          # runs the UI tests inside a private Xvfb + D-Bus session
```
