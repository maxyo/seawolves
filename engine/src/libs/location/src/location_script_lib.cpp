#include "location_script_lib.h"

#include <string>
#include <thread>

#include "character.h"
#include "character_skins.hpp"
#include "dynamic_objects.hpp"
#include "entity.h"
#include "fader.h"
#include "geometry.h"
#include "land_protocol.hpp"
#include "model.h"
#include "reload_progress.hpp"
#include "core.h"
#include "math_inlines.h"
#include "shared/messages.h"
#include "string_compare.hpp"
#include "s_import_func.h"
#include "v_s_stack.h"

struct LocationFindCacheElement
{
    LocationFindCacheElement()
    {
        name = nullptr;
        size = 0;
        max = 0;
        index = -1;
        use = 0;
    };

    ~LocationFindCacheElement()
    {
        delete[] name;
    };

    int32_t Cmp(const LocationFindCacheElement &v) const
    {
        if (v.size != size)
            return false;
        if (storm::iEquals(v.name, name))
            return true;
        return false;
    };

    void Set(const char *str)
    {
        size = strlen(str) + 1;
        if (size > max)
        {
            max = (size + 15) & ~15;
            delete[] name;
            name = new char[max];
        }
        memcpy(name, str, size);
    };

    char *name;
    int32_t size;
    int32_t max;
    int32_t index;
    int32_t use;
};

LocationFindCacheElement charactersFindCache[16];
LocationFindCacheElement locationsFindCache[8];
LocationFindCacheElement charactersFindBuf;

inline bool CheckID(VDATA *vd, const char *id, bool &res)
{
    res = false;
    if (!vd || !id || !id[0])
        return false;
    auto *a = vd->GetAClass();
    if (!a)
        return false;
    a = a->GetAttributeClass("id");
    if (!a)
        return true;
    if (!a->HasValue()) {
        return true;
    }
    res = storm::iEquals(to_string(a->GetThisAttr()), id);
    return true;
}

void slAddToCache(LocationFindCacheElement *element, int32_t size, const char *name, int32_t index)
{
    Assert(name);
    Assert(name[0]);
    // looking for a cell for recording
    int32_t j = 0;
    for (int32_t i = 0, min = element[i].use; i < size; i++)
    {
        if (element[i].index < 0)
        {
            j = i;
            break;
        }
        if (element[i].use < min)
        {
            j = i;
            min = element[i].use;
        }
    }
    element[j].index = index;
    element[j].use = 16;
    element[j].Set(name);
}

uint32_t slNativeFastFind(VS_STACK *pS, LocationFindCacheElement *cache, int32_t cacheSize)
{
    // Get strings
    auto *pStr = (VDATA *)pS->Pop();
    const char *nm = nullptr;
    if (!pStr->Get(nm))
        return IFUNCRESULT_FAILED;
    if (nm)
        charactersFindBuf.Set(nm);
    else
        charactersFindBuf.Set("");
    // Array of characters
    auto *pArray = (VDATA *)pS->Pop();
    if (!pArray)
        return IFUNCRESULT_FAILED;
    pArray = (VDATA *)pArray->GetReference();
    if (!pArray)
        return IFUNCRESULT_FAILED;
    // Return value
    auto *pReturn = (VDATA *)pS->Push();
    if (!pReturn)
        return IFUNCRESULT_FAILED;
    if (!charactersFindBuf.name[0])
    {
        pReturn->Set(-1);
        return IFUNCRESULT_OK;
    }
    // Lowering the cache usage values
    for (int32_t i = 0; i < cacheSize; i++)
    {
        cache[i].use--;
        if (cache[i].use < 0)
            cache[i].use = 0;
    }
    // look in the cache
    bool res;
    for (int32_t i = 0; i < cacheSize; i++)
    {
        if (cache[i].index < 0)
            continue;
        if (!cache[i].Cmp(charactersFindBuf))
            continue;
        // Checking for the correctness of the cache value
        if (static_cast<uint32_t>(cache[i].index) >= pArray->GetElementsNum())
        {
            cache[i].index = -1;
            continue;
        }
        auto *vd = (VDATA *)pArray->GetArrayElement(cache[i].index);
        if (!CheckID(vd, charactersFindBuf.name, res))
        {
            cache[i].index = -1;
            continue;
        }
        if (res)
        {
            // Found in cache, return
            cache[i].use++;
            pReturn->Set(cache[i].index);
            return IFUNCRESULT_OK;
        }
    }
    // Have to search through the array
    const int32_t num = pArray->GetElementsNum();
    for (int32_t i = 0; i < num; i++)
    {
        auto *const vd = (VDATA *)pArray->GetArrayElement(i);
        if (CheckID(vd, charactersFindBuf.name, res))
        {
            if (res)
            {
                slAddToCache(cache, cacheSize, charactersFindBuf.name, i);
                pReturn->Set(i);
                return IFUNCRESULT_OK;
            }
        }
    }
    pReturn->Set(-1);
    return IFUNCRESULT_OK;
}

uint32_t slNativeFindCharacter(VS_STACK *pS)
{
    return slNativeFastFind(pS, charactersFindCache, sizeof(charactersFindCache) / sizeof(LocationFindCacheElement));
}

uint32_t slNativeFindLocation(VS_STACK *pS)
{
    return slNativeFastFind(pS, locationsFindCache, sizeof(locationsFindCache) / sizeof(LocationFindCacheElement));
}

uint32_t slNativeFindLaodLocation(VS_STACK *pS)
{
    // Return value
    auto pReturn = (VDATA *)pS->Push();
    if (!pReturn)
        return IFUNCRESULT_FAILED;
    // Looking for a location
    const auto loc = core.GetEntityId("location");
    if (!loc)
    {
        pReturn->Set(-1);
        return IFUNCRESULT_OK;
    }
    Entity *l = core.GetEntityPointer(loc);
    if (!l || !l->AttributesPointer)
    {
        pReturn->Set(-1);
        return IFUNCRESULT_OK;
    }
    const int32_t index = l->AttributesPointer->GetAttributeAsDword("index", -1L);
    pReturn->Set(index);
    return IFUNCRESULT_OK;
}

uint32_t slNativeSetReloadBackImage(VS_STACK *pS)
{
    // Get strings
    auto pStr = (VDATA *)pS->Pop();
    const char *nm = nullptr;
    if (!pStr->Get(nm))
        return IFUNCRESULT_FAILED;
    // Setting the picture
    auto rs = static_cast<VRenderer *>(core.GetService("renderer"));
    if (rs)
    {
        rs->SetProgressImage(nm);
    }
    return IFUNCRESULT_OK;
}

uint32_t slNativeReloadProgressStart(VS_STACK *pS)
{
    auto rs = static_cast<VRenderer *>(core.GetService("renderer"));
    if (rs)
        rs->StartProgressView();
    return IFUNCRESULT_OK;
}

uint32_t slNativeReloadProgressUpdate(VS_STACK *pS)
{
    auto rs = static_cast<VRenderer *>(core.GetService("renderer"));
    if (rs)
        rs->ProgressView();
    return IFUNCRESULT_OK;
}

uint32_t slNativeReloadProgressEnd(VS_STACK *pS)
{
    return storm::loading::ReloadProgressEnd<VRenderer>(core) ? IFUNCRESULT_OK : IFUNCRESULT_FAILED;
}

uint32_t slNativeSleep(VS_STACK *pS)
{
    // Get strings
    auto *pInt = (VDATA *)pS->Pop();
    int32_t delay = 1;
    if (!pInt || !pInt->Get(delay))
        return IFUNCRESULT_FAILED;
    if (delay < 1)
        delay = 1;
    std::this_thread::sleep_for(std::chrono::milliseconds(delay));
    return IFUNCRESULT_OK;
}

uint32_t slNativeExecuteTechnique(VS_STACK *pS)
{
    // Get string
    auto pStr = (VDATA *)pS->Pop();
    const char *nm = nullptr;
    if (!pStr->Get(nm))
        return IFUNCRESULT_FAILED;
    // Execute technique
    if (nm && nm[0])
    {
        auto *rs = static_cast<VRenderer *>(core.GetService("renderer"));
        rs->TechniqueExecuteStart(nm);
        while (rs->TechniqueExecuteNext())
            ;
    }
    return IFUNCRESULT_OK;
}

uint32_t slGetNextLineString(VS_STACK *pS)
{
    // Return value
    auto *pReturn = (VDATA *)pS->Push();
    if (!pReturn)
        return IFUNCRESULT_FAILED;
    pReturn->Set("\r\n");
    return IFUNCRESULT_OK;
}

uint32_t slNativeSetReloadNextTipsImage(VS_STACK *pS)
{
    if (Fader::numberOfTips <= 0)
    {
        Fader::currentTips = -1;
    }
    else
    {
        Fader::currentTips = rand() % Fader::numberOfTips;
    }
    return IFUNCRESULT_OK;
}

namespace
{
// The DynamicObject_*Native natives serve the engine's dynamic objects, which this engine does not have: false, the
// scripts' answer for an object or actor that is not available.
template <uint32_t Arguments> uint32_t DynamicObjectNative(VS_STACK *stack, const char *name)
{
    for (uint32_t n = 0; n < Arguments; n++)
        stack->Pop();
    storm::location::ReportNotImplemented(name, storm::location::kWithoutDynamicObjects);
    static_cast<VDATA *>(stack->Push())->Set(int32_t{0});
    return IFUNCRESULT_OK;
}

// DynamicObject_ConfigureComponentsNative(ref instance, int baseType): always true, as the scripts expect.
uint32_t ConfigureComponentsNative(VS_STACK *stack)
{
    const int32_t baseType = static_cast<VDATA *>(stack->Pop())->GetInt();
    if (ATTRIBUTES *instance = static_cast<VDATA *>(stack->Pop())->GetAClass())
        storm::location::ConfigureDynamicObjectComponents(*instance, baseType);
    static_cast<VDATA *>(stack->Push())->Set(int32_t{1});
    return IFUNCRESULT_OK;
}

// DynamicObject_SetActorNative(ref context, ref actor): context.actor becomes a script reference to the actor, which
// `ref actor = context.actor` reads back as the character and the save keeps (ATTRIBUTES::SetReference).
uint32_t SetActorNative(VS_STACK *stack)
{
    auto *actorArgument = static_cast<VDATA *>(stack->Pop());
    auto *contextArgument = static_cast<VDATA *>(stack->Pop());
    ATTRIBUTES *context = contextArgument->IsReference() && contextArgument->GetReference() == nullptr
                              ? nullptr
                              : contextArgument->GetAClass();
    DATA *actor = actorArgument->IsReference() && actorArgument->GetReference() == nullptr
                      ? nullptr
                      : actorArgument->GetVarPointer();
    const bool bound = context != nullptr && storm::location::SetDynamicObjectActor(*context, actor);
    static_cast<VDATA *>(stack->Push())->Set(int32_t{bound});
    return IFUNCRESULT_OK;
}
} // namespace

bool ScriptLocationLibrary::Init()
{
    IFUNCINFO native;
    native.pReturnValueName = "int";
    native.nArguments = 2;
    native.pFuncName = "DynamicObject_ConfigureComponentsNative";
    native.pFuncAddress = ConfigureComponentsNative;
    core.SetScriptFunction(&native);
    native.nArguments = 3;
    native.pFuncName = "DynamicObject_BehaviorCommandNative";
    native.pFuncAddress = [](VS_STACK *s) { return DynamicObjectNative<3>(s, "DynamicObject_BehaviorCommandNative"); };
    core.SetScriptFunction(&native);
    native.nArguments = 2;
    native.pFuncName = "DynamicObject_SetActorNative";
    native.pFuncAddress = SetActorNative;
    core.SetScriptFunction(&native);

    IFUNCINFO sIFuncInfo;
    sIFuncInfo.nArguments = 2;
    sIFuncInfo.pFuncName = "NativeFindCharacter";
    sIFuncInfo.pReturnValueName = "int";
    sIFuncInfo.pFuncAddress = slNativeFindCharacter;
    core.SetScriptFunction(&sIFuncInfo);

    sIFuncInfo.nArguments = 2;
    sIFuncInfo.pFuncName = "NativeFindLocation";
    sIFuncInfo.pReturnValueName = "int";
    sIFuncInfo.pFuncAddress = slNativeFindLocation;
    core.SetScriptFunction(&sIFuncInfo);

    sIFuncInfo.nArguments = 0;
    sIFuncInfo.pFuncName = "NativeFindLoadCharacter";
    sIFuncInfo.pReturnValueName = "int";
    sIFuncInfo.pFuncAddress = slNativeFindLaodLocation;
    core.SetScriptFunction(&sIFuncInfo);

    sIFuncInfo.nArguments = 1;
    sIFuncInfo.pFuncName = "SetReloadProgressBackImage";
    sIFuncInfo.pReturnValueName = "void";
    sIFuncInfo.pFuncAddress = slNativeSetReloadBackImage;
    core.SetScriptFunction(&sIFuncInfo);

    sIFuncInfo.nArguments = 0;
    sIFuncInfo.pFuncName = "SetReloadNextTipsImage";
    sIFuncInfo.pReturnValueName = "void";
    sIFuncInfo.pFuncAddress = slNativeSetReloadNextTipsImage;
    core.SetScriptFunction(&sIFuncInfo);

    sIFuncInfo.nArguments = 0;
    sIFuncInfo.pFuncName = "ReloadProgressStart";
    sIFuncInfo.pReturnValueName = "void";
    sIFuncInfo.pFuncAddress = slNativeReloadProgressStart;
    core.SetScriptFunction(&sIFuncInfo);

    sIFuncInfo.nArguments = 0;
    sIFuncInfo.pFuncName = "ReloadProgressUpdate";
    sIFuncInfo.pReturnValueName = "void";
    sIFuncInfo.pFuncAddress = slNativeReloadProgressUpdate;
    core.SetScriptFunction(&sIFuncInfo);

    sIFuncInfo.nArguments = 0;
    sIFuncInfo.pFuncName = "ReloadProgressEnd";
    sIFuncInfo.pReturnValueName = "void";
    sIFuncInfo.pFuncAddress = slNativeReloadProgressEnd;
    core.SetScriptFunction(&sIFuncInfo);

    sIFuncInfo.nArguments = 1;
    sIFuncInfo.pFuncName = "SystemDelay";
    sIFuncInfo.pReturnValueName = "void";
    sIFuncInfo.pFuncAddress = slNativeSleep;
    core.SetScriptFunction(&sIFuncInfo);

    sIFuncInfo.nArguments = 1;
    sIFuncInfo.pFuncName = "ExecuteTechnique";
    sIFuncInfo.pReturnValueName = "void";
    sIFuncInfo.pFuncAddress = slNativeExecuteTechnique;
    core.SetScriptFunction(&sIFuncInfo);

    sIFuncInfo.nArguments = 0;
    sIFuncInfo.pFuncName = "GetNextLineString";
    sIFuncInfo.pReturnValueName = "string";
    sIFuncInfo.pFuncAddress = slGetNextLineString;
    core.SetScriptFunction(&sIFuncInfo);

    return true;
}

namespace
{
uint32_t FadeCharacter(VS_STACK *stack, float alpha)
{
    float seconds = 0.0f;
    static_cast<VDATA *>(stack->Pop())->Get(seconds);
    auto *character = (VDATA *)static_cast<VDATA *>(stack->Pop())->GetVarPointer(); // the character object
    auto *model = character ? dynamic_cast<Character *>(core.GetEntityPointer(character->GetEntityID())) : nullptr;
    if (model)
        model->FadeVisual(alpha, seconds);
    static_cast<VDATA *>(stack->Push())->Set(int32_t{model != nullptr});
    return IFUNCRESULT_OK;
}
// The first build of the game with outfits has no skins to choose from and declares these natives with other parameters
// (IFUNCINFO::pOtherDeclaration: the call has dropped the arguments).
uint32_t NoSkinName(VS_STACK *stack)
{
    static_cast<VDATA *>(stack->Push())->Set(std::string());
    return IFUNCRESULT_OK;
}

uint32_t NoPreview(VS_STACK *stack)
{
    static_cast<VDATA *>(stack->Push())->Set(int32_t{0});
    return IFUNCRESULT_OK;
}

std::string PopText(VS_STACK *stack)
{
    const char *value = nullptr;
    static_cast<VDATA *>(stack->Pop())->Get(value);
    return value ? value : "";
}

bool PopFlag(VS_STACK *stack)
{
    int32_t value = 0;
    static_cast<VDATA *>(stack->Pop())->Get(value);
    return value != 0;
}

uint32_t PushText(VS_STACK *stack, const std::string &text)
{
    static_cast<VDATA *>(stack->Push())->Set(text);
    return IFUNCRESULT_OK;
}

// CharacterVisual_SkinOwner(id, heroModels)
uint32_t SkinOwner(VS_STACK *stack)
{
    const std::string models = PopText(stack), id = PopText(stack);
    return PushText(stack, storm::location::GameSkins().Owner(id, models));
}

// CharacterVisual_CostumeSkinItem(owner, item worn over the clothes)
uint32_t CostumeSkinItem(VS_STACK *stack)
{
    const std::string item = PopText(stack), owner = PopText(stack);
    return PushText(stack, storm::location::GameSkins().CostumeItem(owner, item));
}

// CharacterVisual_SkinCatalogueDirectory(of an item, owner or item, costume item)
uint32_t SkinCatalogueDirectory(VS_STACK *stack)
{
    const std::string costume = PopText(stack), owner = PopText(stack);
    const bool ofItem = PopFlag(stack);
    return PushText(stack, storm::location::GameSkins().Catalogue(ofItem, owner, costume));
}

// CharacterVisual_SkinName(of an item, owner or item, costume item, skin, model, language)
uint32_t SkinName(VS_STACK *stack)
{
    const std::string language = PopText(stack), model = PopText(stack), skin = PopText(stack);
    const std::string costume = PopText(stack), owner = PopText(stack);
    const bool ofItem = PopFlag(stack);
    const auto &skins = storm::location::GameSkins();
    return PushText(stack, skins.Name(skins.Catalogue(ofItem, owner, costume), skin, model, language));
}

// The textures of a character's model in a skin ("": its own ones); nullopt: it has no such skin.
std::optional<ModelTextures> SkinnedTextures(const std::string &owner, const std::string &costume,
                                             const std::string &model, const std::string &skin)
{
    ModelTextures textures{"characters\\", {}};
    if (skin.empty())
        return textures;
    const auto &skins = storm::location::GameSkins();
    auto replaced = skins.Textures(skins.Catalogue(false, owner, costume), skin, model);
    if (!replaced)
        return std::nullopt;
    textures.replaced = std::move(*replaced);
    return textures;
}

// CharacterVisual_SetOutfitPreviewSkin(preview, of an item, owner or item, costume item, model, skin); the screen is
// told by the event SkinsPreviewUpdated(of an item, success).
uint32_t SetOutfitPreviewSkin(VS_STACK *stack)
{
    const std::string skin = PopText(stack), model = PopText(stack), costume = PopText(stack), owner = PopText(stack);
    const bool ofItem = PopFlag(stack);
    auto *preview = (VDATA *)static_cast<VDATA *>(stack->Pop())->GetVarPointer();
    bool shown = ofItem && skin.empty();
    if (ofItem && !shown)
        storm::location::ReportNotImplemented("CharacterVisual_SetOutfitPreviewSkin of a hat",
                                              "a hat keeps its own look");
    if (auto *body = !ofItem && preview ? dynamic_cast<MODEL *>(core.GetEntityPointer(preview->GetEntityID())) : nullptr)
        if (auto textures = SkinnedTextures(owner, costume, model, skin))
            shown = body->GetNode(0)->Repaint(std::move(*textures), body->GetNode(0)->TexturePath(), {});
    if (shown)
        core.PostEvent("SkinsPreviewUpdated", 0, "ll", int32_t{ofItem}, 1);
    static_cast<VDATA *>(stack->Push())->Set(int32_t{shown});
    return IFUNCRESULT_OK;
}

// The body of an outfit preview: the character's model and animation, placed in the world and drawn like a character.
bool ShowPreviewBody(entid_t body, const std::string &model, const std::string &animation, ModelTextures textures,
                     const glm::mat4 &place)
{
    auto *entity = dynamic_cast<MODEL *>(core.GetEntityPointer(body));
    if (!entity)
        return false;
    auto *geometry = static_cast<VGEOMETRY *>(core.GetService("geometry"));
    geometry->SetTextures(std::move(textures));
    const bool loaded = core.Send_Message(body, "ls", MSG_MODEL_LOAD_GEO, ("characters\\" + model).c_str()) != 0;
    geometry->SetTexturePath("");
    if (!loaded || !core.Send_Message(body, "ls", MSG_MODEL_LOAD_ANI, animation.c_str()))
    {
        core.Trace("Outfit preview: the model '%s' or its animation '%s' is not loaded", model.c_str(),
                   animation.c_str());
        return false;
    }
    entity->mtx = place;
    ActionPlayer &player = entity->GetAnimation()->Player(0);
    if (player.SetAction("idle_1") || player.SetAction("idle"))
        player.Play();
    core.AddToLayer(REALIZE, body, 20);
    core.AddToLayer(SUN_TRACE, body, 10);
    return true;
}

// CharacterVisual_InitOutfitPreview(body, attachments, characterId, costumeItem, model, animation, hatItem, hat, skin,
// hatSkin, x, y, z, angle)
uint32_t InitOutfitPreview(VS_STACK *stack)
{
    const auto number = [stack] {
        float value = 0.0f;
        static_cast<VDATA *>(stack->Pop())->Get(value);
        return value;
    };
    const float angle = number();
    const float z = number();
    const float y = number();
    const float x = number();
    const std::string hatSkin = PopText(stack), skin = PopText(stack), hat = PopText(stack);
    PopText(stack); // the hat's item
    const std::string animation = PopText(stack), model = PopText(stack), costume = PopText(stack);
    const std::string owner = PopText(stack);
    auto *attachments = (VDATA *)static_cast<VDATA *>(stack->Pop())->GetVarPointer();
    auto *body = (VDATA *)static_cast<VDATA *>(stack->Pop())->GetVarPointer();

    if (!hatSkin.empty())
        storm::location::ReportNotImplemented("CharacterVisual_InitOutfitPreview with a hat's skin",
                                              "a hat keeps its own look");
    auto textures = SkinnedTextures(owner, costume, model, skin);
    const bool shown = body && textures &&
                       ShowPreviewBody(body->GetEntityID(), model, animation, std::move(*textures),
                                       storm::math::eulerMatrix(0.0f, angle, 0.0f, x, y, z));
    // As a character's hat is put on (BLADE::AddTieItem).
    if (shown && !hat.empty() && attachments)
        core.Send_Message(attachments->GetEntityID(), "lilss", 1001, body->GetEntityID(), 0, hat.c_str(), "hat");
    static_cast<VDATA *>(stack->Push())->Set(int32_t{shown});
    return IFUNCRESULT_OK;
}
} // namespace

bool ScriptCharacterVisualLibrary::Init()
{
    IFUNCINFO info;
    info.nArguments = 2;
    info.pReturnValueName = "int";
    info.pFuncName = "CharacterVisual_FadeOut";
    info.pFuncAddress = [](VS_STACK *stack) { return FadeCharacter(stack, 0.0f); };
    core.SetScriptFunction(&info);
    info.pFuncName = "CharacterVisual_FadeIn";
    info.pFuncAddress = [](VS_STACK *stack) { return FadeCharacter(stack, 1.0f); };
    core.SetScriptFunction(&info);

    info.pReturnValueName = "string";
    info.pFuncName = "CharacterVisual_SkinOwner";
    info.pFuncAddress = SkinOwner;
    core.SetScriptFunction(&info);
    info.pFuncName = "CharacterVisual_CostumeSkinItem";
    info.pFuncAddress = CostumeSkinItem;
    core.SetScriptFunction(&info);
    info.nArguments = 3;
    info.pFuncName = "CharacterVisual_SkinCatalogueDirectory";
    info.pFuncAddress = SkinCatalogueDirectory;
    core.SetScriptFunction(&info);
    info.nArguments = 6;
    info.pFuncName = "CharacterVisual_SkinName";
    info.pFuncAddress = SkinName;
    info.pOtherDeclaration = NoSkinName;
    core.SetScriptFunction(&info);
    info.pReturnValueName = "int";
    info.pFuncName = "CharacterVisual_SetOutfitPreviewSkin";
    info.pFuncAddress = SetOutfitPreviewSkin;
    info.pOtherDeclaration = NoPreview;
    core.SetScriptFunction(&info);
    info.nArguments = 14;
    info.pFuncName = "CharacterVisual_InitOutfitPreview";
    info.pFuncAddress = InitOutfitPreview;
    core.SetScriptFunction(&info);
    return true;
}
