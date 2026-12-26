#include <uikit/uikit.hpp>
using namespace uikit;

// Back and forward over a simple history; disable a side when there is nowhere to go.
Element demo() {
    auto pages = std::make_shared<std::vector<std::string>>(std::vector<std::string>{"Home", "Documents", "Photos", "Music"});
    auto index = std::make_shared<int>(1);
    auto where = Label("Documents").verbatim().font(TextStyle::Headline);
    auto pill = std::make_shared<NavPill>(NavPill());
    auto refresh = [=] {
        where.node()->setText((*pages)[static_cast<size_t>(*index)]);
        pill->setBackEnabled(*index > 0);
        pill->setForwardEnabled(*index + 1 < static_cast<int>(pages->size()));
    };
    pill->node()->onBack = [=] { --*index; refresh(); };
    pill->node()->onForward = [=] { ++*index; refresh(); };
    return HStack({*pill, where}).spacing(14);
}
