// The loading screen's tip of a game that ships resource/ini/ProgressView.ini with a [TIPS] section: the text the
// scripts' Tips_GetText answers when a fader starts a load (FADER_LOAD_PROCESS), centred in lines of the section's
// width. Sizes are for a 1920-pixel-wide screen, as the file's numbers are.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace storm::render
{
struct ProgressTips
{
    static constexpr float kDesignWidth = 1920.0f;

    bool configured = false; // the game's ProgressView.ini has [TIPS]
    int32_t font = -1;
    float lineSpace = 50.0f;
    float width = 0.5f; // of the screen's width
    uint32_t color = 0xffffffff;
    float scale = 2.5f;
    float posX = 0.5f, posY = 0.8f; // the first line's centre, of the screen
    std::string text;               // the tip as Tips_GetText gave it (the touch UI's loading cover lays it out itself)
    std::vector<std::string> lines;

    // The text in lines no wider than `max_width` by `measure(line)`: breaks at the text's "\n" and between words; a
    // word wider than a line keeps a line of its own.
    template <class Measure>
    static std::vector<std::string> Wrap(std::string_view text, int32_t max_width, Measure &&measure)
    {
        std::vector<std::string> out;
        auto wrap_paragraph = [&](std::string_view paragraph) {
            std::string line;
            size_t at = 0;
            while (at < paragraph.size())
            {
                while (at < paragraph.size() && paragraph[at] == ' ')
                    ++at;
                if (at == paragraph.size())
                    break;
                size_t end = paragraph.find(' ', at);
                if (end == std::string_view::npos)
                    end = paragraph.size();
                const std::string_view word = paragraph.substr(at, end - at);
                std::string candidate = line.empty() ? std::string(word) : line + ' ' + std::string(word);
                if (!line.empty() && measure(candidate) > max_width)
                {
                    out.push_back(std::move(line));
                    line = std::string(word);
                }
                else
                    line = std::move(candidate);
                at = end;
            }
            if (!line.empty())
                out.push_back(std::move(line));
        };
        size_t start = 0;
        for (size_t i = 0; i + 1 < text.size(); ++i)
            if (text[i] == '\\' && (text[i + 1] == 'n' || text[i + 1] == 'N'))
            {
                wrap_paragraph(text.substr(start, i - start));
                start = i + 2;
                ++i;
            }
        wrap_paragraph(text.substr(start));
        return out;
    }
};
} // namespace storm::render
