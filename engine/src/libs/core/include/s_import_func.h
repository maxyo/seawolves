#pragma once

#include <cstdint>

enum FuncResult : uint32_t
{
    IFUNCRESULT_OK = 0U,
    IFUNCRESULT_FAILED = 0xffffffffU
};

#define INVALID_FUNCHANDLE 0xffffffffU

#include <cstdint>

class VS_STACK;
using SIMPORTFUNC = uint32_t (*)(VS_STACK *);

struct IFUNCINFO
{
    IFUNCINFO() : nArguments(0)
    {
        pFuncName = nullptr;
        pReturnValueName = nullptr;
        pFuncAddress = nullptr;
        pDeclFileName = nullptr;
        nDeclLine = 0;
    };
    const char *pFuncName;
    const char *pReturnValueName;
    uint32_t nArguments;
    SIMPORTFUNC pFuncAddress;
    const char *pDeclFileName;
    uint32_t nDeclLine;
    // The native reads none of its arguments: it takes the count its script declaration has (builds of a game
    // declare it with different parameters) and the call drops them before the native runs; nArguments is unused.
    bool bDeclaredArguments{};
    // Runs instead of pFuncAddress, with the arguments dropped, for scripts that declare the native with another
    // number of arguments than nArguments. Without it such a declaration is an error.
    SIMPORTFUNC pOtherDeclaration{};
};
