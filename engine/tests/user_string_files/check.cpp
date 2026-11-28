#include "user_string_files.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

#include <catch2/catch.hpp>

using storm::strings::UserStringFiles;

namespace
{
// A language: file name -> rows; every load is counted.
struct Disk
{
    std::map<std::string, UserStringFiles::Rows> files;
    std::map<std::string, int> reads;
    UserStringFiles::Loader Loader()
    {
        return [this](const std::string &name) -> std::optional<UserStringFiles::Rows> {
            ++reads[name];
            const auto found = files.find(name);
            if (found == files.end())
                return {};
            return found->second;
        };
    }
};

bool Is(const char *text, const char *expected)
{
    return text && std::strcmp(text, expected) == 0;
}
} // namespace

TEST_CASE("user_string_files")
{
    Disk ru;
    ru.files["ItemsDescribe.txt"] = {
        {"blade1", "Сабля"}, {"BLADE1", "second of the same name"}, {"dagger", "Кинжал"}};
    ru.files["AbilityDescribe.txt"] = {{"Sliding", "Скольжение"}};
    UserStringFiles files(2);
    const auto load = ru.Loader();

    // Open, translate (case-insensitive, first of a name wins), close.
    const int32_t items = files.Open("ItemsDescribe.txt", load);
    CHECK(items == 0);                                    // first file gets id 0
    CHECK(Is(files.Translate(items, "Blade1"), "Сабля")); // case-insensitive lookup, first row of a name
    CHECK(files.Translate(items, "missing") == nullptr);  // unknown name
    // Reference counting: a second open shares the id, one close keeps it open.
    CHECK(files.Open("itemsdescribe.TXT", load) == items); // file names compare case-insensitively
    files.Close(items);
    CHECK(Is(files.Translate(items, "blade1"), "Сабля")); // still open after one of two closes
    files.Close(items);
    CHECK(files.Translate(items, "blade1") == nullptr); // a closed id translates nothing
    files.Close(items);                                 // closing a closed id is harmless
    // The per-frame pattern: open, read, close, many times: one disk read.
    for (int i = 0; i < 100; ++i)
    {
        const int32_t id = files.Open("ItemsDescribe.txt", load);
        CHECK(id == items);                                // a kept file reopens under its old id
        CHECK(Is(files.Translate(id, "blade1"), "Сабля")); // kept file translates
        files.Close(id);
    }
    CHECK(ru.reads["ItemsDescribe.txt"] == 1); // reopening a closed file does not read it again
    // A kept closed file still holds its id: a new file gets the next one.
    const int32_t ability = files.Open("AbilityDescribe.txt", load);
    CHECK(ability == 1); // kept file keeps its id reserved
    // A file that does not exist: -1, and it is retried on the next open (nothing cached).
    CHECK(files.Open("Nope.txt", load) == -1);                                // missing file
    CHECK((files.Open("Nope.txt", load) == -1 && ru.reads["Nope.txt"] == 2)); // a missing file is not cached

    // Only `keepClosed` closed files stay: the least recently closed goes first.
    ru.files["A.txt"] = {{"a", "1"}};
    ru.files["B.txt"] = {{"b", "2"}};
    files.Close(ability);                   // closed: Items (older), Ability
    files.Close(files.Open("A.txt", load)); // three closed: Items is dropped
    CHECK((files.Open("AbilityDescribe.txt", load) == ability &&
           ru.reads["AbilityDescribe.txt"] == 1)); // recent closed kept
    files.Close(ability);
    files.Open("ItemsDescribe.txt", load);
    CHECK(ru.reads["ItemsDescribe.txt"] == 2); // oldest closed file was dropped and is read again

    // Language change: closed files are dropped, open ones re-read under the same id and count.
    Disk en;
    en.files["ItemsDescribe.txt"] = {{"blade1", "Saber"}, {"blade2", "Rapier"}};
    const int32_t itemsNow = files.Open("ItemsDescribe.txt", load); // refs 2
    const auto problems = files.Reload(en.Loader());
    CHECK(Is(files.Translate(itemsNow, "blade1"), "Saber")); // open file re-read in the new language
    CHECK((en.reads.count("A.txt") == 0 && en.reads.count("AbilityDescribe.txt") == 0)); // closed files are not re-read
    CHECK(problems.size() == 2); // new and missing names are reported
    files.Close(itemsNow);
    CHECK(Is(files.Translate(itemsNow, "blade2"), "Rapier")); // reference count survives the reload
    files.Close(itemsNow);
    CHECK(files.Translate(itemsNow, "blade1") == nullptr); // and the second close closes it
    CHECK((files.Open("ItemsDescribe.txt", en.Loader()) == itemsNow &&
           en.reads["ItemsDescribe.txt"] == 1)); // the re-read file is kept after its close
    files.Close(itemsNow);
    // An open file that does not exist in the new language is closed and reported.
    const int32_t b = files.Open("B.txt", load);
    Disk empty;
    const auto lost = files.Reload(empty.Loader());
    CHECK((lost.size() == 1 && files.Translate(b, "b") == nullptr)); // file missing in the new language is closed

    std::puts("PASS user string files: one read per file, ids and reference counts kept, reload on language change");
}

TEST_CASE("named_texts")
{
    using storm::strings::ParseNamedTexts;
    // Invented file: one-line and multi-line blocks, a comment, a blank text, CRLF.
    const auto good = ParseNamedTexts("; a comment\r\n"
                                      "Sword {A sword}\r\n"
                                      "Map.1\r\n"
                                      "{\r\n"
                                      "First line\r\n"
                                      "second line\r\n"
                                      "}\r\n"
                                      "Space { }\r\n");
    REQUIRE(good.entries.size() == 3);
    CHECK(good.problems.empty());
    CHECK((good.entries[0].name == "Sword" && good.entries[0].text == "A sword" && good.entries[0].line == 2));
    CHECK((good.entries[1].name == "Map.1" && good.entries[1].text == "First line\r\nsecond line" &&
           good.entries[1].line == 3)); // the name on its own line, the text trimmed, inner breaks kept
    CHECK(good.entries[2].text == " "); // a blank text stays one blank

    // Malformed: a stray line before a name, a block without a name, an unclosed block, each with its line.
    const auto stray = ParseNamedTexts("A {1}\nleft over\nB\n{2}\n");
    REQUIRE(stray.problems.size() == 1);
    CHECK((stray.problems[0].line == 2 && stray.entries.size() == 2 && stray.entries[1].name == "B"));
    const auto nameless = ParseNamedTexts("A {1}\n\n{2}\n");
    CHECK((nameless.entries.size() == 1 && nameless.problems.size() == 1 && nameless.problems[0].line == 3));
    const auto open = ParseNamedTexts("A {1}\nB\n{2\n");
    CHECK((open.entries.size() == 1 && open.problems.size() == 1 && open.problems[0].line == 3));
    const auto tail = ParseNamedTexts("A {1}\nB\n");
    CHECK((tail.entries.size() == 1 && tail.problems.size() == 1 && tail.problems[0].line == 2));
}
