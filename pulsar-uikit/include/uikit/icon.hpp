#pragma once

#include <cstdint>

namespace uikit {

/// Built-in icons: Lucide (ISC) glyphs as vector outlines (see tools/gen_lucide_icons.py), rasterised per size and tinted by the caller.
/// The enumerator names are the stable API; the artwork behind them can change without recompiling applications.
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
    // Sidebar / settings variants (Lucide has no filled set: most of these draw the outline).
    GearFill, BellBadgeFill, SpeakerWave3Fill, AppearanceHalf, Dock, SunFill, HandFill, KeyboardFill, MouseFill,
    PrinterFill, People, ClockFill, GridFill, Power, PersonCircleFill,
};

}  // namespace uikit
