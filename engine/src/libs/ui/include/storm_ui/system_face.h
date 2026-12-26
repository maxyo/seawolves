// The system's own fonts, for the languages whose letters the pack's fonts do not have.
#pragma once

#include <string>
#include <string_view>

namespace storm::ui
{
struct SystemFace
{
    std::string path; // the font file; empty: the system has none
    int index = 0;    // the face in it (a collection has several)
};

// The face Android's list of system fonts (`xml`, /system/etc/fonts.xml) gives for a written language ("zh-Hans",
// "ja", "ko"): its regular upright one that is no replacement for another family's. `path` is the file's name alone.
SystemFace FaceOfAndroidList(std::string_view xml, std::string_view tag);
} // namespace storm::ui
