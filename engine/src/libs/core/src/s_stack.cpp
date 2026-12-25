#include "s_stack.h"
#include <memory>
#include <stdexcept>
#include <string>

S_STACK::S_STACK()
{
    Buffer_size = 0;
    Data_num = 0;
    pVCompiler = nullptr;
}

S_STACK::~S_STACK()
{
    Release();
}

void S_STACK::Release()
{
    std::destroy_n(values_, Buffer_size);
    if (values_)
        std::allocator<DATA>().deallocate(values_, STACK_BUFFER_LIMIT);
    values_ = nullptr;
    Buffer_size = 0;
    Data_num = 0;
}

void S_STACK::Grow()
{
    static_assert(STACK_BUFFER_LIMIT % STACK_BUFFER_BLOCK_SIZE == 0);
    if (Buffer_size == STACK_BUFFER_LIMIT)
        throw std::runtime_error("stack overflaw");
    if (!values_)
        values_ = std::allocator<DATA>().allocate(STACK_BUFFER_LIMIT);
    std::uninitialized_default_construct_n(values_ + Buffer_size, STACK_BUFFER_BLOCK_SIZE);
    for (const uint32_t end = Buffer_size + STACK_BUFFER_BLOCK_SIZE; Buffer_size < end; Buffer_size++)
        values_[Buffer_size].SetVCompiler(pVCompiler);
}

void S_STACK::EmptyStack(const char *operation)
{
    throw std::runtime_error(std::string("stack '") + operation + "' error");
}
