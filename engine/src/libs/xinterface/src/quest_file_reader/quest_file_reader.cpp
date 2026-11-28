#include "quest_file_reader.h"

#include <algorithm>

#include "core.h"
#include "script_texts.hpp"

#include "storm_assert.h"

namespace
{

/// @brief Read UserDataID, that is placed in special pattern
/// @param[in] str Text buffer to read from
/// @param[in,out] it An iterator pointing to place where reading needs to be started,
///                   will be set to the character right after the text that was read from str
/// @return First UserDataID int str and iterator pointing to pattern start
/// @note Resulted UserDataID will not include patter itself - only text between brackets, but iterator 'it' will be set
/// to symbol after closing bracket
std::pair<std::string_view, std::string_view::const_iterator> ReadUserDataID(const std::string_view &str,
                                                                             std::string_view::const_iterator &it)
{
    const auto patternStart = std::find_if(it, str.cend(), [](const char ch) { return ch == '@'; });

    it = patternStart;
    if (patternStart == str.cend())
        return {"", patternStart};

    auto textStart = std::next(patternStart);
    if (textStart == str.cend() || *textStart != '<') ///< There must be '<' after '@'
        return {"", patternStart};

    textStart = std::next(textStart); ///< We need to move to an actual text after '<'
    const auto textEnd = std::find_if(textStart, str.cend(), [](const char ch) { return ch == '>'; });

    if (textEnd == str.cend())
    {
        spdlog::error("Quest log file parse error: the end of pattern is not found");
        return {"", patternStart};
    }

    it = std::next(textEnd);

    return {std::string_view(textStart, textEnd), patternStart};
};

} // namespace

namespace storm
{
// As Caribbean Legend's engine: a template is expanded when it is looked up, before the record's @<...> data goes in.
std::string QuestFileReader::Expanded(const QuestTexts::Text &text)
{
    return text.templated ? texts::ExpandTemplate(text.text) : text.text;
}

QuestFileReader::QuestFileReader() = default;
QuestFileReader::~QuestFileReader() = default;

bool QuestFileReader::GetQuestTitle(const std::string_view &questId, const std::string_view &questUniqueID,
                                    std::string &buffer)
{
    if (questId.empty())
        return false;

    ReadUserData(questUniqueID, -1);

    buffer.clear();

    const auto *title = texts_.Title(questId);
    if (!title)
    {
        spdlog::warn("Can`t find title whith ID = {}", questId);
        return false;
    }
    AssembleStringToBuffer(Expanded(*title), buffer, questData_);
    return true;
}

std::string QuestFileReader::GetRecordText(const std::string_view &questID, const std::string_view &textID,
                                           const std::string_view &userData)
{
    // an absent record is an answer: the scripts ask for optional ones (a quest's call to action)
    const auto *text = texts_.Record(questID, textID);
    if (!text)
        return {};

    curQuestID_ = "";
    questData_.clear();
    FillUserDataList((char *)userData.data(), questData_);

    std::string buffer;
    AssembleStringToBuffer(Expanded(*text), buffer, questData_);

    return buffer;
}

bool QuestFileReader::AssembleStringToBuffer(const std::string_view &src, std::string &buffer,
                                             const std::vector<UserData> &userData)
{
    if (src.empty())
        return false;

    buffer.clear();

    for (auto it = src.cbegin(), textStart = src.cbegin(); it != src.cend();)
    {
        auto [insertID, patternStart] = ReadUserDataID(src, it);
        buffer.insert(buffer.cend(), textStart, patternStart); ///< Insert all text before pattern into a buffer

        textStart = it;

        if (patternStart == it) ///< Found an incorrect pattern or EOF
            continue;

        std::string insertStr = GetInsertStringByID(insertID, userData);
        buffer += insertStr;
    }

    buffer.push_back(0); ///< Workaround for methods that work with raw char* buffer

    return true;
}

std::string QuestFileReader::GetInsertStringByID(const std::string_view &id, const std::vector<UserData> &userData)
{
    if (id.empty())
        return {};

    for (auto &data : userData)
        if (data.id == id)
            return data.str;

    return {};
}

void QuestFileReader::ReadUserData(const std::string_view &questID, int32_t recordIndex)
{
    if (curQuestID_ == questID)
        return; // already set for this quest

    curQuestID_ = questID;
    questData_.clear();

    if (questID.empty())
        return;

    auto *vdata = core.Event("evntQuestUserData", "sl", questID.data(), recordIndex);
    if (!vdata)
        return;

    auto *const str = vdata->GetString();
    if (!str || str[0] == 0)
        return;

    FillUserDataList(str, questData_);
}

void QuestFileReader::FillUserDataList(const std::string_view &strData, std::vector<UserData> &userData)
{
    if (strData.empty())
        return;

    std::string_view currentID = "";
    for (auto it = strData.cbegin(), textStart = strData.cbegin(); it != strData.cend();)
    {
        auto [userDataID, patternStart] = ReadUserDataID(strData, it);

        if (!currentID.empty())
            userData.emplace_back(std::string(currentID), std::string(textStart, patternStart));

        currentID = userDataID;
        textStart = it; ///< 'it' points to symbol right after pattern, here is the place where text starts
    }
}

void QuestFileReader::SetQuestTextFileName(const std::string_view &fileName)
{
    if (fileName.empty())
        return;

    // check for already included:
    for (auto &questFileName : questFileNames_)
        if (questFileName == fileName)
            return;

    questFileNames_.push_back(std::string(fileName));

    /// Open file
    auto fileS = fio->_CreateFile(fileName.data(), std::ios::binary | std::ios::in);
    if (!fileS.is_open())
    {
        core.Trace("WARNING! Can`t open quest log file %s", std::string(fileName).c_str());
        return;
    }

    /// Obtain file size
    const uint32_t filesize = fio->_GetFileSize(fileName.data());
    if (filesize == 0)
    {
        core.Trace("Empty quest log file %s", std::string(fileName).c_str());
        fio->_CloseFile(fileS);
        return;
    }

    /// Create a buffer
    std::string buffer(filesize, '\0');
    Assert(!buffer.empty());

    const bool read = fio->_ReadFile(fileS, buffer.data(), filesize);
    fio->_CloseFile(fileS);
    if (!read)
    {
        core.Trace("Can`t read quest log file: %s", std::string(fileName).c_str());
        return;
    }

    for (const auto &problem : texts_.Add(fileName, buffer))
        spdlog::warn("Quest book: {}", problem);
}

} // namespace storm
