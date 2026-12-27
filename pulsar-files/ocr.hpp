#pragma once

// OCR with tesseract: always local, always in the sandbox, never on the UI thread (the caller runs it on a worker).
// The result is a TextLayer, so recognised text selects, copies and searches exactly like a PDF's own text.

#include <atomic>
#include <string>
#include <vector>

#include "text_layer.hpp"

namespace finder::ocr {

/// Installed tesseract language codes ("eng", "spa", ...; "osd" excluded). Empty when tesseract is missing.
std::vector<std::string> installedLanguages();
/// The languages to use for a locale such as "es_ES.UTF-8": the user's language first, English second, limited to
/// what is installed. `override` (comma or plus separated) wins when given and installed. Empty = nothing usable.
std::vector<std::string> languagesFor(const std::string& locale, const std::string& override_, const std::vector<std::string>& installed);
/// tesseract code for a locale's language ("es_ES" -> "spa"), "" if unknown.
std::string tesseractCodeFor(const std::string& locale);

struct Result {
    bool ok = false;
    bool cached = false;
    std::string error;       ///< a sentence for the user
    std::vector<TextWord> words;
    std::string languages;   ///< "eng+spa"
};

/// Parses tesseract's TSV (level 5 rows) into normalised words. `width`/`height` are the image size in pixels.
std::vector<TextWord> parseTsv(const std::string& tsv, int width, int height);

/// Recognises the image file (any format tesseract reads; PNG from the helpers). `pixelWidth/Height` are needed to
/// normalise the boxes. `contentKey` identifies the pixels for the cache (e.g. a hash of the file plus the page
/// and transform); empty = no cache.
Result recognise(const std::string& imagePath, int pixelWidth, int pixelHeight, const std::vector<std::string>& languages,
                 const std::string& contentKey, const std::string& scratchDir, const std::atomic<bool>* cancel = nullptr);

/// SHA-256 of a file's bytes in hex ("" if unreadable).
std::string hashFile(const std::string& path);
/// Cache directory ($XDG_CACHE_HOME/pulsar-files/ocr).
std::string cacheDir();

}  // namespace finder::ocr
