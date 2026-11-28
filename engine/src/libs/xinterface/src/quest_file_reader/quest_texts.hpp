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
// case-insensitively; the first of a name wins.
class QuestTexts
{
  public:
    // Adds the quests of one file; returns its problems, each "<file> line <n>: <what>".
    std::vector<std::string> Add(std::string_view fileName, std::string_view content);

    const std::string *Title(std::string_view quest) const;
    const std::string *Record(std::string_view quest, std::string_view text) const;

  private:
    struct Text
    {
        std::string text;
        std::string where; // "<file> line <n>", for a duplicate's report
    };

    void Put(std::string_view key, std::string_view text, std::string where, std::vector<std::string> &problems);
    void AddTagged(std::string_view fileName, std::string_view content, std::vector<std::string> &problems);
    void AddBlocks(std::string_view fileName, std::string_view content, std::vector<std::string> &problems);
    const std::string *Find(const std::string &key) const;

    std::unordered_map<std::string, Text> texts_; // folded key
};
} // namespace storm
