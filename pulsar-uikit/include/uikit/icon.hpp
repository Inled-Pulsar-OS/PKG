#pragma once

#include <cstdint>

namespace uikit {

/// Built-in icons: Ionicons (MIT) glyphs as vector outlines (see tools/gen_ionicons.py), rasterised per size and tinted by the caller.
/// The enumerator names are the stable API; the artwork behind them can change without recompiling applications.
/// Drawing style of a built-in icon: Outline is the default; Filled is the solid variant meant for the selected or
/// active state (a selected sidebar row, an active tab). Icons without a filled drawing stay outlined.
enum class IconStyle : std::uint8_t { Outline, Filled };

enum class Icon : std::uint16_t {
    None,
    Checkmark, Xmark, Plus, Minus, Ellipsis,
    ChevronLeft, ChevronRight, ChevronUp, ChevronDown, ChevronUpDown,
    ArrowLeft, ArrowRight, ArrowUp, ArrowDown,
    Magnifier, Gear, Sidebar, Info, Bell, Person, PersonCircle, Wifi, Bluetooth, Globe,
    Moon, Sun, Lock, Paintbrush, Display, Battery, Speaker, Heart, Star, Folder, Document,
    Trash, Share, House, Clock, Hand, Keyboard, Photo, Square, Circle, Grid, List, Bolt,
    Cloud, Envelope, Calendar, Pencil, HeartFill, Import, ZoomIn, ZoomOut,
    Play, Pause, SkipBack, SkipForward, Backward, Forward, Expand, Contract, SpeakerSlash, Film, Repeat,
    ArrowDownCircle, MusicNote, HardDrive, Eject, Columns, Tag, DocOnDoc, FolderPlus, ArrowUpRight, Terminal,
    Mouse, Accessibility, Network, Windows, Hourglass, Shield, Printer, Sparkles, Captions, Library,
    Shuffle, RepeatOne, Album, UsbDrive,
    Multiply, Divide, Equal, PlusMinus, DeleteLeft, Function,
    // Sidebar / settings variants: the filled Ionicons are used for the selected or active state.
    GearFill, BellBadgeFill, SpeakerWave3Fill, AppearanceHalf, Dock, SunFill, HandFill, KeyboardFill, MouseFill,
    PrinterFill, People, ClockFill, GridFill, Power, PersonCircleFill,
    // Added after 0.4 (appended, so the values of the enumerators above never change).
    Gallery,
};

}  // namespace uikit
