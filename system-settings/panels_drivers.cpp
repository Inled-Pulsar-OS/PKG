// Drivers: the hardware of this computer that has, or could use, a driver or firmware (pulsaros-drivers).
// The assistant installs free drivers and firmware by itself; here the user sees what it found and installs the
// rest (a proprietary driver, a download from the manufacturer) with one button.
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <sstream>

#include "glib_support.hpp"
#include "panels.hpp"
#include "ui.hpp"

using namespace uikit;

namespace {

// UIKIT_DEMO runs (screenshots) point this at a wrapper that reads a fixture instead of the real hardware.
const std::string kTool = std::getenv("PULSAROS_DRIVERS_BIN") ? std::getenv("PULSAROS_DRIVERS_BIN") : "/usr/bin/pulsaros-drivers";

struct Item {
    std::string id, status, install, license, category, desc, note;
    bool consent = false;
    int sizeMb = 0;
};

std::vector<Item> parse(const std::string& tsv) {
    std::vector<Item> out;
    std::istringstream in(tsv);
    std::string line;
    while (std::getline(in, line)) {
        const auto f = ui::split(line, '\t');
        if (f.size() < 9) continue;
        Item it;
        it.id = f[0];
        it.status = f[1];
        it.install = f[2];
        it.consent = f[3] == "1";
        it.sizeMb = std::atoi(f[4].c_str());
        it.license = f[5];
        it.category = f[6];
        it.desc = f[7];
        it.note = f[8];
        out.push_back(std::move(it));
    }
    return out;
}

// Detailed catalogue (the same one the installer used): optional drivers and firmware, each with the packages it needs.
struct Catalog {
    const char* id;
    const char* name;
    const char* desc;
    std::vector<std::string> arch, debian;
};

const std::vector<Catalog>& catalog() {
    static const std::vector<Catalog> c = {
        {"broadcom", "Broadcom Wireless Drivers (broadcom-wl)",
         "Proprietary broadcom-wl kernel modules for Apple MacBooks and PC Wi-Fi cards.",
         {"pulsaros-broadcom-wl-kmod"}, {"broadcom-sta-dkms", "linux-headers-amd64", "dkms"}},
        {"nvidia", "NVIDIA Graphics Drivers & DKMS",
         "Proprietary NVIDIA graphics driver, DKMS kernel support, and settings panel.",
         {"nvidia-open", "nvidia-settings", "dkms", "linux-headers"}, {"nvidia-driver", "dkms", "linux-headers-amd64"}},
        {"linux-firmware", "Linux Kernel Hardware Firmware",
         "Complete official Linux firmware binaries for wireless, Bluetooth, and SoC devices.",
         {"linux-firmware"}, {"firmware-linux", "firmware-misc-nonfree"}},
        {"sof-firmware", "Intel Sound Open Firmware (SOF)",
         "DSP audio firmware for modern Intel Core and laptop microphone/speaker arrays.",
         {"sof-firmware"}, {"firmware-sof-signed"}},
        {"alsa-firmware", "ALSA Audio Hardware Firmware",
         "Advanced Linux Sound Architecture firmware for dedicated DSP soundcards.",
         {"alsa-firmware"}, {}},
        {"open-vm-tools", "VMware Guest Integration (open-vm-tools)",
         "Auto-resize, shared clipboard, and time synchronization for VMware guests.",
         {"open-vm-tools"}, {"open-vm-tools"}},
        {"virtualbox-guest", "VirtualBox Guest Utilities",
         "Integration services and seamless display drivers for Oracle VirtualBox VMs.",
         {"virtualbox-guest-utils"}, {}},
        {"xf86-video-qxl", "QXL Video Driver",
         "Fast accelerated 2D/3D video driver for SPICE and KVM virtual machines.",
         {"xf86-video-qxl"}, {"xserver-xorg-video-qxl"}},
        {"xf86-video-ati", "Legacy AMD / Radeon Video Driver",
         "X.Org open-source video driver for older pre-GCN AMD / ATI graphics cards.",
         {"xf86-video-ati"}, {}},
        {"apple-macbook", "Apple Intel MacBook Hardware Drivers",
         "FaceTime HD camera, audio/mic DSP array, Bluetooth, Wi-Fi, and trackpad for Intel MacBooks.",
         {"sof-firmware", "alsa-firmware", "alsa-utils", "alsa-ucm-conf", "bluez", "bluez-utils", "linux-firmware-broadcom",
          "v4l-utils", "brightnessctl"},
         {"firmware-sof-signed", "alsa-utils", "bluez", "bluez-firmware", "firmware-brcm80211", "firmware-misc-nonfree",
          "v4l-utils", "brightnessctl"}},
    };
    return c;
}

bool isArch() { return std::filesystem::exists("/usr/bin/pacman"); }

std::string join(const std::vector<std::string>& v, const char* sep) {
    std::string o;
    for (const auto& x : v) o += (o.empty() ? "" : sep) + x;
    return o;
}

struct Model {
    ui::DynamicSection extra{"Drivers and firmware", uikit::i18n::tr("No optional drivers are available."),
                             uikit::i18n::tr("Optional drivers and firmware. Install only what your hardware needs.")};
    std::vector<std::string> installed;  // catalogue ids whose packages are all present
    std::string extraBusy;

    void refreshExtra() {
        std::string script;
        for (const auto& c : catalog()) {
            const auto& pk = isArch() ? c.arch : c.debian;
            if (pk.empty()) continue;
            script += std::string(isArch() ? "pacman -Qq " : "dpkg -s ") + join(pk, " ") + " >/dev/null 2>&1 && echo " + c.id + ";";
        }
        gx::run({"sh", "-c", script},
                [this](const gx::ProcessResult& r) {
                    installed = ui::split(r.out, '\n');
                    rebuildExtra();
                },
                false);
    }

    void startExtra(const Catalog& c) {
        extraBusy = c.id;
        rebuildExtra();
        const auto& pk = isArch() ? c.arch : c.debian;
        std::vector<std::string> cmd = {"pkexec"};
        if (isArch()) cmd.insert(cmd.end(), {"pacman", "-S", "--needed", "--noconfirm"});
        else cmd.insert(cmd.end(), {"apt-get", "install", "-y"});
        cmd.insert(cmd.end(), pk.begin(), pk.end());
        gx::run(cmd, [this, name = std::string(c.name)](const gx::ProcessResult& r) {
            extraBusy.clear();
            if (!r.ok()) ui::message(anchor, "Couldn't install " + name, ui::trim(r.err.empty() ? r.out : r.err));
            refreshExtra();
        });
    }

    void rebuildExtra() {
        std::vector<Element> rows;
        for (const auto& c : catalog()) {
            const auto& pk = isArch() ? c.arch : c.debian;
            const bool have = std::find(installed.begin(), installed.end(), c.id) != installed.end();
            std::string sub = std::string(c.desc) + (pk.empty() ? "" : "\n" + uikit::i18n::tr("Packages: ") + join(pk, ", "));
            Element control;
            if (pk.empty()) control = Label(uikit::i18n::tr("Not available on this system")).secondary();
            else if (extraBusy == c.id) control = Label(uikit::i18n::tr("Installing…")).secondary();
            else if (have) control = Label(uikit::i18n::tr("Installed")).secondary();
            else {
                auto b = Button(uikit::i18n::tr("Install"));
                b.onClick([this, &c, a = ui::Anchor(b)] {
                    if (!extraBusy.empty()) return;
                    ui::confirm(a, std::string("Install ") + c.name + "?", c.desc, "Install", [this, &c] { startExtra(c); }, false);
                });
                control = b;
            }
            rows.push_back(FormRow(c.name, control, sub));
        }
        extra.setRows(rows);
    }

    ui::DynamicSection list{"This computer", uikit::i18n::tr("This computer needs no extra drivers."),
                            uikit::i18n::tr("Free drivers and firmware are installed automatically when there is a network connection. "
                                            "Proprietary drivers and downloads from the manufacturer wait for your approval.")};
    std::vector<Item> items;
    std::string busy;
    Element anchor;

    void refresh() {
        gx::run({kTool, "--tsv", "status"},
                [this](const gx::ProcessResult& r) {
                    items = parse(r.out);
                    rebuild();
                },
                false);
    }

    std::string sizeText(const Item& it) const {
        return it.sizeMb > 0 ? ui::formatBytes(it.sizeMb * 1024.0 * 1024.0) : std::string();
    }

    void start(const Item& it) {
        busy = it.id;
        rebuild();
        gx::run({"pkexec", kTool, "install", it.id, "--accept"},
                [this, title = it.desc](const gx::ProcessResult& r) {
                    busy.clear();
                    if (!r.ok()) ui::message(anchor, "Couldn't install " + title, ui::trim(r.err.empty() ? r.out : r.err));
                    refresh();
                });
    }

    void rebuild() {
        std::vector<Element> rows;
        for (const auto& it : items) {
            std::string subtitle = it.note;
            if (it.status == "available" && it.sizeMb > 0)
                subtitle = (subtitle.empty() ? "" : subtitle + " ") + uikit::i18n::tr("Download: ") + sizeText(it) + ".";
            Element control;
            if (busy == it.id) {
                control = Label(uikit::i18n::tr("Installing…")).secondary();
            } else if (it.status == "ok") {
                control = Label(uikit::i18n::tr("Working")).secondary();
            } else if (it.status == "native") {
                control = Label(uikit::i18n::tr("Built in")).secondary();
            } else if (it.status == "community") {
                control = Label(uikit::i18n::tr("Not available yet")).secondary();
            } else {
                auto button = Button(uikit::i18n::tr("Install"));
                button.onClick([this, it, a = ui::Anchor(button)] {
                    if (!busy.empty()) return;
                    if (it.consent)
                        ui::confirm(a, "Install " + it.desc + "?", it.note.empty() ? "It will be downloaded to this computer." : it.note,
                                    "Install", [this, it] { start(it); }, false);
                    else
                        start(it);
                });
                control = button;
            }
            rows.push_back(FormRow(it.desc, control, subtitle));
        }
        list.setRows(rows);
    }
};

}  // namespace

Element driversPanel(Context& ctx) {
    auto model = std::make_shared<Model>();
    model->anchor = ctx.anchor;
    if (!std::filesystem::exists(kTool))
        return ui::unavailable(Icon::Info, "Drivers", "The hardware assistant (pulsaros-drivers) is not installed.");
    ctx.onShown.emplace("drivers", [m = model.get()] { m->refresh(); m->refreshExtra(); });
    model->refresh();
    model->refreshExtra();
    return ui::page({model->list.element(), model->extra.element()}, model);
}
