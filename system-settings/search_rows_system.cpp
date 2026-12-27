// Search rows of Privacy & Security, Users & Groups, Date & Time, Language & Region, General and the Inled account
// (panels_system.cpp).
#include "search.hpp"

namespace {
const search::Registrar kRows{
    // Privacy & Security --------------------------------------------------------------------------------------
    PX("privacy", "Screen lock, location, camera, microphone, file history and trash",
       "security, lock screen, location, camera, microphone, file history, trash, privacy, diagnostics"),
    SX("privacy", "Screen Lock", "Automatic Screen Lock", "Locks the screen when it turns off",
       "lock screen, require password, auto lock, lock computer, screen saver password, secure, bloqueo de pantalla"),
    SX("privacy", "Screen Lock", "Lock Delay", "", "lock after, require password after, time until lock, lock timeout, grace period"),
    SX("privacy", "Screen Lock", "Blank Screen Delay", "", "screen off, idle, screensaver, blank screen, display timeout"),
    SX("privacy", "Screen Lock", "Lock Screen Notifications", "Show notifications on the lock screen", "notifications, lock screen, hide messages, privacy"),
    SX("privacy", "Screen Lock", "USB Protection", "Blocks new USB devices while the screen is locked",
       "usbguard, usb security, block usb, rubber ducky, bad usb, external devices"),
    SX("privacy", "Screen Lock", "Fingerprint & Face login", "Configure fingerprint, facial recognition and presence auto-lock",
       "fingerprint, face id, face unlock, biometrics, howdy, fprintd, touch id, presence, unlock with face, huella dactilar, reconocimiento facial"),
    SX("privacy", "Location", "Location Services", "Apps can determine where you are, with your permission",
       "gps, geolocation, where am i, location, geoclue, maps, timezone location"),
    SX("privacy", "Camera & Microphone", "Camera Access", "Apps can use the camera", "webcam, camera privacy, block camera, disable camera, video"),
    SX("privacy", "Camera & Microphone", "Microphone Access", "Apps can use the microphone", "mic, microphone privacy, block microphone, disable mic, recording"),
    SX("privacy", "File History", "File History", "Remember recently used files", "recent files, recents, history, forget files, tracking, recent documents"),
    SX("privacy", "File History", "Keep History", "", "recent files age, how long keep history, forever, retention"),
    SXA("privacy", "File History", "Clear History…", "The list of recently used files is emptied for every app.",
        "delete history, erase recent files, forget recents, clean", "File History"),
    SX("privacy", "Trash & Temporary Files", "Automatically Delete Trash Content", "",
       "empty trash automatically, auto empty trash, clean bin, recycle bin, delete old trash"),
    SX("privacy", "Trash & Temporary Files", "Automatically Delete Temporary Files", "", "temp files, tmp, cleanup, cache, auto clean, disk space"),
    SX("privacy", "Trash & Temporary Files", "Delete After", "", "trash age, retention, days, 30 days, how long keep trash"),
    SXA("privacy", "Trash & Temporary Files", "Empty Trash…", "All items in the Trash are permanently deleted.",
        "empty bin, clear trash, delete trash, recycle bin, free space, vaciar papelera", "Trash & Temporary Files"),
    SX("privacy", "Diagnostics", "Automatic Problem Reporting", "Send reports of technical problems to the distributor",
       "crash reports, telemetry, abrt, error reports, analytics, data collection, diagnostics, tracking"),

    // Users & Groups ------------------------------------------------------------------------------------------
    PX("users", "Your account, picture, password and login options",
       "account, password, login, avatar, user name, administrator, fingerprint, face, groups"),
    SX("users", "Account & Password", "Name", "", "full name, real name, display name, rename user, account name"),
    SX("users", "Account & Password", "Password", "Change account login password",
       "change password, new password, passcode, login password, reset password, security, contrasena"),
    SX("users", "Account & Password", "Automatic Login", "Log in without a password at startup",
       "autologin, skip login, no password, boot straight to desktop, auto sign in"),
    SXA("users", "Account & Password", "Change Picture…", "Choose the picture shown on the login screen",
        "avatar, profile photo, user picture, face, icon, profile picture, foto de perfil", "Account & Password"),
    SXA("users", "Account & Password", "Account Type", "Administrator or standard account", "admin, administrator, standard user, sudo, privileges, root, permissions",
        "Account & Password"),
    SX("users", "Biometrics & Presence", "Fingerprint & Face login", "Configure fingerprint, facial recognition and presence auto-lock",
       "fingerprint, face id, face recognition, biometrics, howdy, fprintd, touch id, presence lock, unlock, huella"),
    SX("users", "Other Users", "Other Users", "No other users.", "add user, new account, guest, family, switch user, remove user, groups"),

    // Date & Time ---------------------------------------------------------------------------------------------
    PX("datetime", "Clock, time zone and calendar options",
       "clock, time zone, date, ntp, calendar, 24 hour, hour format, week, time"),
    SX("datetime", "Date & Time", "Automatic Date & Time", "Requires internet access",
       "ntp, network time, sync clock, internet time, set time automatically, time server"),
    SX("datetime", "Date & Time", "Automatic Time Zone", "Requires location services", "timezone, location, travel, geolocation, auto timezone"),
    SX("datetime", "Date & Time", "Time Zone", "", "timezone, city, region, utc, gmt, zona horaria, change timezone, hour offset, europe madrid"),
    SXA("datetime", "Date & Time", "Set date and time manually", "Choose the date and the time yourself",
        "change date, change time, set clock, wrong time, manual time, adjust clock", "Date & Time"),
    SX("datetime", "Clock & Calendar", "Time Format", "", "24 hour, 12 hour, am pm, military time, clock format, hour format"),
    SX("datetime", "Clock & Calendar", "Week Day", "In the top bar clock", "show day of week, clock weekday, top bar clock"),
    SX("datetime", "Clock & Calendar", "Date", "In the top bar clock", "show date, clock date, top bar date, calendar date in clock"),
    SX("datetime", "Clock & Calendar", "Seconds", "In the top bar clock", "show seconds, clock seconds, precise clock"),
    SX("datetime", "Clock & Calendar", "Week Numbers", "In the calendar", "week number, iso week, calendar weeks, numbered weeks"),
    SX("datetime", "Clock & Calendar", "First Day of the Week", "", "monday, sunday, saturday, week start, calendar start, lunes, domingo"),

    // Language & Region ---------------------------------------------------------------------------------------
    PX("region", "Language, formats and the login screen language",
       "language, region, locale, formats, dates, numbers, currency, translation, idioma"),
    SX("region", "Your Account", "Language", "Takes effect the next time you log in",
       "idioma, system language, change language, spanish, english, french, german, translation, display language, locale"),
    SX("region", "Your Account", "Formats", "Dates, times, numbers and currency",
       "region, locale, number format, date format, currency, decimal separator, measurement units, metric, imperial, paper size"),
    SX("region", "Login Screen", "Login Screen", "Used before anyone logs in and for new users.",
       "login language, gdm language, system locale, keyboard layout at login, use my settings, new users"),

    // General (About) -----------------------------------------------------------------------------------------
    PX("about", "Device name, hardware and software details",
       "about, system information, version, hardware, memory, processor, graphics, disk, kernel, serial, specs"),
    SX("about", "", "Device Name", "Shown to other devices on the network",
       "hostname, computer name, rename computer, pc name, bluetooth name, network name, machine name"),
    SX("about", "Hardware", "Hardware", "Model, memory, processor, graphics and disk",
       "specs, ram, memory, cpu, processor, gpu, graphics card, disk capacity, storage, model, hardware model, serial number"),
    SX("about", "Software", "Software", "Operating system, desktop and kernel versions",
       "os version, operating system, kernel version, gnome version, windowing system, wayland, x11, firmware version, version, release"),
    SXA("about", "Software", "Copy System Details", "Copy hardware and software information as text",
        "bug report, system info, clipboard, diagnostics, specs to clipboard", "Software"),

    // Inled Account -------------------------------------------------------------------------------------------
    PX("account", "Internet accounts and Pulsar Cloud drives",
       "inled, pulsar account, online accounts, cloud, sync, google, microsoft, nextcloud, onedrive, dropbox, icloud, drive"),
    SX("account", "Internet & Cloud Accounts", "Internet & Cloud Accounts", "Configure your service accounts and cloud storage to sync your data.",
       "google account, microsoft 365, nextcloud, exchange, imap, kerberos, email accounts, calendar accounts, sign in, add account"),
    SX("account", "Cloud Drives (Pulsar Cloud / Rclone)", "Cloud Drives (Pulsar Cloud / Rclone)",
       "Linked drives are automatically mounted in ~/Cloud and appear in Files.",
       "google drive, onedrive, dropbox, icloud drive, rclone, mount cloud, cloud storage, sync folder, webdav"),
};
}  // namespace
