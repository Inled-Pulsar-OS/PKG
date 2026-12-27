// Tests of the Applications folder logic against the fake machine made by make_apps_fixture.sh (argv[1]).
// Everything external is a fake program that only logs: nothing here can remove a real package.
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

#include "../appsfolder.hpp"

using namespace finder::apps;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static std::string slurp(const std::string& p) { std::ifstream i(p); std::stringstream s; s << i.rdbuf(); return s.str(); }
static const AppInfo* find(const std::vector<AppInfo>& v, const std::string& name) {
    for (const auto& a : v) if (a.name == name) return &a;
    return nullptr;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string F = argv[1];
    Config cfg;
    cfg.home = F + "/home";
    cfg.dataDirs = {F + "/home/.local/share", F + "/share", F + "/share/flatpak/exports/share"};
    cfg.macDirs = {F + "/home/Applications", F + "/mac"};
    cfg.cacheDir = F + "/cache";
    cfg.binDir = F + "/bin";
    cfg.locale = "es_ES";

    auto apps = scan(cfg);
    CHECK(find(apps, "Firefox web"));          // Name[es] wins
    CHECK(!find(apps, "Hidden"));              // NoDisplay
    CHECK(find(apps, "My Tool") && find(apps, "My Tool")->origin == Origin::User);
    CHECK(find(apps, "Flat App") && find(apps, "Flat App")->origin == Origin::Flatpak && find(apps, "Flat App")->package == "org.test.Flat");
    const AppInfo* cot = find(apps, "Cot Editor & Co");  // XML plist, entity decoded
    CHECK(cot && cot->origin == Origin::MacBundle && cot->version == "4.8.1" && cot->size >= 300000);
    CHECK(cot && !cot->icon.empty());
    if (cot) { std::string png = slurp(cot->icon); CHECK(png.size() > 100 && png.compare(1, 3, "PNG") == 0); }
    const AppInfo* uni = find(apps, "Ünicode Tool ✓");   // binary plist, UTF-16 or ASCII
    CHECK(uni && uni->version == "1.2" && !uni->icon.empty());
    CHECK(find(apps, "Sys Utility"));

    // The largest PNG of the icns is the 512 px one.
    {
        std::string icns = slurp(F + "/home/Applications/CotEditor.app/Contents/Resources/AppIcon.icns");
        CHECK(largestPngInIcns(icns).size() > 0);
        CHECK(largestPngInIcns("icns").empty());
        CHECK(largestPngInIcns(icns.substr(0, 40)).empty());  // truncated: no crash, nothing
    }
    // Hostile plists: nothing crashes.
    CHECK(parsePlist("bplist00").empty());
    CHECK(parsePlist(std::string("bplist00") + std::string(60, '\xff')).empty());
    CHECK(parsePlist("<plist><dict><key>A</key><string>unterminated").empty());
    CHECK(parsePlist("").empty());

    resolveDetails(apps, cfg);
    const AppInfo* ff = find(apps, "Firefox web");
    CHECK(ff && ff->package == "firefox" && ff->version == "1.2.3-1" && ff->size == 13107200);
    CHECK(ff && ff->modified > 1700000000);
    const AppInfo* fl = find(apps, "Flat App");
    CHECK(fl && fl->version == "2.0" && fl->size > 30000000);
    const AppInfo* orphan = find(apps, "Orphan");
    CHECK(orphan && orphan->package.empty());

    // Protection.
    CHECK(protection(*find(apps, "Files")).blocked);
    CHECK(protection(*find(apps, "Pulsar Theme")).blocked);
    CHECK(protection(*find(apps, "Shell Extensions")).blocked);
    CHECK(protection(*find(apps, "Player")).blocked);      // video-player is part of the system
    CHECK(protection(*orphan).blocked);                    // unknown owner: refuse
    CHECK(!protection(*find(apps, "Editor de texto")).blocked);
    CHECK(!protection(*cot).blocked);
    CHECK(!protection(*fl).blocked);
    CHECK(protectionForPackage("systemd").blocked && protectionForPackage("linux").blocked && protectionForPackage("glibc").blocked);
    CHECK(protectionForPackage("networkmanager").blocked && protectionForPackage("sddm").blocked && protectionForPackage("pulsar-uikit").blocked);
    CHECK(!protectionForPackage("gedit").blocked && !protectionForPackage("firefox").blocked);
    CHECK(!protectionForPackage("gedit").reason.size());

    // Plans never run anything.
    const AppInfo* gedit = find(apps, "Editor de texto");
    CHECK(gedit);
    UninstallPlan p = planUninstall(*gedit, cfg);
    CHECK(p.error.empty() && p.argv.size() == 5 && p.argv[0] == "pkexec" && p.argv[1] == "pacman" && p.argv[2] == "-Rns" && p.argv[4] == "gedit");
    CHECK(!planUninstall(*find(apps, "Files"), cfg).error.empty() && planUninstall(*find(apps, "Files"), cfg).argv.empty());
    p = planUninstall(*fl, cfg);
    CHECK(p.argv.size() == 5 && p.argv[0] == "flatpak" && p.argv[4] == "org.test.Flat");
    p = planUninstall(*cot, cfg);
    CHECK(p.trash && p.argv.empty() && p.error.empty());
    CHECK(slurp(F + "/calls.log").find("UNINSTALLED") == std::string::npos);  // nothing ran yet

    // Preview of what pacman would take along (-p: prints, removes nothing).
    std::string err;
    auto prev = removalPreview(*gedit, cfg, &err);
    CHECK(prev.size() == 2 && prev[1] == "gtksourceview");
    CHECK(slurp(F + "/calls.log").find("UNINSTALLED") == std::string::npos);

    // Running the plan hits only the fake programs.
    RunResult r = run(planUninstall(*gedit, cfg).argv, cfg);
    CHECK(r.status == 0);
    std::string log = slurp(F + "/calls.log");
    CHECK(log.find("pkexec pacman -Rns --noconfirm gedit") != std::string::npos);
    CHECK(log.find("UNINSTALLED -Rns --noconfirm gedit") != std::string::npos);
    r = run(planUninstall(*fl, cfg).argv, cfg);
    CHECK(slurp(F + "/calls.log").find("UNINSTALLED uninstall -y --noninteractive org.test.Flat") != std::string::npos);

    // With no pkexec in binDir the plan refuses instead of falling back to the host's.
    Config noPk = cfg; noPk.binDir = F + "/state";
    CHECK(!planUninstall(*gedit, noPk).error.empty());

    // Without a binDir programs are found through PATH (regression: execv used to be called with a bare name).
    { Config real = cfg; real.binDir.clear(); CHECK(run({"true"}, real).status == 0); CHECK(run({"false"}, real).status == 1); CHECK(run({"definitely-not-a-program-xyz"}, real).status == -1); }

    // Package files, favorites.
    auto files = packageFiles(*gedit, cfg);
    CHECK(files.size() == 2 && files[0] == "/usr/bin/gedit");
    CHECK(addToFavoritesText("['a.desktop', 'b.desktop']", "c.desktop") == "['a.desktop', 'b.desktop', 'c.desktop']");
    CHECK(addToFavoritesText("['a.desktop']", "a.desktop") == "['a.desktop']");
    CHECK(addToFavoritesText("@as []", "x.desktop") == "['x.desktop']");
    CHECK(addToDock(*gedit, cfg).empty());
    CHECK(slurp(F + "/state/favorites").find("gedit.desktop") != std::string::npos);
    CHECK(!addToDock(*cot, cfg).empty());  // bundles have no launcher id

    std::printf(failures ? "apps_test: %d FAILED\n" : "apps_test: all passed\n", failures);
    return failures ? 1 : 0;
}
