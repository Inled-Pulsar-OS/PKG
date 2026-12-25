# Media

Program: [`examples/media_player.cpp`](examples/media_player.cpp) (video file as the first argument; click to pause).

Link `uikit::media` for the FFmpeg-based player:

```cmake
target_link_libraries(myplayer PRIVATE uikit::uikit uikit::media)
```

```cpp
#include <uikit/media_player.hpp>   // MediaPlayer
#include <uikit/audio.hpp>          // AudioOutput
#include <uikit/video.hpp>          // VideoTexture, VideoColor (also pulled in by uikit.hpp)
```

The header only forward-declares FFmpeg types, so applications do not need FFmpeg headers unless they use FFmpeg
themselves.

## `MediaPlayer`

Demuxing, video decoding and audio decoding each run on their own thread; the UI thread asks every frame for "the
frame to show now". Audio is the master clock (wall clock for silent files). Hardware decoding (VA-API zero-copy
through dma-buf, CUDA, Vulkan, VDPAU) is used when available; `UIKIT_HWDEC=auto|none|vaapi|cuda|vulkan|vdpau`
overrides it.

| Call | Meaning |
|---|---|
| `open(path, error)` → `bool` | opens a file and starts buffering (paused); `error` gets a readable message |
| `close()`, `isOpen()` | |
| `play()`, `pause()`, `isPlaying()` | |
| `seek(seconds)` | accurate seek; `isSeeking()` is true until the first new frame arrived |
| `position()`, `duration()`, `ended()` | seconds |
| `setVolume(0..1)` | |
| `hasVideo()`, `hasAudio()`, `width()`, `height()`, `aspect()`, `frameRate()`, `title()`, `codecDescription()`, `decoderDescription()`, `droppedFrames()` | stream info |
| `takeFrame(Frame&)` | the frame due at the current clock, if it differs from the last one returned |
| `Frame::uploadTo(VideoTexture&)` | uploads or, for dma-buf frames, imports zero-copy; UI thread |
| `setHardwareDecoding(bool)`, `disableZeroCopy()` | choose the decode path |

Drawing pattern (from the example): in `draw()`, `takeFrame` → `uploadTo` into a `VideoTexture` → keep the `Frame`
alive while it is displayed → `painter.drawVideo(rect, texture)` → `requestAnimationFrame()` while playing or
seeking. If `uploadTo` returns `false`, call `disableZeroCopy()` so later frames come through system memory.

## `VideoTexture` and `Painter::drawVideo`

`VideoTexture::create()` makes a GPU texture; `uploadI420`, `uploadNV12`, and `importDmaBuf` fill it, and
`Painter::drawVideo(rect, texture, radii, opacity)` draws it with YUV→RGB conversion in the shader (`VideoColor{matrix, fullRange}`
selects the YUV matrix and range). UI thread only. Use this directly if you decode video yourself.

## `AudioOutput`

`AudioOutput(sampleRate = 48000, channels = 2)` streams interleaved float PCM to the default playback device:
`write(span<const float>)` (thread-safe), `queuedSeconds()`, `pause()/resume()`, `clear()`, `setVolume()`.
`isOpen()` is false when no device could be opened.

## Testing without sound

When you run media programs in a test session, set `SDL_AUDIODRIVER=dummy` so nothing reaches the real sound
device; `examples/check.sh` does.
