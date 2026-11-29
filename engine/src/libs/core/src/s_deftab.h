#pragma once

#include "data.h"
#include <bit>
#include <vector>

// when segment_id is INVALID_SEGMENT_ID, variable segment is unloaded
// and variable value and type undefined

#define DEF_BUFFER_BLOCK_SIZE 1024
#define INVALID_DEF_CODE 0xffffffff
#define INVALID_SEGMENT_ID 0xffffffff

struct DEFINFO
{
    char *name;
    uint32_t segment_id;
    uint32_t hash;
    // STRING: the text (owned); NUMBER: an int64_t; FLOAT_NUMBER: a double's bits. A narrow number model keeps the
    // values within int32 and float32 (ParseIntLiteral, ParseFloatLiteral).
    uintptr_t data4b;
    uint32_t deftype;

    [[nodiscard]] int64_t Int() const
    {
        return static_cast<int64_t>(data4b);
    }
    [[nodiscard]] double Float() const
    {
        return std::bit_cast<double>(static_cast<uint64_t>(data4b));
    }
    void SetInt(int64_t value)
    {
        data4b = static_cast<uintptr_t>(value);
    }
    void SetFloat(double value)
    {
        data4b = static_cast<uintptr_t>(std::bit_cast<uint64_t>(value));
    }
};
static_assert(sizeof(uintptr_t) == sizeof(int64_t), "a define holds an int64_t or a double in data4b");

#define DTHASHT_SIZE 256

struct DTHASHLINE
{
    DTHASHLINE()
    {
        nNumElements = 0;
    };
    uint32_t nNumElements;
    std::vector<uint32_t> pElements;
};

class S_DEFTAB
{
    uint32_t Buffer_size;
    uint32_t Def_num;
    std::vector<DEFINFO> pTable;
    DTHASHLINE HashLine[DTHASHT_SIZE];

  public:
    S_DEFTAB();
    ~S_DEFTAB();

    uint32_t GetDefNum()
    {
        return Def_num;
    };
    uint32_t AddDef(DEFINFO &di);
    bool GetDef(DEFINFO &di, uint32_t def_code);
    uint32_t MakeHashValue(const char *string);
    void Release();
    void InvalidateBySegmentID(uint32_t segment_id);
    uint32_t FindDef(const char *def_name);
    void UpdateHashTable(uint32_t code, uint32_t hash, bool in);
};
