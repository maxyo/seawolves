#pragma once

#include "data.h"
#include "v_s_stack.h"

#define STACK_BUFFER_BLOCK_SIZE 512
#define STACK_BUFFER_LIMIT 65536

// The values lie in one row, reserved whole and made a block at a time, so that none of them ever moves: a script `ref`
// to a local variable is its address, and the VM reaches a frame's variables from the first one's.
class S_STACK final : public VS_STACK
{
    DATA *values_ = nullptr;
    uint32_t Buffer_size; // values made so far
    uint32_t Data_num;
    VIRTUAL_COMPILER *pVCompiler;

  public:
    S_STACK();
    ~S_STACK();
    void Release();

    // A cleared value on top (a copy of `pdataclass` when given).
    DATA *Push(DATA *pdataclass = nullptr) override
    {
        if (Data_num >= Buffer_size)
            Grow();
        DATA *const top = values_ + Data_num;
        top->SetType(UNKNOWN);
        if (pdataclass)
        {
            top->Copy(pdataclass);
        }
        Data_num++;
        return top;
    }

    // The value stays as it is until the next Push reuses its place.
    DATA *Pop() override
    {
        if (Data_num == 0)
            EmptyStack("pop");
        Data_num--;
        return values_ + Data_num;
    }

    DATA *Read(uint32_t offset, uint32_t index) override
    {
        if (offset + index >= Data_num)
            EmptyStack("read");
        return values_ + offset + index;
    }

    DATA *Read() override
    {
        if (Data_num == 0)
            EmptyStack("read");
        return values_ + Data_num - 1;
    }

    // A frame's variables: they stay where they are while it runs.
    DATA *Frame(uint32_t offset)
    {
        return values_ + offset;
    }

    // The place the n-th next push takes; nullptr: not made yet.
    DATA *Above(uint32_t n)
    {
        return Data_num + n < Buffer_size ? values_ + Data_num + n : nullptr;
    }

    uint32_t GetDataNum() override
    {
        return Data_num;
    }

    void SetVCompiler(VIRTUAL_COMPILER *pvc)
    {
        pVCompiler = pvc;
    }

    void InvalidateFrom(uint32_t index) override
    {
        if (Data_num > index)
            Data_num = index;
    }

    // After a call: the values the callee left between `base` (the stack before its arguments) and its result are
    // dropped (an argument too many stays otherwise), the result moved down onto `base`. A balanced or short stack is
    // left as it is.
    void DropStrayValues(uint32_t base, DATA *&result)
    {
        const uint32_t keep = base + (result ? 1 : 0);
        if (Data_num <= keep)
            return;
        if (result)
        {
            DATA *const slot = values_ + base;
            slot->SetType(UNKNOWN); // as a push does
            slot->Copy(result);
            result = slot;
        }
        InvalidateFrom(keep);
    }

  private:
    void Grow();
    [[noreturn]] static void EmptyStack(const char *operation);
};
