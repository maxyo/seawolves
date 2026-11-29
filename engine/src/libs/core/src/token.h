#pragma once

#include <cstdint>
#include <cstddef>

enum S_TOKEN_TYPE
{
    END_OF_PROGRAMM,
    INVALID_TOKEN,
    UNKNOWN,
    WHITESPACE,
    COMMENT,
    INCLIDE_FILE,
    VAR_INTEGER,
    VAR_FLOAT,
    VAR_STRING,
    VAR_OBJECT,
    VAR_REFERENCE,
    VAR_AREFERENCE,
    VAR_PTR,
    BLOCK_IN,
    BLOCK_OUT,
    NUMBER,
    STRING,
    FLOAT_NUMBER,
    SEPARATOR,
    FUNCTION_RETURN,
    FUNCTION_RETURN_VOID,
    FOR_BLOCK,
    IF_BLOCK,
    WHILE_BLOCK,
    CONTINUE_COMMAND,
    BREAK_COMMAND,
    GOTO_COMMAND,
    LABEL,
    TVOID,
    SWITCH_COMMAND,
    CASE_COMMAND,
    DEFINE_COMMAND,
    MAKEREF_COMMAND,
    MAKEAREF_COMMAND,
    OPEN_BRACKET,
    CLOSE_BRACKET,
    SQUARE_OPEN_BRACKET,
    SQUARE_CLOSE_BRACKET,
    OP_EQUAL,
    OP_BOOL_EQUAL,
    OP_GREATER,
    OP_GREATER_OR_EQUAL,
    OP_LESSER,
    OP_LESSER_OR_EQUAL,
    OP_NOT_EQUAL,
    OP_MINUS,
    OP_PLUS,
    OP_MULTIPLY,
    OP_DIVIDE,
    OP_POWER,
    OP_MODUL,
    OP_INC,
    OP_DEC,
    OP_NEG,
    LINE_COMMENT,
    COMMA,
    DOT,
    AND,
    CALL_FUNCTION,
    DEBUG_FILE_NAME,
    DEBUG_LINE_CODE,
    DEBUG_LINEFEED,
    VARIABLE,
    LOCAL_VARIABLE,
    EXTERN,
    ACCESS_WORD,
    ACCESS_VAR,
    STACK_ALLOC,
    STACK_PUSH,
    STACK_POP,
    STACK_READ,
    STACK_WRITE,
    STACK_WRITE_BXINDEX,
    STACK_COMPARE,
    AX,
    BX,
    EX,
    AP,
    STACK_TOP,
    AP_VALUE,
    MOVE,
    MOVEAP,
    MOVEAP_BXINDEX,
    ADVANCE_AP,
    ARRAY_INDEX,
    EXPRESSION_END,
    JUMP,
    JUMP_Z,
    JUMP_NZ,
    PROCESS_EXPRESSION,
    PUSH_EXPRESULT,
    POP_EXPRESULT,
    POP_VOID,
    OP_BOOL_AND,
    OP_BOOL_OR,
    ELSE_BLOCK,
    TRUE_CONST,
    FALSE_CONST,
    OP_BOOL_NEG,
    ACCESS_WORD_CODE,
    EVENT_HANDLER,
    OP_INCADD,
    OP_DECADD,
    OP_MULTIPLYEQ,
    OP_DIVIDEEQ,
    IMPORT,
    INCLUDE_LIBRIARY,
    CALL,
    SETREF,
    SETREF_BXINDEX,
    OP_SPLUS,
    OP_SMINUS,
    OP_BOOL_CONVERT,
    OP_REF_CONVERT,
    OP_COMPARE_AND_SET,
    LEFT_OPERAND,
    STACK_POP_VOID,
    DEFINE_VAL,
    ARGS_NUM,
    HOLD_COMPILATION,
    SETAREF,
    VERIFY_AP,
    POP_NZ,
    LEFTOP_INDEX,
    PUSH_OBJID,
    PUSH_OBJID_BXINDEX,
    // Caribbean Legend script extensions (appended: bytecode stores these values)
    OP_QUESTION,
    OP_BIT_OR,
    OP_BIT_AND,
    OP_BIT_NOT,
    OP_SHL,
    OP_SHR,
    OP_OREQ,
    OP_ANDEQ,
    OP_ARROW,
    OP_COLON_EQUAL,
    OP_SIZEOF,
    OP_DOLLAR,
    VAR_FREF,
    SET_ARRAY_SIZE,
    OP_CAST,
    PUSH_NULL,
    OP_IS_NULL,
    OP_TYPEID,
    PUSH_AP,
    ATTR_DEFAULT,
    ADVANCE_AP_QUIET,
    OP_IN,
    OP_SIZEOF_REF,
    RESIZE_ARRAY,
    CALL_METHOD,
    OBJ_NEW,
    OBJ_SET,
    RANGE_NEXT,
    OP_SLICE,
    ARRAY_BUILD,
    ADVANCE_AP_EXPR,
    ACCESS_EXPR,
    ATTR_PARENT,
    ATTR_DELETE,
    AP_CHILD,
    CALL_NAMED,
    NEW_ARRAY,
    STACK_INDEX,
    LEFTOP_SUBINDEX,
    AP_FROM_STACK,
    OP_IS_TYPE,
    MOVEAP_QUIET, // as MOVEAP; an unset or dangling aref gives a null rAP without an error (a$type(default))
    MOVE_HOLD, // `obj.attr := value` under the HighSeas state model: the attribute holds the value
    TOKEN_TYPES_COUNT
};
// bytecode stores the instruction in one byte (read as uint8_t)
static_assert(TOKEN_TYPES_COUNT <= 256);

struct INTFUNCDESC
{
    uint32_t dwArgsNum;
    const char *pName;
    S_TOKEN_TYPE ReturnType;
};

#define PROGRAM_STEPS_CACHE 16

#define TOKENHASHTABLE_SIZE 256

struct THLINE
{
    THLINE()
    {
        dwNum = 0;
        pIndex = nullptr;
    };
    uint32_t dwNum;
    uint8_t *pIndex;
};

class TOKEN
{
    THLINE KeywordsHash[TOKENHASHTABLE_SIZE];
    S_TOKEN_TYPE eTokenType;
    std::ptrdiff_t TokenDataBufferSize;
    int32_t Lines_in_token;
    char *pTokenData;
    std::ptrdiff_t ProgramSteps[PROGRAM_STEPS_CACHE]{};
    int32_t ProgramStepsNum;
    char *Program;
    char *ProgramBase;
    uint32_t dwKeywordsNum;
    bool bTypeCast = false;
    bool bBool = false;
    const char *unclosed_ = nullptr;

  public:
    TOKEN();
    ~TOKEN();
    void Release();
    void Reset();
    void SetProgram(char *pProgramBase, char *pProgramControl);
    void SetProgramControl(char *pProgramControl);
    char *GetProgramControl();

    char *GetProgramBase()
    {
        return ProgramBase;
    };
    S_TOKEN_TYPE Get(bool bKeepData = false);
    // the current token is a type keyword directly followed by '(' (int(x)); its data is the keyword
    bool TypeCast() const
    {
        return bTypeCast;
    }
    // the current token is the type keyword bool (the VM's int); its data may be the name after it
    bool BoolKeyword() const
    {
        return bBool;
    }
    // what the program's end left open: "string literal", "comment" or nullptr
    const char *Unclosed() const
    {
        return unclosed_;
    }
    S_TOKEN_TYPE ProcessToken(char *&pointer, bool bKeepData = false);
    S_TOKEN_TYPE GetType();
    void CacheToken(const char *pointer);
    bool StepBack();
    int32_t SetTokenData(const char *pointer, bool bKeepControlSymbols = false);
    std::ptrdiff_t SetNTokenData(const char *pointer, std::ptrdiff_t Data_size);
    int32_t StopArgument(const char *pointer, bool bKeepControlSymbols = false);
    void StartArgument(char *&pointer, bool bKeepControlSymbols = false);
    const char *GetTypeName(S_TOKEN_TYPE code);
    const char *GetData();
    bool IsNumber(const char *pointer);
    bool IsFloatNumber(const char *pointer);
    int32_t TokenLines();
    void LowCase();

    S_TOKEN_TYPE Keyword2TokenType(const char *pString);
    uint32_t MakeHashValue(const char *string, uint32_t max_syms = 0);
    bool InitializeHashTable();
};
