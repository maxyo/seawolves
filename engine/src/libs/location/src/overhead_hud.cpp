#include "overhead_hud.hpp"

#include "character.h"
#include "core.h"
#include "location.h"
#include "locator_array.h"
#include "renderer.h"
#include "string_compare.hpp"
#include "v_data.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace storm::location
{
namespace
{

// The rows of LocEfx\bars.tga, 16 rows of 1/16 each, counted from 1.
constexpr int kRowHp = 1;            // red
constexpr int kRowEnergy = 2;        // blue
constexpr int kRowTrail = 3;         // white: the hit points lost, waiting
constexpr int kRowTrailCritical = 4; // gold: lost to a critical hit
constexpr int kRowHeal = 5;          // light red: the heal's projection while the heal is fresh
constexpr int kRowFaded = 6;         // dark red: the heal's projection later, the trail while it shrinks
constexpr int kRowPoisonHeal = 7;    // light green
constexpr int kRowPoisonHp = 8;      // green
constexpr int kRowPoisonFaded = 9;   // dark green
constexpr float kRow = 1.0f / 16.0f;
// The serif: a black tick in the middle of the last row
constexpr float kSerifU0 = 0.475f, kSerifU1 = 0.525f, kSerifV0 = 0.9375f;

constexpr float kMaxViewDist = 12.0f;
constexpr float kFadeFromRelativeDist = 0.8f;
constexpr int32_t kMaxSerifs = 20;

struct Vertex
{
    glm::vec3 p;
    float rhw;
    uint32_t c;
    float u, v;
};

struct Quad
{
    float x, y, w, h;
    float u0, v0, u1, v1;
};

Quad RowFill(float x, float y, float w, float h, float fill, int row)
{
    return {x, y, w * fill, h, 0.0f, (row - 1) * kRow, fill, row * kRow};
}

class QuadBatch
{
  public:
    QuadBatch(const math::ProjectedPoint &at, uint32_t color) : z_(at.z), rhw_(at.rhw), color_(color)
    {
    }

    void Add(const Quad &q)
    {
        const Vertex v0{{q.x, q.y, z_}, rhw_, color_, q.u0, q.v0};
        const Vertex v1{{q.x + q.w, q.y, z_}, rhw_, color_, q.u1, q.v0};
        const Vertex v2{{q.x, q.y + q.h, z_}, rhw_, color_, q.u0, q.v1};
        const Vertex v3{{q.x + q.w, q.y + q.h, z_}, rhw_, color_, q.u1, q.v1};
        vertices_[count_++] = v0;
        vertices_[count_++] = v1;
        vertices_[count_++] = v2;
        vertices_[count_++] = v2;
        vertices_[count_++] = v1;
        vertices_[count_++] = v3;
    }

    void Draw(VRenderer &rs, int32_t texture)
    {
        if (count_ == 0 || texture < 0)
            return;
        rs.TextureSet(0, texture);
        rs.DrawPrimitiveUP(D3DPT_TRIANGLELIST, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, count_ / 3,
                           vertices_.data(), sizeof(Vertex), "LocationModelBlend");
        count_ = 0;
    }

  private:
    float z_, rhw_;
    uint32_t color_;
    // background or mark: 1 quad; bars: heal, trail, hp, energy and up to 20 serifs
    std::array<Vertex, 6 * (4 + kMaxSerifs)> vertices_{};
    uint32_t count_ = 0;
};

float ScriptFloat(const char *event, entid_t chr, float otherwise)
{
    float value = otherwise;
    if (VDATA *answer = core.Event(event, "i", chr); !answer || !answer->Get(value))
        return otherwise;
    return value;
}

// The per-frame step of a change that takes `seconds`, counted in frames as the original engine does.
float FrameStep(float seconds)
{
    int32_t fps = static_cast<int32_t>(core.EngineFps());
    if (fps < 1)
        fps = 60;
    return 1.0f / (static_cast<float>(fps) * seconds);
}

} // namespace

OverheadHud::~OverheadHud()
{
    if (!rs_)
        return;
    for (const auto &[path, texture] : textures_)
        rs_->TextureRelease(texture);
    if (marksFont_ >= 0)
        rs_->UnloadFont(marksFont_);
    if (pointerFont_ && *pointerFont_ >= 0)
        rs_->UnloadFont(*pointerFont_);
}

void OverheadHud::SetRenderer(VRenderer *rs)
{
    rs_ = rs;
}

bool OverheadHud::Active() const
{
    return scriptsAnswer_.value_or(false);
}

int32_t OverheadHud::Texture(std::string_view path)
{
    const std::string key(path);
    if (const auto it = textures_.find(key); it != textures_.end())
        return it->second;
    const int32_t texture = rs_ ? rs_->TextureCreate(key.c_str()) : -1;
    textures_.emplace(key, texture);
    return texture;
}

OverheadHud::State &OverheadHud::StateOf(entid_t chr)
{
    return states_[chr];
}

void OverheadHud::ReadParams(ATTRIBUTES *location)
{
    params_ = {};
    ATTRIBUTES *p = location ? location->GetAttributeClass("bar_params") : nullptr;
    if (!p)
        return;
    params_.targetScale = p->GetAttributeAsFloat("target_scale", params_.targetScale);
    params_.scaleTime = p->GetAttributeAsFloat("scale_time", params_.scaleTime);
    params_.textAlphaTime = p->GetAttributeAsFloat("text_alpha_time", params_.textAlphaTime);
    params_.damageTime = p->GetAttributeAsFloat("damage_time", params_.damageTime);
    params_.damageTimeMin = p->GetAttributeAsFloat("damage_time_min", params_.damageTimeMin);
    params_.activeHealTime = p->GetAttributeAsFloat("active_heal_time", params_.activeHealTime);
    params_.hpSerifWidth = p->GetAttributeAsFloat("hp_serif_width", params_.hpSerifWidth);
    params_.energySerifWidth = p->GetAttributeAsFloat("energy_serif_width", params_.energySerifWidth);
    params_.barScale = p->GetAttributeAsFloat("bar_scale", params_.barScale);
    params_.archetypeScale = p->GetAttributeAsFloat("archetype_scale", params_.archetypeScale);
    if (const char *align = p->GetAttribute("archetype_align"))
        params_.archetypeAlign = align;
    params_.archetypeOffset = p->GetAttributeAsFloat("archetype_offset", params_.archetypeOffset);
    params_.textScale = p->GetAttributeAsFloat("text_scale", params_.textScale);
    params_.textOffset = p->GetAttributeAsFloat("text_offset", params_.textOffset);
    params_.barExtension = p->GetAttributeAsFloat("bar_extension", params_.barExtension);
    // Times divide: the original engine puts its defaults back for the non-positive ones.
    const Params defaults;
    if (params_.scaleTime <= 0.0f)
        params_.scaleTime = defaults.scaleTime;
    if (params_.textAlphaTime <= 0.0f)
        params_.textAlphaTime = defaults.textAlphaTime;
    if (params_.damageTime <= 0.0f)
        params_.damageTime = defaults.damageTime;
}

void OverheadHud::SmoothDamage(entid_t chr, float hpBefore, bool critical)
{
    State &s = StateOf(chr);
    // A hit while the trail already shrinks joins it.
    if (s.damageTimer > params_.damageTimeMin)
        return;
    s.critical = critical;
    if (s.damageTimer < 0.0f && s.trail < 0.0f)
        s.trail = hpBefore;
    s.damageTimer = 0.0f;
}

void OverheadHud::ActiveHeal(entid_t chr)
{
    StateOf(chr).healTimer = 0.0f;
}

void OverheadHud::SetBarTexture(entid_t chr, std::string_view path)
{
    StateOf(chr).barTexture = Texture(path);
}

void OverheadHud::SetArchetypeTexture(entid_t chr, std::string_view path)
{
    StateOf(chr).archetypeTexture = Texture(path);
}

void OverheadHud::SetArchetypeMarkMode(int32_t mode)
{
    archetypeMode_ = mode;
}

void OverheadHud::Update(const Character &chr, float dt)
{
    if (scriptsAnswer_ == false)
        return;
    const entid_t id = chr.GetId();
    float curHp = -1.0f;
    {
        VDATA *answer = core.Event("Character_GetCurHP", "i", id);
        if (!scriptsAnswer_)
        {
            scriptsAnswer_ = answer != nullptr;
            if (!answer)
                return;
            spdlog::info("location: the scripts answer Character_GetCurHP: overhead bars with damage trail and heal");
            barsTexture_ = Texture("LocEfx\\bars.tga");
            backTexture_ = Texture("LocEfx\\bars_back.tga");
            stunTexture_ = Texture("LocEfx\\stun.tga");
        }
        if (answer)
            answer->Get(curHp);
    }
    float maxHp = ScriptFloat("Character_GetMaxHP", id, -1.0f);
    State &s = StateOf(id);
    CharacterVitals &v = s.vitals.emplace();
    v.hpSegments = std::clamp(static_cast<int32_t>(std::round(maxHp / params_.hpSerifWidth) - 1.0f), 0, kMaxSerifs);
    if (curHp < 0.0f || maxHp <= 0.0f)
        curHp = maxHp = 0.0f;
    else
        v.hp = curHp / maxHp;
    v.curHp = static_cast<int32_t>(curHp);
    v.maxHp = static_cast<int32_t>(maxHp);
    v.heal = ScriptFloat("Character_GetRelHeal", id, 0.0f);

    if (s.healTimer < 0.0f || v.heal <= 0.0f || maxHp <= 0.0f)
    {
        v.healActive = s.healTimer >= 0.0f;
    }
    else
    {
        s.healTimer += dt;
        v.healActive = s.healTimer < params_.activeHealTime;
        if (!v.healActive)
            s.healTimer = -1.0f;
    }
    // A heal on the way replaces the damage trail.
    if (v.heal > 0.0f)
        s.damageTimer = s.trail = -1.0f;

    if (s.damageTimer >= 0.0f && v.heal <= 0.0f && maxHp > 0.0f)
    {
        s.damageTimer += dt;
        if (s.damageTimer > params_.damageTimeMin)
        {
            v.trailMoving = true;
            s.critical = false;
            s.trail -= (s.trail - curHp) * FrameStep(params_.damageTime);
        }
        if (curHp < s.trail)
            v.trail = s.trail / maxHp;
        else
            s.damageTimer = s.trail = -1.0f;
    }
    v.critical = s.critical;

    int32_t poisoned = 0;
    if (VDATA *answer = core.Event("Character_IsPoisoned", "i", id))
        answer->Get(poisoned);
    v.poisoned = poisoned != 0;
    const float energy = ScriptFloat("Character_GetCurEnergy", id, -1.0f);
    const float maxEnergy = ScriptFloat("Character_GetMaxEnergy", id, -1.0f);
    v.energy = energy < 0.0f || maxEnergy <= 0.0f ? 0.0f : energy / maxEnergy;
    v.energySegments =
        std::clamp(static_cast<int32_t>(std::round(maxEnergy / params_.energySerifWidth) - 1.0f), 0, kMaxSerifs);
    v.curEnergy = static_cast<int32_t>(std::max(energy, 0.0f));
    v.maxEnergy = static_cast<int32_t>(std::max(maxEnergy, 0.0f));
    v.stun = chr.StunIcon();
}

const CharacterVitals *OverheadHud::VitalsOf(entid_t chr) const
{
    const auto found = states_.find(chr);
    return found != states_.end() && found->second.vitals ? &*found->second.vitals : nullptr;
}

std::optional<CharacterVitals> CharacterVitalsOf(entid_t chr)
{
    if (!dynamic_cast<Character *>(core.GetEntityPointer(chr)))
        return std::nullopt;
    auto *location = static_cast<Location *>(core.GetEntityPointer(core.GetEntityId("location")));
    const CharacterVitals *vitals = location ? location->GetOverheadHud().VitalsOf(chr) : nullptr;
    return vitals ? std::optional(*vitals) : std::nullopt;
}

bool OverheadHud::Submit(const Character &chr, float alpha)
{
    if (!Active())
        return false;
    if (chr.IsDead())
        return true;
    const entid_t id = chr.GetId();
    State &s = StateOf(id);
    // The player's target grows to target_scale and shows its hit points; the others shrink back.
    const bool attack = id == attackTarget_;
    const float scaleStep = FrameStep(params_.scaleTime);
    const float textStep = FrameStep(params_.textAlphaTime);
    if (attack)
    {
        if (s.scale < params_.targetScale)
            s.scale += scaleStep * (params_.targetScale - 1.0f);
        s.scale = std::min(s.scale, params_.targetScale);
        s.textAlpha = std::min(s.textAlpha + textStep, 1.0f);
    }
    else
    {
        if (s.scale > 1.0f)
            s.scale -= scaleStep;
        s.scale = std::max(s.scale, 1.0f);
        s.textAlpha = std::max(s.textAlpha - textStep, 0.0f);
    }

    alpha = std::clamp(alpha, 0.0f, 1.0f);
    if (numEntries_ >= entries_.size() || alpha < 1.0f / 255.0f || !s.vitals)
        return true;
    glm::vec3 pos;
    chr.GetPosition(pos);
    entries_[numEntries_++] = {
        pos + glm::vec3(0.0f, 2.0f, 0.0f),   alpha * 255.0f,     *s.vitals,     attack, s.scale, s.textAlpha,
        s.barTexture.value_or(backTexture_), s.archetypeTexture, chr.StunIcon()};
    return true;
}

void OverheadHud::Draw(Location &location, bool drawBars, const Character *attackTarget)
{
    attackTarget_ = attackTarget ? attackTarget->GetId() : invalid_entity;
    ReadParams(location.AttributesPointer);
    if (++drawsSincePrune_ >= 256)
    {
        drawsSincePrune_ = 0;
        std::erase_if(states_, [](const auto &state) { return core.GetEntityPointer(state.first) == nullptr; });
    }
    if (numEntries_ == 0 || !rs_)
        return;

    glm::mat4 view, prj;
    D3DVIEWPORT9 vp;
    rs_->GetTransform(D3DTS_VIEW, math::d3dMatrix(view));
    rs_->GetTransform(D3DTS_PROJECTION, math::d3dMatrix(prj));
    const glm::mat4 mtx = prj * view;
    math::invertRigid(view);
    rs_->GetViewport(&vp);

    struct Visible
    {
        math::ProjectedPoint at;
        uint32_t alpha;
        const Entry *entry;
    };
    std::array<Visible, std::tuple_size_v<decltype(entries_)>> visible;
    size_t numVisible = 0;
    for (size_t i = 0; i < numEntries_; ++i)
    {
        const Entry &e = entries_[i];
        const float dist2 = math::lengthSquared(e.pos - math::pos(view));
        if (dist2 >= kMaxViewDist * kMaxViewDist)
            continue;
        if (glm::dot(e.pos, math::vz(view)) < glm::dot(math::vz(view), math::pos(view)))
            continue;
        float k = std::sqrt(dist2) / kMaxViewDist;
        k = k > kFadeFromRelativeDist ? 1.0f - (k - kFadeFromRelativeDist) / (1.0f - kFadeFromRelativeDist) : 1.0f;
        const auto alpha = static_cast<uint32_t>(k * e.alpha);
        if (alpha == 0)
            continue;
        math::ProjectedPoint at;
        math::projectPoints(mtx, &e.pos, &at, 1, vp.Width * 0.5f, vp.Height * 0.5f, sizeof(glm::vec3),
                            sizeof(math::ProjectedPoint));
        visible[numVisible++] = {at, alpha, &e};
    }
    // Far to near
    std::sort(visible.begin(), visible.begin() + numVisible,
              [](const Visible &a, const Visible &b) { return a.at.z > b.at.z; });

    const Params &p = params_;
    for (size_t i = 0; i < numVisible; ++i)
    {
        const math::ProjectedPoint &at = visible[i].at;
        const Entry &e = *visible[i].entry;
        // LocationModelBlend modulates by twice the vertex colour: 0x7f7f7f leaves the texture's colours.
        const uint32_t color = (visible[i].alpha << 24) | 0x7f7f7f;
        float width = at.rhw * 401.92f;
        float height = at.rhw * 50.24f;
        if (width > vp.Width * 0.1f)
        {
            const float k = vp.Width * 0.1f / width;
            width *= k;
            height *= k;
        }
        const float halfW = width * e.scale * p.barScale;
        const float halfH = height * e.scale * p.barScale;
        const float fullW = halfW * 2.0f;
        const float arch = e.scale * height * p.archetypeScale;
        const float x0 = at.x - halfW;
        const float top = at.y - halfH;

        float archX = at.x;
        float archY = at.y;
        if (drawBars)
            archX = at.x - halfW - arch;
        if (storm::iEquals(p.archetypeAlign, "top"))
            archY = top + arch;
        else if (storm::iEquals(p.archetypeAlign, "bottom"))
            archY = at.y + halfH - arch;

        if (drawBars)
        {
            QuadBatch back(at, color);
            back.Add({x0, top, fullW, halfH * 2.0f, 0.0f, 0.0f, 1.0f, 1.0f});
            back.Draw(*rs_, e.barTexture);

            QuadBatch bars(at, color);
            if (e.v.heal > 0.0f)
            {
                const int row = e.v.poisoned ? (e.v.healActive ? kRowPoisonHeal : kRowPoisonFaded)
                                             : (e.v.healActive ? kRowHeal : kRowFaded);
                bars.Add(RowFill(x0, top, fullW, halfH, e.v.heal, row));
            }
            if (e.v.heal <= 0.0f && e.v.trail > 0.0f)
            {
                const int row = e.v.trailMoving ? (e.v.poisoned ? kRowPoisonFaded : kRowFaded)
                                                : (e.v.critical ? kRowTrailCritical : kRowTrail);
                Quad q = RowFill(x0, top, fullW, halfH, e.v.trail, row);
                // A critical hit's loss stands out of the bar by bar_extension.
                if (p.barExtension > 1.0f && e.v.critical && e.v.trail - e.v.hp > 0.0f)
                {
                    q.y = at.y - halfH * p.barExtension;
                    q.x = x0 + fullW * e.v.hp;
                    q.w = fullW * (e.v.trail - e.v.hp);
                    q.h = top + halfH * p.barExtension - q.y;
                    q.u0 = e.v.hp;
                }
                bars.Add(q);
            }
            bars.Add(RowFill(x0, top, fullW, halfH, e.v.hp, e.v.poisoned ? kRowPoisonHp : kRowHp));
            bars.Add(RowFill(x0, at.y, fullW, halfH, e.v.energy, kRowEnergy));
            for (int32_t n = 0; n < e.v.hpSegments; ++n)
            {
                const float x = (n + 1) * (fullW / (e.v.hpSegments + 1.0f)) + x0 - halfW * 0.025f;
                bars.Add({x, top, halfW * 0.05f, halfH, kSerifU0, kSerifV0, kSerifU1, 1.0f});
            }
            bars.Draw(*rs_, barsTexture_);

            // The stun icon above the bar's left end, fading with the stun.
            if (e.stun > 0.0f)
            {
                const auto stunAlpha = static_cast<uint32_t>(std::min(e.stun, 1.0f) * visible[i].alpha);
                QuadBatch stun(at, (stunAlpha << 24) | 0x7f7f7f);
                stun.Add({x0, top - arch, arch, arch, 0.0f, 0.0f, 1.0f, 1.0f});
                stun.Draw(*rs_, stunTexture_);
            }
            if (e.textAlpha > 0.0f)
                location.Print(e.pos + glm::vec3(0.0f, p.textOffset, 0.0f), kMaxViewDist, 0, e.textAlpha, 0xffffffff,
                               halfW * p.textScale / 256.0f, "%d/%d", e.v.curHp, e.v.maxHp);
        }
        if (archetypeMode_ == 2 || (archetypeMode_ == 1 && e.attack))
        {
            QuadBatch mark(at, color);
            mark.Add({archX - arch + arch * p.archetypeOffset, archY - arch, arch * 2.0f, arch * 2.0f, 0.0f, 0.0f, 1.0f,
                      1.0f});
            mark.Draw(*rs_, e.archetypeTexture);
        }
    }
    numEntries_ = 0;
}

void OverheadHud::SetDialogMarkMode(bool on)
{
    dialogMode_ = on;
}

void OverheadHud::SetAttackMarkMode(bool on)
{
    attackMode_ = on;
}

void OverheadHud::SetDeadMarkMode(bool on)
{
    deadMode_ = on;
}

void OverheadHud::MarkDialogCharacter(entid_t chr)
{
    if (dialogMode_)
        dialogCharacter_ = chr;
}

bool OverheadHud::MarksActive() const
{
    return dialogMode_ || attackMode_ || deadMode_;
}

void OverheadHud::ReadMarkParams(Location &location)
{
    markParamsRead_ = true;
    if (rs_)
    {
        marksFont_ = rs_->LoadFont("markers_chars");
        if (marksFont_ < 0)
            spdlog::error("location: font 'markers_chars' not found: the marks over characters use the default font");
    }
    // The scripts write the marks' looks into the location's attributes.
    core.Event("GetCharacterMarksParams", "i", location.GetId());
    ATTRIBUTES *a = location.AttributesPointer;
    if (!a)
        return;
    const auto read = [a](const char *name, Mark &mark) -> ATTRIBUTES * {
        ATTRIBUTES *m = a->GetAttributeClass(name);
        if (!m)
            return nullptr;
        mark.height = m->GetAttributeAsFloat("height", mark.height);
        mark.color = m->GetAttributeAsDword("color", mark.color);
        mark.scale = m->GetAttributeAsFloat("scale", mark.scale);
        return m;
    };
    read("dialog_mark", dialogMark_);
    read("attack_mark", attackMark_);
    if (ATTRIBUTES *dead = read("dead_mark", deadMark_))
        deadMarkTime_ = dead->GetAttributeAsFloat("timer", deadMarkTime_);
}

void OverheadHud::DrawMarks(Location &location, const Character *attackTarget, float dt)
{
    if (!markParamsRead_)
        ReadMarkParams(location);
    const entid_t target = attackTarget ? attackTarget->GetId() : invalid_entity;
    // The target the player fought until this frame has just died.
    if (deadMode_ && lastTarget_ != invalid_entity && lastTarget_ != target)
    {
        const auto *chr = static_cast<Character *>(core.GetEntityPointer(lastTarget_));
        if (chr && chr->IsDead())
        {
            deadCharacter_ = lastTarget_;
            deadMarkLeft_ = deadMarkTime_;
        }
    }
    lastTarget_ = target;

    const int32_t font = marksFont_ >= 0 ? marksFont_ : FONT_DEFAULT;
    const auto draw = [&](entid_t id, const Mark &mark, const char *glyph) {
        const auto *chr = static_cast<Character *>(core.GetEntityPointer(id));
        if (!chr)
            return;
        glm::vec3 pos;
        chr->GetPosition(pos);
        location.PrintText(font, pos + glm::vec3(0.0f, mark.height, 0.0f), 20.0f, 0, 1.0f, mark.color, mark.scale,
                           glyph);
    };
    if (dialogMode_ && dialogCharacter_ != invalid_entity)
        draw(dialogCharacter_, dialogMark_, "1");
    if (attackMode_ && target != invalid_entity)
        draw(target, attackMark_, "1");
    if (deadMarkLeft_ >= 0.0f)
    {
        draw(deadCharacter_, deadMark_, "2");
        deadMarkLeft_ -= dt;
    }
}

void OverheadHud::DrawQuestPointers(LocatorArray &group)
{
    if (!rs_)
        return;
    int32_t first = 0;
    while (first < group.Num() && !group.HasQuestPointer(first))
        ++first;
    if (first == group.Num())
        return;
    if (!pointerFont_)
    {
        pointerFont_ = rs_->LoadFont("markers");
        if (*pointerFont_ < 0)
            spdlog::error("location: font 'markers' not found: quest pointers use the default font");
    }
    const int32_t font = *pointerFont_ >= 0 ? *pointerFont_ : FONT_DEFAULT;

    glm::mat4 view, prj;
    rs_->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    rs_->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(prj));
    const glm::mat4 mtx = prj * view;
    storm::math::invertRigid(view);
    const glm::vec3 camera = storm::math::pos(view);
    const glm::vec3 forward = storm::math::vz(view);
    D3DVIEWPORT9 vp;
    rs_->GetViewport(&vp);
    const int32_t fontHeight = rs_->CharHeight(font);
    // Caribbean Legend places the glyph by half the width of a distance text in the first font.
    const int32_t halfWidth = rs_->StringWidth("10 m", FONT_DEFAULT, 1.0f) / 2;

    const std::string_view name = group.GetGroupName();
    const bool item = storm::iEquals(name, "item");
    const bool event = storm::iEquals(name, "event");
    const bool box = storm::iEquals(name, "box");
    // Pickups and chests: a small dot seen only close by, without the distance.
    const bool near = item || event || box || storm::iEquals(name, "randitem");
    for (int32_t i = first; i < group.Num(); ++i)
    {
        if (!group.HasQuestPointer(i))
            continue;
        const float radius = group.GetLocatorRadius(i);
        float lift = radius * 15.0f;
        if (item)
        {
            const char *locator = group.LocatorName(i);
            lift = locator && std::strstr(locator, "flower") ? radius : radius * 0.2f;
        }
        else if (event)
            lift = radius * 0.2f;
        else if (box)
            lift = radius * 0.7f;
        if (lift <= 0.0f)
            continue;
        lift = std::min(lift, 1.5f);
        glm::vec3 pos;
        group.GetLocatorPos(i, pos.x, pos.y, pos.z);
        if (glm::dot(forward, pos) < glm::dot(forward, camera))
            continue;
        const float dist = glm::length(pos - camera);
        if (near ? dist > 7.0f : dist < 1.0f)
            continue;
        pos.y += lift;
        storm::math::ProjectedPoint screen;
        storm::math::projectPoints(mtx, &pos, &screen, 1, vp.Width * 0.5f, vp.Height * 0.5f, sizeof(glm::vec3),
                                   sizeof(storm::math::ProjectedPoint));
        rs_->Print(font, 0xffffffff, static_cast<int32_t>(screen.x - halfWidth),
                   static_cast<int32_t>(screen.y - fontHeight), "%s", near ? "." : "!");
        if (!near && dist >= 10.0f)
            rs_->Print(static_cast<int32_t>(screen.x), static_cast<int32_t>(screen.y), "%.0f m", dist);
    }
}

} // namespace storm::location
