#include "v_sound_service.h"
#include "shared/messages.h"

#include "sound.h"

#include "core.h"
#include "game_profile.hpp"

#include <spdlog/spdlog.h>
#include "vma.hpp"

CREATE_CLASS(SOUND)

#define MSG_SOUND_ALIAS_ADD 77017 //"s"          alias_name
// The sound event family of games that ship sound banks (their shared/messages.h); unused by the others.
#define MSG_SOUND_EVENT_PLAY 77018       //"sl" name, fade ms; then "ll" looped, priority or "fff" position [+ "fff"]
#define MSG_SOUND_EVENT_STOP 77019       //"ll" id, fade ms
#define MSG_SOUND_EVENT_SET_VOLUME 77020 //"lf" id, volume
#define MSG_SOUND_BANK_ADD 77023         //"sl" bank, load data
#define MSG_SOUND_UPDATE_POS 77024       //"lfff[l]" id, position
#define MSG_SOUND_EVENT_SET_PARAM 77025  //"lsf[l]" id, parameter, value
#define MSG_SOUND_EVENT_PAUSE 77026      //"ll" id, paused
#define MSG_SOUND_EVENT_RELEASE 77027    //"s" name
#define MSG_SOUND_EVENT_FIND 77028       //"s" name

SOUND::SOUND()
    : soundService(nullptr), renderer(nullptr)
{
}

SOUND::~SOUND()
{
}

bool SOUND::Init()
{

    soundService = static_cast<VSoundService *>(core.GetService("SoundService"));
    if (!soundService)
        core.Trace("!SOUND: Can`t create sound service");

    renderer = static_cast<VRenderer *>(core.GetService("renderer"));
    core.AddToLayer(REALIZE, GetId(), -1);

    return true;
    // UNGUARD
}

uint64_t SOUND::ProcessMessage(MESSAGE &message)
{
    ////GUARD(SOUND::ProcessMessage)

    if (!soundService)
        return 0;

    auto code = message.Long();
    glm::vec3 vector, vector2;
    int32_t temp, temp2, temp3, temp4, vt;
    int32_t id, tempLong;
    float minD, maxD;
    int32_t loopPauseTime;
    float v1, v2, v3;
    float pitch;
    float volume;
    VDATA *vd1, *vd2, *vd3;
    VDATA *pd;
    uint32_t outValue = 0;

    switch (code)
    {
    case MSG_SOUND_SET_MASTER_VOLUME:
        v1 = message.Float();
        v2 = message.Float();
        v3 = message.Float();
        soundService->SetMasterVolume(v1, v2, v3);
        break;
    case MSG_SOUND_GET_MASTER_VOLUME:
        soundService->GetMasterVolume(&v1, &v2, &v3);
        vd1 = message.ScriptVariablePointer();
        vd2 = message.ScriptVariablePointer();
        vd3 = message.ScriptVariablePointer();
        vd1->Set(v1);
        vd2->Set(v2);
        vd3->Set(v3);
        break;
    case MSG_SOUND_SET_PITCH:
        pitch = message.Float();
        soundService->SetPitch(pitch);
        break;
    case MSG_SOUND_GET_PITCH:
        pitch = soundService->GetPitch();
        pd = message.ScriptVariablePointer();
        pd->Set(pitch);
        break;
    case MSG_SOUND_SET_CAMERA_POSITION:
        vector.x = message.Float();
        vector.y = message.Float();
        vector.z = message.Float();
        soundService->SetCameraPosition(vector);
        break;
    case MSG_SOUND_SET_CAMERA_ORIENTATION:
        vector.x = message.Float();
        vector.y = message.Float();
        vector.z = message.Float();
        vector2.x = message.Float();
        vector2.y = message.Float();
        vector2.z = message.Float();
        soundService->SetCameraOrientation(vector, vector2);
        break;
    case MSG_SOUND_PLAY: {
        const std::string &tempString = message.String(); // filename

        temp = message.Long(); // type
        if (storm::collidingIdMeaning(storm::gameProfile(), storm::CollidingIdDomain::SoundPlayType, temp) ==
            storm::CollidingIdMeaning::SoundTypeFmodEvent)
        {
            outValue = soundService->EventPlay(tempString.c_str(), nullptr, 0, 1.f);
            break;
        }
        // defaults
        vt = static_cast<int>(VOLUME_FX); // volume type
        temp2 = 0;
        temp3 = 0;
        temp4 = 0;
        tempLong = 0;
        vector.x = 0;
        vector.y = 0;
        vector.z = 0;
        minD = -1.0f;
        maxD = -1.0f;
        loopPauseTime = 0;
        volume = 1.f;
        int32_t startMs = -1;
        // try to read as many parameters   as we can
        if (message.GetCurrentFormatType())
            vt = message.Long(); // volume_type
        if (message.GetCurrentFormatType())
            temp2 = message.Long(); // simple_cache
        if (message.GetCurrentFormatType())
            temp3 = message.Long(); // looped
        if (message.GetCurrentFormatType())
            temp4 = message.Long(); // cached
        if (message.GetCurrentFormatType())
            tempLong = message.Long(); // fade_in_time

        if (temp == SOUND_MP3_STEREO)
        {
            if (temp3) // stereo OGG, looped
            {
                if (message.GetCurrentFormatType())
                    loopPauseTime = message.Long();
                if (message.GetCurrentFormatType())
                    volume = message.Float();
                if (message.GetCurrentFormatType())
                    startMs = message.Long();
            }
        }
        else
        {
            if (message.GetCurrentFormatType())
                vector.x = message.Float();
            if (message.GetCurrentFormatType())
                vector.y = message.Float();
            if (message.GetCurrentFormatType())
                vector.z = message.Float();
            if (message.GetCurrentFormatType())
                minD = message.Float();
            if (message.GetCurrentFormatType())
                maxD = message.Float();
        }

        outValue = static_cast<uint32_t>(soundService->SoundPlay(
            tempString.c_str(), static_cast<eSoundType>(temp), static_cast<eVolumeType>(vt), (temp2 != 0), (temp3 != 0),
            (temp4 != 0), tempLong, &vector, minD, maxD, loopPauseTime, volume, 128,
            startMs));

        break;
    }
    case MSG_SOUND_STOP:
        id = message.Long();
        tempLong = message.Long();
        soundService->SoundStop(id, tempLong);
        break;
    case MSG_SOUND_RELEASE:
        id = message.Long();
        soundService->SoundRelease(id);
        break;
    case MSG_SOUND_DUPLICATE:
        id = message.Long();
        outValue = static_cast<uint32_t>(soundService->SoundDuplicate(id));
        break;
    case MSG_SOUND_SET_3D_PARAM:
        id = message.Long();
        tempLong = message.Long();
        switch (tempLong)
        {
        case SOUND_PARAM_MAX_DISTANCE:
            vector.x = message.Float();
            soundService->SoundSet3DParam(id, SM_MAX_DISTANCE, &(vector.x));
            break;
        case SOUND_PARAM_MIN_DISTANCE:
            vector.x = message.Float();
            soundService->SoundSet3DParam(id, SM_MIN_DISTANCE, &(vector.x));
            break;
        case SOUND_PARAM_POSITION:
            vector.x = message.Float();
            vector.y = message.Float();
            vector.z = message.Float();
            soundService->SoundSet3DParam(id, SM_POSITION, &vector);
            break;
        }
        break;
    case MSG_SOUND_SET_VOLUME:
        id = message.Long();
        vector.x = message.Float();
        soundService->SoundSetVolume(id, vector.x);
        break;
    case MSG_SOUND_IS_PLAYING:
        id = message.Long();
        outValue = soundService->SoundIsPlaying(id);
        break;
    case MSG_SOUND_GET_POSITION:
        id = message.Long();
        outValue = static_cast<uint32_t>(soundService->SoundGetPosition(id) * 100.0f);
        break;
    case MSG_SOUND_RESTART:
        id = message.Long();
        soundService->SoundRestart(id);
        break;
    case MSG_SOUND_RESUME: // MSG_SOUND_PAUSE (id, paused) where the game profile says so
        id = message.Long();
        temp = message.Long();
        if (storm::collidingIdMeaning(storm::gameProfile(), storm::CollidingIdDomain::Message, MSG_SOUND_RESUME) ==
            storm::CollidingIdMeaning::SoundPause)
        {
            if (temp == 0)
                soundService->SoundResume(id, 0);
            else
                soundService->SoundPause(id);
            break;
        }
        soundService->SoundResume(id, temp);
        break;
    case MSG_SOUND_SCHEME_RESET:
        soundService->ResetScheme();
        break;
    case MSG_SOUND_SCHEME_SET: {
        const std::string &tempString = message.String();
        soundService->SetScheme(tempString.c_str());
        break;
    }
    case MSG_SOUND_SCHEME_ADD: {
        const std::string &tempString = message.String();
        soundService->AddScheme(tempString.c_str());
        break;
    }

    case MSG_SOUND_SET_ENABLED:
        soundService->SetEnabled(message.Long() != 0);
        break;

    case MSG_SOUND_ALIAS_ADD: {
        const std::string &tempString = message.String();
        soundService->LoadAliasFile(tempString.c_str());
        break;
    }
    case MSG_SOUND_EVENT_PLAY: {
        const std::string name = message.String();
        const int32_t fade = message.GetCurrentFormatType() ? message.Long() : 0;
        // The tail is either "ll" (looped, priority: the event's own data decides both) or a position, optionally
        // followed by volume, minimum and maximum distance (the bank's distances stay in force).
        float volumeScale = 1.f;
        bool positioned = false;
        if (message.GetCurrentFormatType() == 'l')
        {
            message.Long();
            if (message.GetCurrentFormatType())
                message.Long();
        }
        else if (message.GetCurrentFormatType() == 'f')
        {
            vector.x = message.Float();
            vector.y = message.Float();
            vector.z = message.Float();
            positioned = true;
            if (message.GetCurrentFormatType())
                volumeScale = message.Float();
        }
        outValue = soundService->EventPlay(name.c_str(), positioned ? &vector : nullptr, fade, volumeScale);
        break;
    }
    case MSG_SOUND_EVENT_STOP:
        id = message.Long();
        soundService->EventStop(static_cast<uint32_t>(id), message.Long());
        break;
    case MSG_SOUND_EVENT_SET_VOLUME:
        id = message.Long();
        soundService->EventSetVolume(static_cast<uint32_t>(id), message.Float());
        break;
    case MSG_SOUND_EVENT_PAUSE:
        id = message.Long();
        soundService->EventPause(static_cast<uint32_t>(id), message.Long() != 0);
        break;
    case MSG_SOUND_EVENT_SET_PARAM: {
        id = message.Long();
        const std::string name = message.String();
        soundService->EventSetParameter(static_cast<uint32_t>(id), name.c_str(), message.Float());
        break;
    }
    case MSG_SOUND_UPDATE_POS:
        id = message.Long();
        vector.x = message.Float();
        vector.y = message.Float();
        vector.z = message.Float();
        soundService->EventSetPosition(static_cast<uint32_t>(id), vector);
        break;
    case MSG_SOUND_EVENT_RELEASE:
        soundService->EventRelease(message.String().c_str());
        break;
    case MSG_SOUND_EVENT_FIND:
        outValue = soundService->EventFind(message.String().c_str());
        break;
    case MSG_SOUND_BANK_ADD:
        // Every bank of the game's banks folder is loaded when the sound service starts.
        spdlog::info("MSG_SOUND_BANK_ADD '{}': the banks are already loaded", message.String());
        break;
    default:
        if (unknownMessages.insert(code).second)
            spdlog::error("SOUND: message {} is not handled; ignored", code);
        break;
    }

    return outValue;
    ////UNGUARD
}

void SOUND::Realize(uint32_t dTime)
{
    if (!soundService)
        return;
}
