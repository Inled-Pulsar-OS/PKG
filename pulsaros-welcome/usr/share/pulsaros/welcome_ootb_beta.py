#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Pulsar OS - OOTB Setup Assistant Beta (Built with PulsarUI / SwiftUI runtime)
Apple Setup Assistant style: simple, elegant, non-technical, smart auto-detection.
"""

import sys
import os
import subprocess
import json

# Ensure PulsarUI SDK is in python path
for p in ["/home/jaime/Documentos/pulsar/PKG/pulsar-ui/sdk", "/usr/share/pulsar-ui/sdk"]:
    if os.path.exists(p) and p not in sys.path:
        sys.path.insert(0, p)

import gettext
_t = gettext.translation("pulsaros-welcome", fallback=True)
_ = _t.gettext

try:
    from pulsarui import (
        App, VStack, HStack, ZStack, Label, Button, TextField,
        Toggle, Card, Divider, Spacer, Icon, ProgressView
    )
except ImportError as e:
    print(f"Error loading PulsarUI SDK: {e}", file=sys.stderr)
    sys.exit(1)


def detect_system_defaults():
    # 1. System timezone
    tz = "UTC"
    if os.path.exists("/etc/timezone"):
        try:
            with open("/etc/timezone") as f:
                c = f.read().strip()
                if c:
                    tz = c
        except Exception:
            pass
    if tz == "UTC" and os.path.islink("/etc/localtime"):
        try:
            target = os.path.realpath("/etc/localtime")
            if "zoneinfo/" in target:
                tz = target.split("zoneinfo/")[-1]
        except Exception:
            pass
    if tz == "UTC":
        try:
            out = subprocess.check_output(
                ["timedatectl", "show", "--property=Timezone", "--value"],
                text=True, stderr=subprocess.DEVNULL
            ).strip()
            if out:
                tz = out
        except Exception:
            pass

    # 2. Map timezone to Country Code (ISO 3166-1 alpha-2)
    tz_to_cc = {}
    for zpath in ["/usr/share/zoneinfo/zone1970.tab", "/usr/share/zoneinfo/zone.tab"]:
        if os.path.exists(zpath):
            try:
                with open(zpath, "r", encoding="utf-8") as f:
                    for line in f:
                        line = line.strip()
                        if not line or line.startswith("#"):
                            continue
                        parts = line.split("\t")
                        if len(parts) >= 3:
                            cc = parts[0].split(",")[0].strip()
                            zone = parts[2].strip()
                            tz_to_cc[zone] = cc
            except Exception:
                pass

    alpha2 = tz_to_cc.get(tz)
    if not alpha2:
        tz_base = tz.split("/")[-1]
        for zone, cc in tz_to_cc.items():
            if zone.endswith("/" + tz_base):
                alpha2 = cc
                break

    # 3. Read locale & layout from localectl
    system_locale = ""
    system_layout = ""
    try:
        out = subprocess.check_output(["localectl", "status"], text=True, stderr=subprocess.DEVNULL)
        for line in out.splitlines():
            line = line.strip()
            if line.startswith("System Locale:"):
                import re
                m = re.search(r"LANG=([^\s]+)", line)
                if m:
                    system_locale = m.group(1)
            elif line.startswith("X11 Layout:"):
                system_layout = line.split(":", 1)[1].strip()
            elif line.startswith("VC Keymap:") and not system_layout:
                system_layout = line.split(":", 1)[1].strip()
    except Exception:
        pass

    if not alpha2 and system_locale and "_" in system_locale:
        alpha2 = system_locale.split("_")[1].split(".")[0]
    if not alpha2:
        alpha2 = "US"

    # 4. Map alpha2 to Country Name worldwide from iso_3166-1.json / iso3166.tab
    cc_to_name = {}
    iso_json = "/usr/share/iso-codes/json/iso_3166-1.json"
    if os.path.exists(iso_json):
        try:
            with open(iso_json, "r", encoding="utf-8") as f:
                data = json.load(f)
                for entry in data.get("3166-1", []):
                    code = entry.get("alpha_2")
                    name = entry.get("common_name") or entry.get("name")
                    if code and name:
                        cc_to_name[code] = name
        except Exception:
            pass
    if not cc_to_name and os.path.exists("/usr/share/zoneinfo/iso3166.tab"):
        try:
            with open("/usr/share/zoneinfo/iso3166.tab", "r", encoding="utf-8") as f:
                for line in f:
                    line = line.strip()
                    if not line or line.startswith("#"):
                        continue
                    parts = line.split("\t", 1)
                    if len(parts) == 2:
                        cc_to_name[parts[0].strip()] = parts[1].strip()
        except Exception:
            pass

    country = cc_to_name.get(alpha2, "United States")

    # 5. Language detection
    LANG_NAMES = {
        "es": "Español", "en": "English", "fr": "Français", "de": "Deutsch",
        "it": "Italiano", "pt": "Português", "ru": "Русский", "zh": "中文",
        "ja": "日本語", "ko": "한국어", "nl": "Nederlands", "pl": "Polski",
        "sv": "Svenska", "da": "Dansk", "nb": "Norsk", "fi": "Suomi",
        "el": "Ελληνικά", "tr": "Türkçe", "ar": "العربية", "hi": "हिन्दी",
        "uk": "Українська", "cs": "Čeština", "ro": "Română", "hu": "Magyar"
    }

    CC_DEFAULT_LANG = {
        "ES": "es", "MX": "es", "AR": "es", "CO": "es", "CL": "es", "PE": "es",
        "US": "en", "GB": "en", "CA": "en", "AU": "en", "NZ": "en", "IE": "en",
        "FR": "fr", "BE": "fr", "CH": "de", "DE": "de", "AT": "de",
        "IT": "it", "BR": "pt", "PT": "pt", "RU": "ru", "CN": "zh", "TW": "zh",
        "JP": "ja", "KR": "ko", "NL": "nl", "PL": "pl", "SE": "sv", "DK": "da",
        "NO": "nb", "FI": "fi", "GR": "el", "TR": "tr", "UA": "uk", "CZ": "cs"
    }

    lang_code = ""
    if system_locale:
        lang_code = system_locale.split("_")[0].lower()
    if not lang_code:
        lang_code = CC_DEFAULT_LANG.get(alpha2, "en")

    language = LANG_NAMES.get(lang_code, lang_code.upper())

    # 6. Keyboard layout detection
    layout = system_layout
    if not layout or layout == "us":
        cc_lower = alpha2.lower()
        if cc_lower in ("es", "fr", "de", "it", "gb", "br", "pt", "ru", "jp", "kr", "pl", "se", "dk", "no", "fi", "tr", "cz", "gr"):
            layout = cc_lower
        elif alpha2 in ("MX", "AR", "CO", "CL", "PE", "VE", "EC", "GT", "CU", "BO", "DO", "HN", "PY", "SV", "NI", "CR", "PA", "UY", "PR"):
            layout = "latam"
        else:
            layout = system_layout or "us"

    return {
        "timezone": tz,
        "country_code": alpha2,
        "country": country,
        "language": language,
        "layout": layout
    }


class SetupState:
    def __init__(self):
        self.step = 0  # 0: Welcome/Region, 1: Network, 2: Account, 3: Appearance, 4: Done
        self.defaults = detect_system_defaults()
        self.country = self.defaults["country"]
        self.language = self.defaults["language"]
        self.layout = self.defaults["layout"]
        self.fullname = ""
        self.username = ""
        self.password = ""
        self.theme = "dark"
        self.is_connected = self.check_online()

    def check_online(self):
        try:
            res = subprocess.run(["ping", "-c", "1", "-W", "1", "1.1.1.1"],
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            return res.returncode == 0
        except Exception:
            return False


state = SetupState()
app = App(_("Setup Assistant"), width=780, height=560)


def view_welcome():
    return VStack([
        Spacer(height=12),
        Label(_("Setup Assistant"), font="title", alignment="center"),
        Label(_("Welcome to Pulsar OS"), font="subheadline", alignment="center", color="secondary"),
        Spacer(height=20),
        Card([
            VStack([
                Label(_("Recommended settings for your computer"), font="headline"),
                Label(_("We automatically detected your location and set the best language for you."),
                      font="caption", color="secondary", wrap=True),
                Divider(),
                HStack([
                    Label(_("Region:"), width=110, color="secondary"),
                    Label(state.country, font="body", weight="semibold"),
                ]),
                HStack([
                    Label(_("Language:"), width=110, color="secondary"),
                    Label(state.language, font="body", weight="semibold"),
                ]),
                HStack([
                    Label(_("Keyboard:"), width=110, color="secondary"),
                    Label(f"{state.language} ({state.layout.upper()})", font="body", weight="semibold"),
                ]),
            ], spacing=10, padding=(16, 20))
        ], corner_radius=12),
        Spacer(),
        HStack([
            Spacer(),
            Button(_("Continue"), id="next", role="prominent", width=140),
        ], padding=(12, 0))
    ], spacing=8, padding=(28, 36))


def view_network():
    status_text = _("You are connected to the Internet via Ethernet/Wi-Fi.") if state.is_connected else _("Searching for available networks...")
    return VStack([
        Spacer(height=12),
        Label(_("Network Connection"), font="title", alignment="center"),
        Label(_("Pulsar OS uses the Internet to sync the time and keep your system protected."),
              font="subheadline", alignment="center", color="secondary", wrap=True),
        Spacer(height=24),
        Card([
            VStack([
                HStack([
                    Label(_("Network status:"), width=140, color="secondary"),
                    Label("Conectado", font="body", weight="bold", color="green" if state.is_connected else "orange"),
                ]),
                Label(status_text, font="caption", color="secondary"),
            ], spacing=10, padding=(16, 20))
        ], corner_radius=12),
        Spacer(),
        HStack([
            Button(_("Back"), id="back", role="default", width=100),
            Spacer(),
            Button(_("Continue"), id="next", role="prominent", width=140),
        ], padding=(12, 0))
    ], spacing=8, padding=(28, 36))


def view_account():
    return VStack([
        Spacer(height=12),
        Label(_("Create a Computer Account"), font="title", alignment="center"),
        Label(_("This account lets you sign in and manage your computer."),
              font="subheadline", alignment="center", color="secondary"),
        Spacer(height=20),
        Card([
            VStack([
                HStack([
                    Label("Nombre completo:", width=140, color="secondary"),
                    TextField("Tu nombre", id="fullname", value=state.fullname, width=320),
                ]),
                Divider(),
                HStack([
                    Label("Nombre de cuenta:", width=140, color="secondary"),
                    TextField("nombre_usuario", id="username", value=state.username, width=320),
                ]),
                Divider(),
                HStack([
                    Label("Contraseña:", width=140, color="secondary"),
                    TextField("Contraseña", id="password", secure=True, width=320),
                ]),
            ], spacing=12, padding=(16, 20))
        ], corner_radius=12),
        Spacer(),
        HStack([
            Button(_("Back"), id="back", role="default", width=100),
            Spacer(),
            Button(_("Continue"), id="next", role="prominent", width=140),
        ], padding=(12, 0))
    ], spacing=8, padding=(28, 36))


def view_appearance():
    return VStack([
        Spacer(height=12),
        Label(_("Appearance"), font="title", alignment="center"),
        Label(_("Choose how you want the Pulsar OS interface to look."),
              font="subheadline", alignment="center", color="secondary"),
        Spacer(height=24),
        HStack([
            Card([
                VStack([
                    Label("Modo Oscuro", font="headline", alignment="center"),
                    Label("Liquid Glass adaptativo", font="caption", color="secondary", alignment="center"),
                ], spacing=8, padding=(20, 24))
            ], corner_radius=12, width=280),
            Spacer(width=16),
            Card([
                VStack([
                    Label("Modo Claro", font="headline", alignment="center"),
                    Label("Estilo diurno luminoso", font="caption", color="secondary", alignment="center"),
                ], spacing=8, padding=(20, 24))
            ], corner_radius=12, width=280),
        ], alignment="center"),
        Spacer(),
        HStack([
            Button(_("Back"), id="back", role="default", width=100),
            Spacer(),
            Button(_("Continue"), id="next", role="prominent", width=140),
        ], padding=(12, 0))
    ], spacing=8, padding=(28, 36))


def view_done():
    return VStack([
        Spacer(height=24),
        Label(_("All Set!"), font="largeTitle", alignment="center"),
        Label(_("Your computer is ready to use. Enjoy the Pulsar OS experience."),
              font="subheadline", alignment="center", color="secondary", wrap=True),
        Spacer(height=32),
        Card([
            VStack([
                Label(_("Setup Summary"), font="headline"),
                Divider(),
                Label(_("• Language and region: {language} ({country})").format(language=state.language, country=state.country), font="body"),
                Label(_("• Keyboard layout: {layout}").format(layout=state.layout.upper()), font="body"),
                Label(_("• Protection and privacy are on"), font="body"),
            ], spacing=10, padding=(18, 22))
        ], corner_radius=12),
        Spacer(),
        HStack([
            Spacer(),
            Button(_("Start Using Pulsar OS"), id="finish", role="prominent", width=220),
            Spacer(),
        ], padding=(16, 0))
    ], spacing=10, padding=(28, 36))


def render():
    if state.step == 0:
        return view_welcome()
    elif state.step == 1:
        return view_network()
    elif state.step == 2:
        return view_account()
    elif state.step == 3:
        return view_appearance()
    else:
        return view_done()


@app.on("next")
def on_next(_value):
    if state.step < 4:
        state.step += 1
    app.update(render())


@app.on("back")
def on_back(_value):
    if state.step > 0:
        state.step -= 1
    app.update(render())


@app.on("fullname")
def on_fullname(val):
    state.fullname = str(val or "")
    if not state.username and state.fullname:
        state.username = state.fullname.strip().lower().replace(" ", "")


@app.on("username")
def on_username(val):
    state.username = str(val or "")


@app.on("finish")
def on_finish(_value):
    # Remove witness file if it exists
    if os.path.exists("/etc/pulsar-need-setup"):
        try:
            os.remove("/etc/pulsar-need-setup")
        except Exception:
            pass
    app.close()


if __name__ == "__main__":
    if any(a in sys.argv for a in ["--demo", "--test"]):
        os.environ["DEMO_MODE"] = "1"
        os.environ["TEST_MODE"] = "1"
    app.run(render)
