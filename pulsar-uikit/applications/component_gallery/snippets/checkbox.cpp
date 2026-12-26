#include <uikit/uikit.hpp>
#include <algorithm>
using namespace uikit;

// Several independent options; the summary is updated from the callbacks.
Element demo() {
    auto summary = Label("Selected: Mail").verbatim().secondary();
    auto picked = std::make_shared<std::vector<std::string>>(std::vector<std::string>{"Mail"});
    auto option = [=](const char* name, bool on) {
        return Checkbox(name, on).onChange([=](bool checked) {
            auto& v = *picked;
            v.erase(std::remove(v.begin(), v.end(), name), v.end());
            if (checked) v.push_back(name);
            std::string text = "Selected:";
            for (const auto& s : v) text += " " + s;
            summary.node()->setText(text);
        });
    };
    return VStack({option("Mail", true), option("Calendar", false), option("Notes", false), summary}).spacing(10);
}
