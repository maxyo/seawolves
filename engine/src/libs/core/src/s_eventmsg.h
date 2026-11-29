#pragma once

#include "message.h"

#include <optional>
#include <string>

#include <memory>
#include <string_view>
#include <utility>
#include <vector>
#include "platform/platform.hpp"

class DATA;

class S_EVENTMSG
{
  public:
    uint32_t nTime;
    uint32_t nPeriod;

  public:
    MESSAGE *pMessageClass;
    char *pEventName;
    bool bProcess;
    bool bInvalide;
    bool attached = false;    // posted by the code of an attached segment (COMPILER::SegmentAttached)
    bool noTimeScale = false; // posted by PostEventNoTimeScale (a save keeps the mark, as the game's own engine does)
    // The attribute parameters of the message: the position in the format, the attribute as it was posted.
    std::vector<std::pair<size_t, ATTRIBUTES::Handle>> attributes;
    // The attribute arguments a load restored as copies (an attribute of no global object): they live with the event.
    std::vector<std::shared_ptr<ATTRIBUTES>> trees;
    // The entity arguments a load restored ('i'): the global object they were posted with (an element of `variable`
    // when `element` is set), whose entity is read when the event runs. The load comes before the game's OnLoad
    // makes the entities again; the game's own loader keeps the object in the message too.
    struct LoadedEntity
    {
        size_t position;
        DATA *variable;
        std::optional<uint32_t> element;
        std::string name; // for the report
    };
    std::vector<LoadedEntity> entities;

    S_EVENTMSG()
    {
        bInvalide = false;
        bProcess = false;
        pMessageClass = nullptr;
        nTime = 0;
        nPeriod = 0;
        pEventName = nullptr;
    };

    S_EVENTMSG(const char *_name, MESSAGE *_pc, uint32_t _period)
    {
        bInvalide = false;
        bProcess = false;
        pMessageClass = _pc;
        nTime = 0;
        nPeriod = _period;

        const auto len = strlen(_name) + 1;
        pEventName = new char[len];
        strcpy_s(pEventName, len, _name);
    };

    ~S_EVENTMSG()
    {
        if (pMessageClass)
            delete pMessageClass;
        if (pEventName)
            delete[] pEventName;
    };

    bool ProcessTime(uint32_t _DeltaTime)
    {
        nTime += _DeltaTime;
        bProcess = true;
        if (nPeriod == 0)
            return true;
        if (nTime >= nPeriod)
            return true;
        return false;
    };

    void Invalidate()
    {
        bInvalide = true;
    };

    // The message's attribute arguments as posted: they may be deleted before the event's time.
    void NoteAttributes()
    {
        if (!pMessageClass)
            return;
        const std::string_view format = pMessageClass->GetFormat();
        for (size_t n = 0; n < format.size(); n++)
            if (ATTRIBUTES *attribute = format[n] == 'a' ? pMessageClass->AttributeAt(n) : nullptr)
                attributes.emplace_back(n, attribute->GetHandle());
    }

    // An attribute argument deleted since the event was posted is handed on as an empty aref, and report(position)
    // says so.
    template <class Report> void ForgetDeletedAttributes(Report &&report)
    {
        for (const auto &[position, handle] : attributes)
        {
            if (ATTRIBUTES::IsAlive(handle))
                continue;
            report(position);
            pMessageClass->SetAttributeAt(position, nullptr);
        }
    }
};
