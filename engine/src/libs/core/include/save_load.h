#pragma once

#include <cstring>
#include <string>
#include <type_traits>
#include <utility>

#include "core.h"
#include "hex.hpp"

// The state of the sea's native modules (ships, cannons, balls, cameras) in the game's save: bytes the modules write
// and read in one order, kept by the scripts as a text (oSeaSave.save). A save is untrusted: reading past its end or
// a structure of another size is said once, and everything read from there on is zero.
class CSaveLoad
{
  private:
    std::string bytes_;
    size_t at_ = 0;
    bool saving_ = false, broken_ = false;

    static ATTRIBUTES *Holder()
    {
        auto *pV = core.Event("SeaLoad_GetPointer", "sl", "seasave", -1);
        return pV ? pV->GetAClass() : nullptr;
    }

    void Broken(const std::string &problem)
    {
        if (!broken_)
            core.Trace("ERROR: the sea's saved state is damaged at byte %zu of %zu: %s", at_, bytes_.size(),
                       problem.c_str());
        broken_ = true;
        at_ = bytes_.size();
    }

  public:
    ~CSaveLoad()
    {
        if (!saving_)
            return;
        if (auto *holder = Holder())
            holder->SetAttribute("save", storm::ToSizedHex(bytes_).c_str());
    }

    void CreateWrite()
    {
        saving_ = true;
    }

    void CreateLoad()
    {
        const auto *holder = Holder();
        const char *text = nullptr;
        if (holder)
            text = holder->GetAttribute("save");
        if (auto bytes = storm::FromSizedHex(text ? text : ""))
            bytes_ = std::move(*bytes);
        else
            Broken(text ? "its text is not one" : "there is none");
    }

    void Write(const void *pBuffer, uint32_t dwSize)
    {
        bytes_.append(static_cast<const char *>(pBuffer), dwSize);
    }

    void Read(void *pBuffer, uint32_t dwSize)
    {
        if (dwSize > bytes_.size() - at_)
            Broken("it ends inside " + std::to_string(dwSize) + " bytes");
        if (broken_)
        {
            memset(pBuffer, 0, dwSize);
            return;
        }
        memcpy(pBuffer, bytes_.data() + at_, dwSize);
        at_ += dwSize;
    }

    void SaveDword(uint32_t dwValue)
    {
        Write(&dwValue, sizeof(dwValue));
    }

    void SaveQword(uint64_t dwValue)
    {
        Write(&dwValue, sizeof(dwValue));
    }

    void SaveFloat(float fValue)
    {
        Write(&fValue, sizeof(fValue));
    }

    void SaveLong(int32_t iValue)
    {
        Write(&iValue, sizeof(iValue));
    }

    void SaveString(const std::string &str)
    {
        if (str.size())
        {
            const uint32_t dwLen = str.size() + 1;
            SaveDword(dwLen);
            Write(str.c_str(), dwLen);
        }
        else
        {
            const uint32_t dwLen = 0;
            SaveDword(dwLen);
        }
    }

    void SaveVector(const glm::vec3 &vVector)
    {
        Write((void *)&vVector, sizeof(vVector));
    }

    void SaveBuffer(const char *pBuffer, uint32_t dwSize)
    {
        SaveDword(dwSize);
        Write((void *)pBuffer, dwSize);
    }

    void SaveAPointer(const char *pStr, ATTRIBUTES *pAttribute)
    {
        int32_t iIndex = -1;
        if (pAttribute)
        {
            iIndex = static_cast<int32_t>(pAttribute->GetAttributeAsDword("index", -1));
        }
        SaveLong(iIndex);
        SaveString(pStr);
    }


    uint32_t LoadDword()
    {
        uint32_t dwValue;
        Read(&dwValue, sizeof(dwValue));
        return dwValue;
    }

    uint64_t LoadQword()
    {
        uint64_t qwValue;
        Read(&qwValue, sizeof(qwValue));
        return qwValue;
    }

    float LoadFloat()
    {
        float fValue;
        Read(&fValue, sizeof(fValue));
        return fValue;
    }

    int32_t LoadLong()
    {
        int32_t iValue;
        Read(&iValue, sizeof(iValue));
        return iValue;
    }

    std::string LoadString()
    {
        std::string str(LoadCount(), '\0');
        Read(str.data(), static_cast<uint32_t>(str.size()));
        return str.c_str(); // up to its zero
    }

    glm::vec3 LoadVector()
    {
        glm::vec3 v;
        Read(&v, sizeof(v));
        return v;
    }

    // How many bytes, or things of at least a byte, follow: no more than are left.
    uint32_t LoadCount()
    {
        const uint32_t size = LoadDword();
        if (size <= bytes_.size() - at_)
            return size;
        Broken("it ends inside " + std::to_string(size) + " bytes");
        return 0;
    }

    // A buffer of `size` bytes; false, passing over it, when it is of another size.
    bool LoadBuffer(void *pBuffer, size_t size)
    {
        const uint32_t stored = LoadCount();
        if (stored != size)
        {
            at_ += stored;
            return false;
        }
        Read(pBuffer, stored);
        return true;
    }

    template <typename T> void Load2Buffer(T *pBuffer)
    {
        static_assert(std::is_trivially_copyable_v<T>, "Load2Buffer is only available for trivially copyable types.");
        if (const uint32_t size = LoadDword(); !broken_ && size != sizeof(T))
            Broken("a structure of " + std::to_string(size) + " bytes where " + std::to_string(sizeof(T)) + " belong");
        Read(pBuffer, sizeof(T));
    }

    ATTRIBUTES *LoadAPointer(const char *pStr)
    {
        const auto iIndex = LoadLong();
        const auto str = LoadString();
        if (str == "character" && iIndex < 0)
            return nullptr;
        auto *pV = core.Event("SeaLoad_GetPointer", "sl", pStr, iIndex);
        return (pV) ? pV->GetAClass() : nullptr;
    }
};
