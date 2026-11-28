#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace storm
{
// The quest book's titles and record texts. A file's format is told by its content: lines "#QUEST <id> <title>" and
// "#TEXT <id> <text>" (Sea Dogs: To Each His Own), else "name {text}" blocks (Caribbean Legend's QuestBook folder),
// where a quest's title is named by the quest id and a record by "<quest id>.<text id>". Ids compare
// case-insensitively; the first of a name wins. The texts of "name {text}" files are templates of the game's text
// language, as every such file of its language folder (string_service/README.md).
class QuestTexts
{
  public:
    struct Text
    {
        std::string text;
        bool templated = false;
        std::string where; // "<file> line <n>", for a duplicate's report
    };

    // Adds the quests of one file; returns its problems, each "<file> line <n>: <what>".
    std::vector<std::string> Add(std::string_view fileName, std::string_view content);

    const Text *Title(std::string_view quest) const;
    const Text *Record(std::string_view quest, std::string_view text) const;

  private:
    void Put(std::string_view key, Text text, std::vector<std::string> &problems);
    void AddTagged(std::string_view fileName, std::string_view content, std::vector<std::string> &problems);
    void AddBlocks(std::string_view fileName, std::string_view content, std::vector<std::string> &problems);
    const Text *Find(const std::string &key) const;

    std::unordered_map<std::string, Text> texts_; // folded key
};
} // namespace storm
