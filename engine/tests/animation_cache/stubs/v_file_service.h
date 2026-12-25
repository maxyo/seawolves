#pragma once

// Only the platform IO boundary is replaced. Production animation loading,
// reference counting, frame stepping, bones, cache lookup and eviction run intact.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>

class INIFILE
{
  public:
    bool ReadString(const char *, const char *key, char *out, size_t size, const char *)
    {
        if (std::strcmp(key, "animation") != 0)
            return false;
        std::snprintf(out, size, "%s", "fixture.an");
        return true;
    }
    bool ReadStringNext(const char *, const char *, char *, size_t)
    {
        return false;
    }
    bool GetSectionName(char *, size_t)
    {
        return false;
    }
    bool GetSectionNameNext(char *, size_t)
    {
        return false;
    }
    int GetInt(const char *, const char *, int fallback)
    {
        return fallback;
    }
    float GetFloat(const char *, const char *, float fallback)
    {
        return fallback;
    }
};

struct TestFiles
{
    std::string fixture;
    unsigned iniReads = 0;
    unsigned animationReads = 0;
    std::unique_ptr<INIFILE> OpenIniFile(const char *)
    {
        ++iniReads;
        return std::make_unique<INIFILE>();
    }
    bool LoadFile(const char *, char **data, uint32_t *size)
    {
        ++animationReads;
        std::ifstream file(fixture, std::ios::binary | std::ios::ate);
        *size = static_cast<uint32_t>(file.tellg());
        *data = new char[*size];
        return static_cast<bool>(file.seekg(0).read(*data, *size));
    }
};

extern TestFiles *fio;
