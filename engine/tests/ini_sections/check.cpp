// The engine's ini files (src/libs/core/src/ifs.cpp): a section is found by its name in any case, the first of two,
// and the names stay right while sections come and go and the file is read again.
#include "core_fake.hpp"
#include "ifs.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>

#include <catch2/catch.hpp>

storm::test::FakeCore fake_core;
Core &core = fake_core;
VFILE_SERVICE *fio = nullptr; // an ini file reads through the service it is given

namespace
{
// Paths as they are; what the ini files do not use is not modelled.
class Files final : public VFILE_SERVICE
{
    [[noreturn]] static void Unmodelled()
    {
        throw std::logic_error("the check does not model this file operation");
    }

  public:
    // clang-format off
    std::string ConvertPathResource(const char *path) override { return path; }
    std::optional<std::string> ReadVirtualFile(const char *) override { return std::nullopt; }
    std::fstream _CreateFile(const char *, std::ios::openmode) override { Unmodelled(); }
    void _CloseFile(std::fstream &) override { Unmodelled(); }
    void _SetFilePointer(std::fstream &, std::streamoff, std::ios::seekdir) override { Unmodelled(); }
    bool _DeleteFile(const char *) override { Unmodelled(); }
    bool _WriteFile(std::fstream &, const void *, std::streamsize) override { Unmodelled(); }
    bool _ReadFile(std::fstream &, void *, std::streamsize) override { Unmodelled(); }
    bool _FileOrDirectoryExists(const char *) override { Unmodelled(); }
    std::vector<std::string> _GetPathsOrFilenamesByMask(const char *, const char *, bool, bool, bool, bool) override { Unmodelled(); }
    std::vector<std::filesystem::path> _GetFsPathsByMask(const char *, const char *, bool, bool, bool, bool) override { Unmodelled(); }
    std::time_t _ToTimeT(std::filesystem::file_time_type) override { Unmodelled(); }
    std::filesystem::file_time_type _GetLastWriteTime(const char *) override { Unmodelled(); }
    void _FlushFileBuffers(std::fstream &) override { Unmodelled(); }
    std::string _GetCurrentDirectory() override { Unmodelled(); }
    std::string _GetExecutableDirectory() override { Unmodelled(); }
    std::uintmax_t _GetFileSize(const char *) override { Unmodelled(); }
    void _SetCurrentDirectory(const char *) override { Unmodelled(); }
    bool _CreateDirectory(const char *) override { Unmodelled(); }
    std::uintmax_t _RemoveDirectory(const char *) override { Unmodelled(); }
    bool LoadFile(const char *, char **, uint32_t *) override { Unmodelled(); }
    std::unique_ptr<INIFILE> CreateIniFile(const char *, bool) override { Unmodelled(); }
    std::unique_ptr<INIFILE> OpenIniFile(const char *) override { Unmodelled(); }
    std::unique_ptr<INIFILE> OpenIniText(const char *, std::string) override { Unmodelled(); }
    void ScanResourcePaths() override { Unmodelled(); }
    uint64_t GetPathFingerprint(const std::filesystem::path &) override { Unmodelled(); }
    // clang-format on
};

int Value(IFS &ini, const char *section)
{
    SEARCH_DATA search{};
    return ini.GetInt(&search, section, "key", -1);
}
} // namespace

TEST_CASE("a section is found by its name while sections come and go")
{
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "ini_sections.ini";
    std::ofstream(file) << "key = 1\n[Foam_1]\nkey = 2\n[foam_2]\nkey = 3\n[FOAM_1]\nkey = 4\n";
    Files files;
    IFS ini(&files);
    REQUIRE(ini.LoadFile(file.string().c_str()));
    CHECK(Value(ini, nullptr) == 1);  // the keys before any section
    CHECK(Value(ini, "foam_1") == 2); // the first of two of one name
    CHECK(Value(ini, "FOAM_2") == 3);
    CHECK(Value(ini, "foam_3") == -1);
    ini.DeleteSection("foam_1");
    CHECK(Value(ini, "foam_1") == 4); // the second one is the first now
    ini.WriteLong("foam_3", "key", 5);
    CHECK(Value(ini, "Foam_3") == 5);
    std::ofstream(file) << "[foam_2]\nkey = 6\n";
    REQUIRE(ini.Reload());
    CHECK(Value(ini, "foam_2") == 6);
    CHECK(Value(ini, "foam_1") == -1);
    CHECK(Value(ini, nullptr) == -1);
}
