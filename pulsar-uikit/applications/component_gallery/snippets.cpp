#include "gallery.hpp"

namespace gallery {

const Snippet* findSnippet(std::string_view id) {
    for (const Snippet& s : snippets())
        if (id == s.id) return &s;
    return nullptr;
}

}  // namespace gallery
