#include "token.h"

#include <cctype>
#include <charconv>
#include <cstdio>
#include <string>
#include <string_view>

#include "utf8.h"
#include "string_compare.hpp"
#include "debug-trap.h"

namespace
{
// A backtick literal's text with C escapes processed, as Caribbean Legend's lexer: \a \b \f \n \r \t \v \\ \` \?,
// \xHH (a byte), \uXXXX and \UXXXXXXXX (UTF-8); another escaped character is itself. A numeric escape takes its full
// width (its number ends at a character that is no hex digit, and is 0 without digits); one that the closing quote
// cuts ends the text there.
std::string BacktickText(std::string_view raw)
{
    std::string text;
    for (size_t at = 0; at < raw.size();)
    {
        if (raw[at] != '\\')
        {
            text += raw[at++];
            continue;
        }
        if (at + 1 >= raw.size())
            break;
        const char escaped = raw[at + 1];
        const size_t digits = escaped == 'x' ? 2 : escaped == 'u' ? 4 : escaped == 'U' ? 8 : 0;
        if (digits)
        {
            if (at + 1 + digits >= raw.size())
                break;
            uint32_t value = 0;
            std::from_chars(raw.data() + at + 2, raw.data() + at + 2 + digits, value, 16);
            if (escaped == 'x')
                text += static_cast<char>(value);
            else
            {
                char utf8[5];
                text.append(utf8, utf8::CodepointToUtf8(utf8, value));
            }
            at += 2 + digits;
            continue;
        }
        switch (escaped)
        {
        case 'a': text += '\a'; break;
        case 'b': text += '\b'; break;
        case 'f': text += '\f'; break;
        case 'n': text += '\n'; break;
        case 'r': text += '\r'; break;
        case 't': text += '\t'; break;
        case 'v': text += '\v'; break;
        default: text += escaped; break;
        }
        at += 2;
    }
    return text;
}
} // namespace

#define DISCARD_DATABUFFER                                                                                             \
    {                                                                                                                  \
        if (pTokenData)                                                                                                \
            pTokenData[0] = 0;                                                                                         \
    }
#define INVALID_ARG_DCHARS 32
const char *TokenTypeName[] = { // in S_TOKEN_TYPE order
    "END_OF_PROGRAMM",
    "INVALID_TOKEN",
    "UNKNOWN",
    "WHITESPACE",
    "COMMENT",
    "INCLIDE_FILE",
    "integer",
    "float",
    "string",
    "object",
    "reference",
    "attribute reference",
    "pointer",
    "BLOCK_IN",
    "BLOCK_OUT",
    "NUMBER",
    "STRING",
    "FLOAT_NUMBER",
    "SEPARATOR",
    "FUNCTION_RETURN",
    "FUNCTION_RETURN_VOID",
    "FOR_BLOCK",
    "IF_BLOCK",
    "WHILE_BLOCK",
    "CONTINUE_COMMAND",
    "BREAK_COMMAND",
    "GOTO_COMMAND",
    "LABEL",
    "VOID",
    "SWITCH_COMMAND",
    "CASE_COMMAND",
    "DEFINE_COMMAND",
    "MAKEREF_COMMAND",
    "MAKEAREF_COMMAND",
    "OPEN_BRACKET",
    "CLOSE_BRACKET",
    "SQUARE_OPEN_BRACKET",
    "SQUARE_CLOSE_BRACKET",
    "OP_EQUAL",
    "OP_BOOL_EQUAL",
    "OP_GREATER",
    "OP_GREATER_OR_EQUAL",
    "OP_LESSER",
    "OP_LESSER_OR_EQUAL",
    "OP_NOT_EQUAL",
    "OP_MINUS",
    "OP_PLUS",
    "OP_MULTIPLY",
    "OP_DIVIDE",
    "OP_POWER",
    "OP_MODUL",
    "OP_INC",
    "OP_DEC",
    "OP_NEG",
    "LINE_COMMENT",
    "COMMA",
    "DOT",
    "AND",
    "CALL_FUNCTION",
    "DEBUG_FILE_NAME",
    "DEBUG_LINE_CODE",
    "DEBUG_LINEFEED",
    "VARIABLE",
    "LOCAL_VARIABLE",
    "EXTERN",
    "ACCESS_WORD",
    "ACCESS_VAR",
    "STACK_ALLOC",
    "STACK_PUSH",
    "STACK_POP",
    "STACK_READ",
    "STACK_WRITE",
    "STACK_WRITE_BXINDEX",
    "STACK_COMPARE",
    "AX",
    "BX",
    "EX",
    "AP",
    "STACK_TOP",
    "AP_VALUE",
    "MOVE",
    "MOVEAP",
    "MOVEAP_BXINDEX",
    "ADVANCE_AP",
    "ARRAY_INDEX",
    "EXPRESSION_END",
    "JUMP",
    "JUMP_Z",
    "JUMP_NZ",
    "PROCESS_EXPRESSION",
    "PUSH_EXPRESULT",
    "POP_EXPRESULT",
    "POP_VOID",
    "OP_BOOL_AND",
    "OP_BOOL_OR",
    "ELSE_BLOCK",
    "TRUE_CONST",
    "FALSE_CONST",
    "OP_BOOL_NEG",
    "ACCESS_WORD_CODE",
    "EVENT_HANDLER",
    "OP_INCADD",
    "OP_DECADD",
    "OP_MULTIPLYEQ",
    "OP_DIVIDEEQ",
    "IMPORT",
    "INCLUDE_LIBRIARY",
    "CALL",
    "SETREF",
    "SETREF_BXINDEX",
    "OP_SPLUS",
    "OP_SMINUS",
    "OP_BOOL_CONVERT",
    "OP_REF_CONVERT",
    "OP_COMPARE_AND_SET",
    "LEFT_OPERAND",
    "STACK_POP_VOID",
    "DEFINE_VAL",
    "ARGS_NUM",
    "HOLD_COMPILATION",
    "SETAREF",
    "VERIFY_AP",
    "POP_NZ",
    "LEFTOP_INDEX",
    "PUSH_OBJID",
    "PUSH_OBJID_BXINDEX",
    "OP_QUESTION",
    "OP_BIT_OR",
    "OP_BIT_AND",
    "OP_BIT_NOT",
    "OP_SHL",
    "OP_SHR",
    "OP_OREQ",
    "OP_ANDEQ",
    "OP_ARROW",
    "OP_COLON_EQUAL",
    "OP_SIZEOF",
    "OP_DOLLAR",
    "function reference",
    "SET_ARRAY_SIZE",
    "OP_CAST",
    "PUSH_NULL",
    "OP_IS_NULL",
    "OP_TYPEID",
    "PUSH_AP",
    "ATTR_DEFAULT",
    "ADVANCE_AP_QUIET",
    "OP_IN",
    "OP_SIZEOF_REF",
    "RESIZE_ARRAY",
    "CALL_METHOD",
    "OBJ_NEW",
    "OBJ_SET",
    "RANGE_NEXT",
    "OP_SLICE",
    "ARRAY_BUILD",
    "ADVANCE_AP_EXPR",
    "ACCESS_EXPR",
    "ATTR_PARENT",
    "ATTR_DELETE",
    "AP_CHILD",
    "CALL_NAMED",
    "NEW_ARRAY",
    "STACK_INDEX",
    "LEFTOP_SUBINDEX",
    "AP_FROM_STACK",
    "OP_IS_TYPE",
    "MOVEAP_QUIET",
    "MOVE_HOLD",

};

static_assert(sizeof(TokenTypeName) / sizeof(TokenTypeName[0]) == TOKEN_TYPES_COUNT);

struct S_KEYWORD
{
    S_TOKEN_TYPE type;
    const char *name;
};

S_KEYWORD Keywords[] = {
    HOLD_COMPILATION,
    "#hold",
    INCLIDE_FILE,
    "#include",
    EVENT_HANDLER,
    "#event_handler",
    INCLUDE_LIBRIARY,
    "#libriary",
    VAR_INTEGER,
    "int",
    VAR_PTR,
    "ptr",
    VAR_FLOAT,
    "float",
    VAR_STRING,
    "string",
    VAR_OBJECT,
    "object",
    VAR_REFERENCE,
    "ref",
    VAR_AREFERENCE,
    "aref",
    BLOCK_IN,
    "{",
    BLOCK_OUT,
    "}",
    SEPARATOR,
    ";",
    FUNCTION_RETURN,
    "return",
    //    FUNCTION_RETURN_VOID,"return",
    FOR_BLOCK,
    "for",
    IF_BLOCK,
    "if",
    WHILE_BLOCK,
    "while",
    CONTINUE_COMMAND,
    "continue",
    BREAK_COMMAND,
    "break",
    GOTO_COMMAND,
    "goto",
    LABEL,
    ":",
    TVOID,
    "void",
    SWITCH_COMMAND,
    "switch",
    CASE_COMMAND,
    "case",
    DEFINE_COMMAND,
    "#define",
    MAKEREF_COMMAND,
    "makeref",
    MAKEAREF_COMMAND,
    "makearef",
    OPEN_BRACKET,
    "(",
    CLOSE_BRACKET,
    ")",
    SQUARE_OPEN_BRACKET,
    "[",
    SQUARE_CLOSE_BRACKET,
    "]",
    OP_EQUAL,
    "=",
    OP_BOOL_EQUAL,
    "==",
    OP_GREATER,
    ">",
    OP_GREATER_OR_EQUAL,
    ">=",
    OP_LESSER,
    "<",
    OP_LESSER_OR_EQUAL,
    "<=",
    OP_NOT_EQUAL,
    "!=",
    OP_INCADD,
    "+=",
    OP_DECADD,
    "-=",
    OP_MULTIPLYEQ,
    "*=",
    OP_DIVIDEEQ,
    "/=",
    OP_MINUS,
    "-",
    OP_PLUS,
    "+",
    OP_MULTIPLY,
    "*",
    OP_DIVIDE,
    "/",
    OP_POWER,
    "^",
    OP_MODUL,
    "%",
    OP_INC,
    "++",
    OP_DEC,
    "--",
    LINE_COMMENT,
    "//",
    LINE_COMMENT,
    "#ifndef",
    LINE_COMMENT,
    "#endif",
    COMMA,
    ",",
    DOT,
    ".",
    OP_BOOL_AND,
    "&&",
    OP_BOOL_OR,
    "||",
    AND,
    "&",
    DEBUG_FILE_NAME,
    "#file",
    EXTERN,
    "extern",
    ELSE_BLOCK,
    "else",
    VAR_INTEGER,
    "bool",
    TRUE_CONST,
    "true",
    FALSE_CONST,
    "false",
    OP_BOOL_NEG,
    "!",
    IMPORT,
    "native",
    IMPORT,
    "lua", // CL: functions implemented in Lua, called like natives
    CALL,
    "call",
    OP_QUESTION,
    "?",
    OP_BIT_OR,
    "|",
    OP_OREQ,
    "|=",
    OP_ANDEQ,
    "&=",
    OP_BIT_NOT,
    "~",
    OP_SHL,
    "<<",
    OP_SHR,
    ">>",
    OP_ARROW,
    "->",
    OP_COLON_EQUAL,
    ":=",
    OP_SIZEOF,
    "@",
    OP_DOLLAR,
    "$",
    VAR_INTEGER,
    "uint",
    VAR_STRING,
    "kstring",
    VAR_FREF,
    "fref",
};

TOKEN::TOKEN()
{
    pTokenData = nullptr;
    eTokenType = UNKNOWN;
    TokenDataBufferSize = 0;
    ProgramStepsNum = 0;
    Program = nullptr;
    ProgramBase = nullptr;
    Lines_in_token = 0;

    InitializeHashTable();
}

void TOKEN::Release()
{
    for (uint32_t n = 0; n < TOKENHASHTABLE_SIZE; n++)
    {
        if (KeywordsHash[n].pIndex)
            free(KeywordsHash[n].pIndex);
        KeywordsHash[n].pIndex = nullptr;
    }
}

TOKEN::~TOKEN()
{
    Reset();
}

void TOKEN::SetProgram(char *pProgramBase, char *pProgramControl)
{
    Program = pProgramControl;
    ProgramBase = pProgramBase;
    std::ranges::fill(ProgramSteps, std::ptrdiff_t{});
    ProgramStepsNum = 0;
    unclosed_ = nullptr;
}

void TOKEN::SetProgramControl(char *pProgramControl)
{
    Program = pProgramControl;
    ProgramStepsNum = 0; // the cached steps lie elsewhere: StepBack must not use them
}

char *TOKEN::GetProgramControl()
{
    return Program;
}

void TOKEN::Reset()
{
    delete[] pTokenData;
    pTokenData = nullptr;
    eTokenType = UNKNOWN;
    TokenDataBufferSize = 0;
    std::ranges::fill(ProgramSteps, std::ptrdiff_t{});
    ProgramStepsNum = 0;
    Program = nullptr;
    ProgramBase = nullptr;
}

void TOKEN::LowCase()
{
    char *c = pTokenData;
    while (*c != '\0')
    {
        *c = static_cast<char>(std::tolower(static_cast<unsigned char>(*c)));
        ++c;
    }
}

const char *TOKEN::GetData()
{
    return pTokenData;
}

S_TOKEN_TYPE TOKEN::GetType()
{
    return eTokenType;
}

const char *TOKEN::GetTypeName(S_TOKEN_TYPE code)
{
    return TokenTypeName[code];
}

S_TOKEN_TYPE TOKEN::Get(bool bKeepData)
{
    char *pBase;
    ptrdiff_t counter;

    eTokenType = UNKNOWN;

    StartArgument(Program);
    CacheToken(Program);

    Lines_in_token = 0;
    auto sym = *Program;
    switch (sym)
    {
    case 0:
        DISCARD_DATABUFFER
        eTokenType = END_OF_PROGRAMM;
        return eTokenType;
    case ';':
        DISCARD_DATABUFFER
        eTokenType = SEPARATOR;
        Program += utf8::u8_inc(Program);
        return eTokenType;
    case '\r':
        DISCARD_DATABUFFER
        eTokenType = DEBUG_LINEFEED;
        Program += utf8::u8_inc(Program);
        if (Program[0] == '\n')
            Program += utf8::u8_inc(Program);
        return eTokenType;
    case '\n':
        DISCARD_DATABUFFER
        eTokenType = DEBUG_LINEFEED;
        Program += utf8::u8_inc(Program);
        if (Program[0] == '\r')
            Program += utf8::u8_inc(Program);
        return eTokenType;

        // commented text
    case '/':
        sym = Program[1];
        if (sym != '*')
            break;
        Program += utf8::u8_inc(Program);
        Program += utf8::u8_inc(Program);

        pBase = Program;

        // the file's terminator ends an open comment: stepping over it reads past the buffer
        for (sym = *Program; sym != 0; sym = *Program)
        {
            if (sym == '*')
            {
                sym = Program[1];
                if (sym == '/')
                {
                    SetNTokenData(pBase, Program - pBase);
                    eTokenType = COMMENT;
                    Program += utf8::u8_inc(Program);
                    Program += utf8::u8_inc(Program);
                    return eTokenType;
                }
            }
            else
            {
                switch (sym)
                {
                case '\r':
                    if (Program[1] == '\n')
                        Program += utf8::u8_inc(Program);
                    Lines_in_token++;
                    break;
                case '\n':
                    if (Program[1] == '\r')
                        Program += utf8::u8_inc(Program);
                    Lines_in_token++;
                    break;
                }
            }
            Program += utf8::u8_inc(Program);
        }
        counter = Program - pBase;
        if (counter > INVALID_ARG_DCHARS)
            counter = INVALID_ARG_DCHARS;
        SetNTokenData(pBase, counter);
        unclosed_ = "comment";
        eTokenType = INVALID_TOKEN;
        return eTokenType;
    case '"':
    case '`': { // CL also quotes strings with backticks, and only those take escapes
        const char quote = sym;
        Program += utf8::u8_inc(Program);
        pBase = Program;
        // the file's terminator ends an open literal, as an open comment
        for (sym = *Program; sym != 0; sym = *Program)
        {
            if (sym == quote)
            {
                if (quote == '`')
                {
                    const auto text = BacktickText({pBase, static_cast<size_t>(Program - pBase)});
                    SetNTokenData(text.data(), static_cast<std::ptrdiff_t>(text.size()));
                }
                else
                    SetNTokenData(pBase, Program - pBase);
                eTokenType = STRING;
                Program += utf8::u8_inc(Program);
                return eTokenType;
            }
            if (sym == '\\' && quote == '`' && Program[1] != 0)
                Program += utf8::u8_inc(Program);
            Program += utf8::u8_inc(Program);
        }
        counter = Program - pBase;
        if (counter > INVALID_ARG_DCHARS)
            counter = INVALID_ARG_DCHARS;
        SetNTokenData(pBase, counter);
        unclosed_ = "string literal";
        eTokenType = INVALID_TOKEN;
        return eTokenType;
    }
    }
    const auto stt = ProcessToken(Program, bKeepData);
    if (stt == HOLD_COMPILATION)
    {
        psnip_trap();
    }
    return stt;
}

// copy argument data to buffer and close the termination 0
int32_t TOKEN::SetTokenData(const char *pointer, bool bKeepControlSymbols)
{
    const auto Data_size = StopArgument(pointer, bKeepControlSymbols);
    if (Data_size == 0)
    {
        if (pTokenData)
            pTokenData[0] = 0;
        return 0;
    }
    if (Data_size >= TokenDataBufferSize)
    {
        delete[] pTokenData;

        pTokenData = new char[Data_size + 1];
        TokenDataBufferSize = Data_size + 1;
    }
    memcpy(pTokenData, pointer, Data_size);
    pTokenData[Data_size] = 0;
    return Data_size;
}

// copy exact nymber of argument data to buffer and close the termination 0
ptrdiff_t TOKEN::SetNTokenData(const char *pointer, ptrdiff_t Data_size)
{
    if (Data_size == 0)
    {
        pTokenData[0] = 0;
        return 0;
    }
    if (Data_size >= TokenDataBufferSize)
    {
        delete[] pTokenData;

        pTokenData = new char[Data_size + 1];
        TokenDataBufferSize = Data_size + 1;
    }
    memcpy(pTokenData, pointer, Data_size);
    pTokenData[Data_size] = 0;
    return Data_size;
}

// search throw the program code until find non significant argument character:
// SPACE,TAB,0,'\r','\n'
// return number of significant symbols
// UTF-8 no-break space (C2 A0): a blank between tokens (TEHO scripts have them)
static bool IsNoBreakSpace(const char *pointer)
{
    return static_cast<unsigned char>(pointer[0]) == 0xC2 && static_cast<unsigned char>(pointer[1]) == 0xA0;
}

int32_t TOKEN::StopArgument(const char *pointer, bool bKeepControlSymbols)
{
    int32_t size = 0;
    auto bDot = false;
    auto bOnlyDigit = true;
    do
    {
        auto sym = *pointer;

        if (sym == '.')
            bDot = true;

        if (sym == 'f')
        {
            if (size > 1)
                if (bDot && bOnlyDigit)
                {
                    size++;
                    return size;
                }
        }

        if (sym < 0x30 || sym > 0x39)
        {
            if (sym != '.')
                bOnlyDigit = false;
        }
        if (bKeepControlSymbols)
        {
            if (sym == '\t' || sym == ' ')
            {
                if (size == 0)
                    return 1;
                return size;
            }
        }
        if (static_cast<unsigned char>(sym) <= ' ' || IsNoBreakSpace(pointer)) // UTF-8 letters belong to it
            return size;
        if (sym == ';')
            return size;

        if (sym == ':' && pointer[1] == '=')
        {
            if (size == 0)
                return 2;
            return size;
        }
        if (sym == '{' || sym == '}' || sym == ':' || sym == '(' || sym == ')' || sym == '[' || sym == ']' ||
            sym == '^' || sym == '%' || sym == ',' || sym == '?' || sym == '~' || sym == '@' || sym == '$')
        {
            if (size == 0)
                return 1;
            return size;
        }

        if (sym == '*')
        {
            pointer++;
            sym = *pointer;
            switch (sym)
            {
            case '=':
                if (size == 0)
                    return 2;
                return size;
            default:
                if (size == 0)
                    return 1;
                return size;
            }
        }

        if (sym == '.')
        {
            if (size == 0)
                return 1;
            if (!bOnlyDigit)
                return size;
        }

        if (sym == '>' || sym == '<')
        {
            pointer++;
            if (*pointer == sym) // << >>
            {
                if (size == 0)
                    return 2;
                return size;
            }
            sym = *pointer;
            if (sym != '=')
            {
                if (size == 0)
                    return 1;
                return size;
            }
            if (size == 0)
                return 2;
            return size;
        }

        if (sym == '=')
        {
            pointer++;
            sym = *pointer;
            if (sym != '=')
            {
                if (size == 0)
                    return 1;
                return size;
            }
            if (size == 0)
                return 2;
            return size;
        }
        if (sym == '!')
        {
            pointer++;
            sym = *pointer;
            if (sym != '=')
            {
                if (size == 0)
                    return 1;
                return size;
            }
            if (size == 0)
                return 2;
            return size;
        }
        if (sym == '|')
        {
            pointer++;
            sym = *pointer;
            if (sym != '|' && sym != '=')
            {
                if (size == 0)
                    return 1;
                return size;
            }
            if (size == 0)
                return 2;
            return size;
        }
        if (sym == '&')
        {
            pointer++;
            sym = *pointer;
            if (sym != '&' && sym != '=')
            {
                if (size == 0)
                    return 1;
                return size;
            }
            if (size == 0)
                return 2;
            return size;
        }
        if (sym == '+')
        {
            pointer++;
            sym = *pointer;
            switch (sym)
            {
            case '=':
            case '+':
                if (size == 0)
                    return 2;
                return size;
            default:
                if (size == 0)
                    return 1;
                return size;
            }
        }
        if (sym == '-')
        {
            pointer++;
            sym = *pointer;
            switch (sym)
            {
            case '=':
            case '-':
            case '>':
                if (size == 0)
                    return 2;
                return size;
            default:
                if (size == 0)
                    return 1;
                return size;
            }
        }
        if (sym == '/')
        {
            pointer++;
            sym = *pointer;

            switch (sym)
            {
            case '/':
            case '=':
                if (size == 0)
                    return 2;
                return size;
            default:
                if (size == 0)
                    return 1;
                return size;
            }
        }

        pointer++;
        size++;
    } while (true);
}

// advance program pointer until not found significant argument symbol
void TOKEN::StartArgument(char *&pointer, bool bKeepControlSymbols)
{
    do
    {
        const auto sym = *pointer;
        if (sym == 0)
            return;
        if (sym == '\n' || sym == '\r')
            return;
        if (bKeepControlSymbols)
        {
            if (sym == '\t' || sym == ' ')
                return;
        }
        if (static_cast<unsigned char>(sym) <= ' ') // UTF-8 letters are not blanks
            pointer++;
        else if (IsNoBreakSpace(pointer))
            pointer += 2;
        else
            return;
    } while (true);
}

bool TOKEN::IsNumber(const char *pointer)
{
    if (pointer == nullptr)
        return false;
    if (pointer[0] == '0' && (pointer[1] == 'x' || pointer[1] == 'X') && std::isxdigit(static_cast<unsigned char>(pointer[2])))
    {
        size_t n = 2;
        while (std::isxdigit(static_cast<unsigned char>(pointer[n])))
            n++;
        return pointer[n] == 0 || ((pointer[n] == 'u' || pointer[n] == 'U') && pointer[n + 1] == 0);
    }
    if (pointer[0] >= '0' && pointer[0] <= '9')
    {
        size_t n = 1;
        while (pointer[n] >= '0' && pointer[n] <= '9')
            n++;
        if ((pointer[n] == 'u' || pointer[n] == 'U') && pointer[n + 1] == 0)
            return true; // unsigned literal, e.g. 2u
    }
    for (uint32_t n = 0; pointer[n]; n++)
    {
        if (pointer[n] < 0x20 && pointer[n] > 0)
            return true; // end on white space
        if (pointer[n] < 0x30 || pointer[n] > 0x39)
            return false; // not digit symbol
    }
    return true;
}

// this function can interpreted integer as float, so always check using IsNumber function
bool TOKEN::IsFloatNumber(const char *pointer)
{
    if (pointer == nullptr)
        return false;
    for (uint32_t n = 0; pointer[n]; n++)
    {
        if (pointer[n] == '.')
        {
            if (n > 0)
                continue;
        }
        if (pointer[n] < 0x20 && n > 0)
            return true; // end on white space
        if (pointer[n] < 0x30 || pointer[n] > 0x39)
            return false; // not digit symbol
    }
    return true;
}

void TOKEN::CacheToken(const char *pointer)
{
    if (ProgramStepsNum < PROGRAM_STEPS_CACHE)
    {
        ProgramSteps[ProgramStepsNum] = pointer - ProgramBase;
        ProgramStepsNum++;
        return;
    }
    for (uint32_t n = 0; n < (PROGRAM_STEPS_CACHE - 1); n++)
    {
        ProgramSteps[n] = ProgramSteps[n + 1];
    }
    ProgramSteps[PROGRAM_STEPS_CACHE - 1] = pointer - ProgramBase;
}

// set pointer to previous (processed) token, return false if no pointers in cache
bool TOKEN::StepBack()
{
    if (ProgramStepsNum == 0)
        return false;
    ProgramStepsNum--;
    Program = ProgramBase + ProgramSteps[ProgramStepsNum];
    return true;
}

static const char *SkipBlanksBack(const char *p, const char *base)
{
    while (p > base && (p[-1] == ' ' || p[-1] == '\t'))
        p--;
    return p;
}

// the word before start is 'is' (x is int, x !is aref[]): the type keyword names no variable
static bool FollowsTypeTest(const char *start, const char *base)
{
    const char *p = SkipBlanksBack(start, base);
    const auto word_char = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
    return p - base >= 2 && (p[-2] == 'i' || p[-2] == 'I') && (p[-1] == 's' || p[-1] == 'S') &&
           (p - base == 2 || !word_char(p[-3]));
}

// x$type: the type names a conversion, so what follows is never a declared name (x$aref : y, x$aref is nullptr)
static bool FollowsConversion(const char *start, const char *base)
{
    const char *p = SkipBlanksBack(start, base);
    return p > base && p[-1] == '$';
}

S_TOKEN_TYPE TOKEN::ProcessToken(char *&pointer, bool bKeepData)
{
    bTypeCast = false;
    bBool = false;
    char sym;
    char *pBase;
    const char *start = pointer;

    pointer += SetTokenData(pointer, bKeepData);

    eTokenType = UNKNOWN;
    if (GetData() == nullptr)
    {
        pointer++;
        DISCARD_DATABUFFER
        return eTokenType;
    }


    eTokenType = Keyword2TokenType(pTokenData);

    if (IsNumber(GetData()))
        eTokenType = NUMBER;
    else if (IsFloatNumber(GetData()))
        eTokenType = FLOAT_NUMBER;

    switch (eTokenType)
    {
    case INCLUDE_LIBRIARY:
        Get(); //    file name (string)
        eTokenType = INCLUDE_LIBRIARY;
        break;
    case INCLIDE_FILE:
        Get(); //    file name (string)
        eTokenType = INCLIDE_FILE;
        break;
    case DEBUG_FILE_NAME:
        Get(); //    file name (string)
        eTokenType = DEBUG_FILE_NAME;
        break;
    case BLOCK_IN:
        if (bKeepData)
            break;
        DISCARD_DATABUFFER
        break;
    case BLOCK_OUT:
        if (bKeepData)
            break;
        DISCARD_DATABUFFER
        break;
    case LINE_COMMENT:
        if (bKeepData)
            pBase = Program - 2;
        else
            pBase = Program;
        eTokenType = COMMENT;
        do
        {
            sym = *Program;
            Program += utf8::u8_inc(Program);
            if (sym == '\r' || sym == '\n')
            {
                --Program;
                break;
            }
        } while (sym != 0);
        SetNTokenData(pBase, Program - pBase);
        break;
    case OP_QUESTION:
    case OP_BIT_OR:
    case OP_OREQ:
    case OP_ANDEQ:
    case OP_BIT_NOT:
    case OP_SHL:
    case OP_SHR:
    case OP_ARROW:
    case OP_COLON_EQUAL:
    case OP_SIZEOF:
    case OP_DOLLAR:
    case CALL:
    case IMPORT:
    case EXTERN:
    case COMMA:
    case DOT:
    case AND:
    case OP_MODUL:
    case OP_MINUS:
    case OP_PLUS:
    case OP_MULTIPLY:
    case OP_DIVIDE:
    case OP_POWER:
    case OP_NOT_EQUAL:
    case OP_GREATER:
    case OP_GREATER_OR_EQUAL:
    case OP_LESSER:
    case OP_LESSER_OR_EQUAL:
    case OP_EQUAL:
    case OP_BOOL_EQUAL:
    case OP_BOOL_AND:
    case OP_BOOL_OR:
    case OP_INC:
    case OP_DEC:
    case OP_INCADD:
    case OP_DECADD:
    case OP_MULTIPLYEQ:
    case OP_DIVIDEEQ:
    case SQUARE_OPEN_BRACKET:
    case SQUARE_CLOSE_BRACKET:
    case OPEN_BRACKET:
    case CLOSE_BRACKET:
    case MAKEREF_COMMAND:
    case MAKEAREF_COMMAND:
    case LABEL:
    case SWITCH_COMMAND:
    case CASE_COMMAND:
    case WHILE_BLOCK:
    case IF_BLOCK:
    case ELSE_BLOCK:
    case FOR_BLOCK:
    case STRING:
    case NUMBER:
    case FLOAT_NUMBER:
    case UNKNOWN:
    case CONTINUE_COMMAND:
    case BREAK_COMMAND:
    case FUNCTION_RETURN:
    case FUNCTION_RETURN_VOID:
    case TRUE_CONST:
    case FALSE_CONST:
    case OP_BOOL_NEG:
    case GOTO_COMMAND:
    case EVENT_HANDLER:
    case STACK_ALLOC:
    case STACK_PUSH:
    case STACK_POP:
    case STACK_READ:
    case STACK_WRITE:
    case STACK_WRITE_BXINDEX:
    case STACK_COMPARE:
    case STACK_POP_VOID:
    case LEFT_OPERAND:

        break;
    default:
        if (bKeepData)
            break;

        if (eTokenType == VAR_INTEGER && storm::iEquals(GetData(), "bool"))
            bBool = true;
        if (FollowsTypeTest(start, ProgramBase))
            break; // the data stays the type keyword
        StartArgument(pointer);
        if (*pointer == '(') // function-style cast, e.g. int(x): the data stays the type keyword
        {
            bTypeCast = true;
            break;
        }
        if (*pointer == ')' || *pointer == ';' || *pointer == ',' || *pointer == ']' ||
            FollowsConversion(start, ProgramBase))
        {
            // no name follows (typeid(int), x$aref ...): the punctuation stays a token of its own
            DISCARD_DATABUFFER
            break;
        }
        pointer += SetTokenData(pointer);
        break;
    }
    return eTokenType;
}

int32_t TOKEN::TokenLines()
{
    return Lines_in_token;
}

S_TOKEN_TYPE TOKEN::Keyword2TokenType(const char *pString)
{

    const auto hash = MakeHashValue(pString, 4) % TOKENHASHTABLE_SIZE;
    for (uint32_t n = 0; n < KeywordsHash[hash].dwNum; n++)
    {
        const uint32_t index = KeywordsHash[hash].pIndex[n];
        if (storm::iEquals(pString, Keywords[index].name))
        {
            return Keywords[index].type;
        }
    }
    return UNKNOWN;
}

uint32_t TOKEN::MakeHashValue(const char *string, uint32_t max_syms)
{
    uint32_t hval = 0;
    while (*string != 0)
    {
        auto v = *string++;
        if ('A' <= v && v <= 'Z')
            v += 'a' - 'A'; // case independent
        hval = (hval << 4) + static_cast<uint32_t>(v);
        const uint32_t g = hval & (static_cast<uint32_t>(0xf) << (32 - 4));
        if (g != 0)
        {
            hval ^= g >> (32 - 8);
            hval ^= g;
        }
        if (max_syms != 0)
        {
            max_syms--;
            if (max_syms == 0)
                return hval;
        }
    }
    return hval;
}

bool TOKEN::InitializeHashTable()
{
    static_assert(sizeof(Keywords) / sizeof(S_KEYWORD) < 256, "keywords num more then 256 - change index type");
    dwKeywordsNum = sizeof(Keywords) / sizeof(S_KEYWORD);

    for (uint32_t n = 0; n < dwKeywordsNum; n++)
    {
        const auto hash = MakeHashValue(Keywords[n].name, 4) % TOKENHASHTABLE_SIZE;

        KeywordsHash[hash].dwNum++;
        KeywordsHash[hash].pIndex =
            static_cast<uint8_t *>(realloc(KeywordsHash[hash].pIndex, KeywordsHash[hash].dwNum));
        KeywordsHash[hash].pIndex[KeywordsHash[hash].dwNum - 1] = static_cast<uint8_t>(n);
    }

    // debug

    return true;
}
