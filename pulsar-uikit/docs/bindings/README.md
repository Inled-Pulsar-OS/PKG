# uikit from other languages

uikit is written in C++20, but you do not have to be. Everything an application needs day to day (windows, stacks,
labels, buttons, toggles, sliders, text fields, forms, sidebars, menus, themes, jelly, dialogs, translations) is also
available through a small **stable C API**, and from there from **Python** and **Rust**.

| Language | Package | What it is | Page |
|---|---|---|---|
| C | `pulsar-uikit` (header `uikit/uikit_c.h`, `libuikit_c.so.1`, `uikit-c.pc`, CMake package `uikit-c`) | The foundation. Plain C99. | [C](c.md) |
| Python | `pulsar_uikit` (`bindings/python`) | Pure Python over `ctypes`: nothing is compiled on your machine. | [Python](python.md) |
| Rust | `pulsar-uikit-sys` + `pulsar-uikit` (`bindings/rust`) | Raw FFI crate and a safe, idiomatic crate. | [Rust](rust.md) |

Other pages: [ABI and versioning policy](abi-policy.md), [what each language covers](coverage.md),
[how to add a binding for another language](adding-a-binding.md).

## Which one should I use?

* Writing a **new app in C++**: use the C++ API ([the main guide](../README.md)). It is the complete one.
* Writing a **script, a tool or a quick prototype**: Python. `pip`-free, no compiler, about the same lines as the C++.
* Writing an **app in Rust**: `pulsar-uikit`. UI types are `!Send`; callbacks are `'static` closures.
* Writing a binding for **another language**: bind `uikit_c.h`, see [adding a binding](adding-a-binding.md).

## One design, four languages

All bindings share the same rules, because they sit on the same C layer:

1. **One thread.** uikit is single-threaded: create the `App`, build and change the UI on that thread, and use
   `post()` to hand work back from any other thread. The Rust types are `!Send`; the Python and C layers report
   `WRONG_THREAD` instead of crashing.
2. **Handles, not copies.** A widget object in your language is a reference to a widget that lives in the window.
   Dropping or garbage-collecting your reference never removes the widget from the window.
3. **Callbacks belong to the widget.** The closure you give a button lives as long as the button and is released
   with it (or when you replace it, or when the `App` ends). Nothing leaks, nothing is called after it was released.
4. **Setting is silent, typing is not.** `set_text`, `set_on`, `value = ...` never run the change callback; only
   user input does. State objects ([`State`](c.md#state)) let several widgets follow one value.
5. **Errors are values.** A failing call gives a status code and a message from the library (`uikit_last_error()`),
   mapped to exceptions in Python and `Result` in Rust. A missing display is a clean `NoDisplay` error, not an abort.

## Running the examples

The code in these pages is real: [`check.sh`](check.sh) compiles and runs every example in a private Xvfb + D-Bus
session (it never opens anything on your desktop) and keeps a screenshot of each one.

```sh
docs/bindings/check.sh              # needs an installed pulsar-uikit, Xvfb, dbus-run-session
```

The bindings' own test suites run through `ctest` (`uikit_python_bindings`, `uikit_rust_bindings`,
`uikit_c_*`, `uikit_bindings_in_sync`).

## Licence

The bindings are part of pulsar-uikit and are licensed GPL-3.0-or-later like the rest of the toolkit
(`LICENSE.txt`, `NOTICE`). The Python and Rust packages declare `GPL-3.0-or-later`. A program that links libuikit
through any of these bindings is a combined work with a GPL-3 library; the usual GPL terms apply.
