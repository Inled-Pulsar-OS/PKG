# Examples

Every file is a complete program (one `main()`), compiled against the installed uikit and rendered in a private
headless compositor by [`check.sh`](check.sh). The component pages embed them; the guides link to them.

| Example | Shows |
|---|---|
| [hello](hello.cpp) | the smallest app |
| [label](label.cpp), [button](button.cpp), [toggle](toggle.cpp), [checkbox](checkbox.cpp), [slider](slider.cpp), [progress_bar](progress_bar.cpp), [text_field](text_field.cpp), [segmented_control](segmented_control.cpp) | controls |
| [menu](menu.cpp), [popover](popover.cpp) | menus, pickers, popovers |
| [scroll_view](scroll_view.cpp), [sidebar](sidebar.cpp), [split_view](split_view.cpp), [toolbar](toolbar.cpp), [form](form.cpp) | structure |
| [layout](layout.cpp), [flow_layout](flow_layout.cpp) | stacks, modifiers, a custom container |
| [windows](windows.cpp), [shortcuts](shortcuts.cpp) | windows, dialogs, file pickers, settings, key handling, drops |
| [theme](theme.cpp), [appearance_settings](appearance_settings.cpp) | theme, fonts, appearance and accent |
| [canvas](canvas.cpp), [custom_widget](custom_widget.cpp), [animation](animation.cpp), [icons](icons.cpp), [image](image.cpp) | drawing and custom widgets |
| [i18n](i18n.cpp) + [po/](po) | gettext translations |
| [media_player](media_player.cpp) | video playback (`uikit::media`) |

## Build and run all

```sh
docs/examples/check.sh [outdir]      # builds every example and writes <outdir>/<name>.png
```

Or by hand: `cmake -S docs/examples -B build && cmake --build build && ./build/example-hello`. The programs use
made-up `es.example.*` app ids and need no `data/` files (`uikit_app()` is shown in the [hello-app template](../../templates/hello-app)).

`screenshots/` holds the images used by the documentation (re-generate with `check.sh` and copy them over).
