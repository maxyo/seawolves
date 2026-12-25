#pragma once

// The file service boundary of MapZipper (src/libs/island/src/map_zipper.cpp): game files are plain files here,
// with the production contract that a failed read or write returns false.
#include <fstream>
#include <string>

struct TestFiles
{
    std::string root;
    std::string ConvertPathResource(const char *name)
    {
        return root + "/" + name;
    }
    bool _WriteFile(std::fstream &file, const void *data, std::streamsize size)
    {
        return static_cast<bool>(file.write(static_cast<const char *>(data), size));
    }
    void _CloseFile(std::fstream &file)
    {
        if (file.is_open())
            file.close();
    }
};

extern TestFiles *fio;
