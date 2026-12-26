#include <uikit/json.hpp>
#include <uikit/uikit.hpp>
using namespace uikit;

// Lenient reader: edit the text; malformed JSON gives empty values, missing keys give null, never an exception.
Element demo() {
    auto result = Label("").verbatim().secondary().lineLimit(4).fillWidth();
    auto show = [result](const std::string& text) {
        auto doc = json::Value::parse(text);
        std::string out = "name: " + doc["name"].str("(missing)") + "\nsize: " + std::to_string(static_cast<int>(doc["size"].number(-1))) +
                          "\ntags: " + std::to_string(doc["tags"].array().size());
        result.node()->setText(out);
    };
    show(R"({"name": "uikit", "size": 3, "tags": ["ui", "glass"]})");
    return VStack({TextField("JSON").text(R"({"name": "uikit", "size": 3, "tags": ["ui", "glass"]})").onChange(show), result})
        .spacing(10)
        .width(420);
}
