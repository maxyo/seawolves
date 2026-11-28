#pragma once

#include "quest_texts.hpp"
#include "vma.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace storm
{
class QuestFileReader
{
  public:
    struct UserData
    {
        /// @note Constructor is needed for emplace_back
        UserData(const std::string &id, const std::string &str) : id{id}, str{str}
        {
        }

        std::string id;
        std::string str;
    };

  public:
    QuestFileReader();
    ~QuestFileReader();

    void SetQuestTextFileName(const std::string_view &fileName);

    bool GetQuestTitle(const std::string_view &questId, const std::string_view &questUniqueID, std::string &buffer);

    std::string GetRecordText(const std::string_view &questID, const std::string_view &textID,
                              const std::string_view &userData);

    static bool AssembleStringToBuffer(const std::string_view &src, std::string &buffer,
                                       const std::vector<UserData> &userData);
    static std::string GetInsertStringByID(const std::string_view &id, const std::vector<UserData> &userData);
    static void FillUserDataList(const std::string_view &strData, std::vector<UserData> &userData);

  private:
    void ReadUserData(const std::string_view &questID, int32_t recordIndex);
    static std::string Expanded(const QuestTexts::Text &text);

  private:
    std::vector<std::string> questFileNames_;

    QuestTexts texts_;

    std::string curQuestID_;
    std::vector<UserData> questData_;
};
} // namespace storm
