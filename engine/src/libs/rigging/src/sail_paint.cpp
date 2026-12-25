// The paint of a ship's sails: the emblems of its data and the requests of a paint screen (MSG_SAIL_PAINT).
#include "sail.h"

#include "core.h"
#include "file_name.hpp"
#include "math_inlines.h"
#include "string_compare.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <string>
#include <vector>

using storm::rigging::SailEmblem;
using storm::rigging::SailFace;

namespace
{

constexpr SailFace kFaces[] = {SailFace::Front, SailFace::Back};

// The attribute of a face in a ship's saved paint.
const char *FaceName(SailFace face)
{
    return face == SailFace::Front ? "front" : "back";
}

std::string Text(const ATTRIBUTES &attributes, const char *name)
{
    const ATTRIBUTES *const found = attributes.GetAttributeClass(name);
    return found ? found->GetValue() : std::string();
}

// The picture's texture; `id` is its folder and name in the game's folder of emblems, "pirate/pir_1". -1, logged: it
// cannot be drawn.
int32_t CreateEmblemTexture(VRenderer &renderer, const std::string &id)
{
    const size_t slash = id.find('/');
    const std::string folder = id.substr(0, slash), name = slash == std::string::npos ? "" : id.substr(slash + 1);
    if (!storm::IsFileName(folder) || !storm::IsFileName(name))
    {
        spdlog::error("sail emblem: '{}' is not a name in the folder of emblems", id);
        return -1;
    }
    const std::string file = "resource\\skins\\ships\\emblems\\" + folder + '\\' + name + ".dds";
    const int32_t texture = renderer.TextureCreate(file.c_str());
    if (texture < 0)
        spdlog::error("sail emblem: {} cannot be loaded", file);
    return texture;
}

SailEmblem ReadPlacement(const ATTRIBUTES &emblem)
{
    const SailEmblem usual;
    return {{emblem.GetAttributeAsFloat("x", usual.centre.x), emblem.GetAttributeAsFloat("y", usual.centre.y)},
            emblem.GetAttributeAsFloat("size", usual.size)};
}

} // namespace

bool SAILONE::IsNamed(const std::string &node, int32_t group) const
{
    return !bDeleted && hostNode && groupNum == group && storm::iEquals(hostNode->GetName(), node);
}

// The emblem of one side; null or without an id: none. False: its picture cannot be loaded, the side stays as it was.
bool SAILONE::SetEmblem(SailFace face, const ATTRIBUTES *emblem)
{
    EMBLEM &painted = emblems_[static_cast<size_t>(face)];
    const std::string id = emblem ? Text(*emblem, "id") : std::string();
    int32_t texture = -1;
    if (!id.empty() && (texture = CreateEmblemTexture(*pp->RenderService, id)) < 0)
        return false;
    TEXTURE_RELEASE(pp->RenderService, painted.texture);
    painted.texture = texture;
    if (texture >= 0)
        painted.coordinates = storm::rigging::EmblemCoordinates(ReadPlacement(*emblem), sailWidth, sailHeight, face);
    return true;
}

// The canvas's outline, over everything.
void SAILONE::DrawOutline() const
{
    constexpr uint32_t kColour = 0xFFFFE9B0;
    std::vector<size_t> edge;
    if (ss.eSailType == SAIL_TREANGLE)
        edge = {0, 1, 3, 6, 10, 11, 12, 13, 14, 9, 5, 2, 0};
    else
        edge = {0, 1, 2, 3, 4, 9, 14, 19, 18, 17, 16, 15, 10, 5, 0};
    std::vector<RS_LINE> lines;
    for (size_t i = 0; i + 1 < edge.size(); ++i)
        for (const size_t end : {edge[i], edge[i + 1]})
            lines.push_back({SailPnt[end], kColour});
    glm::mat4 world = *pMatWorld;
    pp->RenderService->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(world));
    pp->RenderService->DrawLines(lines.data(), static_cast<uint32_t>(lines.size() / 2), "Line");
}

// The emblems a ship's data gives its sails: <node>.<group>.<front|back>.{id, x, y, size}.
void SAIL::SetSailEmblems(SAILONE &sail, const ATTRIBUTES *emblems) const
{
    const ATTRIBUTES *of = emblems ? emblems->GetAttributeClass(sail.hostNode->GetName()) : nullptr;
    of = of ? of->GetAttributeClass(std::to_string(sail.groupNum)) : nullptr;
    for (const SailFace face : kFaces)
        sail.SetEmblem(face, of ? of->GetAttributeClass(FaceName(face)) : nullptr);
}

const SAIL::GROUPDATA *SAIL::GroupOfShip(entid_t ship) const
{
    for (int i = 0; i < groupQuantity; ++i)
        if (!gdata[i].bDeleted && gdata[i].bYesShip && gdata[i].shipEI == ship)
            return &gdata[i];
    return nullptr;
}

SAILONE *SAIL::FindNamed(const SAILNAME &name) const
{
    const GROUPDATA *const group = GroupOfShip(name.ship);
    for (int i = 0; group && i < group->sailQuantity; ++i)
        if (SAILONE *const sail = slist[group->sailIdx[i]]; sail->IsNamed(name.node, name.group))
            return sail;
    return nullptr;
}

bool SAIL::Paint(entid_t ship, ATTRIBUTES &request)
{
    if (request.GetAttributeClass("pick"))
    {
        hovered_.reset();
        return request.GetAttributeAsDword("pick") != 0 && PickSail(ship, request);
    }
    if (request.GetAttributeClass("isolateSail"))
    {
        isolated_.reset();
        if (!request.GetAttributeAsDword("isolateSail"))
            return true;
        const SAILNAME name{ship, Text(request, "node"), static_cast<int32_t>(request.GetAttributeAsDword("group"))};
        if (!FindNamed(name))
            return false;
        isolated_ = name;
        return true;
    }
    if (request.GetAttributeClass("node"))
    {
        SAILONE *const sail =
            FindNamed({ship, Text(request, "node"), static_cast<int32_t>(request.GetAttributeAsDword("group"))});
        return sail && sail->SetEmblem(request.GetAttributeAsDword("side") ? SailFace::Back : SailFace::Front,
                                       request.GetAttributeClass("emblem"));
    }
    return PaintCanvas(ship, request);
}

// The canvas of the whole ship: the picture `fabric` (left out: as it is) in the colour `sailColor`.
bool SAIL::PaintCanvas(entid_t ship, const ATTRIBUTES &request)
{
    const GROUPDATA *const group = GroupOfShip(ship);
    if (!group)
        return false;
    if (const std::string fabric = Text(request, "fabric"); !fabric.empty())
    {
        const int32_t probe = RenderService->TextureCreate(fabric.c_str());
        if (probe < 0)
        {
            spdlog::error("sail paint: {} cannot be loaded", fabric);
            return false;
        }
        for (int i = 0; i < group->sailQuantity; ++i)
        {
            SAILONE &sail = *slist[group->sailIdx[i]];
            TEXTURE_RELEASE(RenderService, sail.surfaceTex);
            sail.surfaceTex = RenderService->TextureCreate(fabric.c_str());
        }
        RenderService->TextureRelease(probe);
    }
    gdata[group - gdata].dwSailsColor = request.GetAttributeAsDword("sailColor", gdata[group - gdata].dwSailsColor);
    return true;
}

// The sail under the point x, y of the screen (0..1 from its top left corner) that nothing of the ship hides, written
// into the request: node, group, side, triangle, and the place on it (sailX, sailY). With placementNode and
// placementGroup only that sail is meant; without them it is outlined until the next request.
bool SAIL::PickSail(entid_t ship, ATTRIBUTES &request)
{
    const GROUPDATA *const group = GroupOfShip(ship);
    if (!group)
        return false;
    glm::mat4 view, projection;
    RenderService->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    RenderService->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(projection));
    const glm::vec4 seen =
        glm::inverse(projection * view) * glm::vec4(request.GetAttributeAsFloat("x") * 2.0f - 1.0f,
                                                    1.0f - request.GetAttributeAsFloat("y") * 2.0f, 0.5f, 1.0f);
    const glm::vec3 eye = storm::math::pos(glm::inverse(view));
    constexpr float kReach = 1000.0f; // a ship is painted from beside it
    const glm::vec3 end = eye + storm::math::normalizeOrZero(glm::vec3(seen) / seen.w - eye) * kReach;

    const SAILONE *nearest = nullptr;
    storm::rigging::SailHit hit;
    for (int i = 0; i < group->sailQuantity; ++i)
    {
        const SAILONE &sail = *slist[group->sailIdx[i]];
        if (sail.bDeleted || sail.bRolling || !sail.hostNode || !Shown(sail))
            continue;
        const auto met = storm::rigging::HitSail(sail.ss.eSailType, sail.SailPnt, sail.sgeo.cv.normL,
                                                 storm::math::inverseTransformPoint(*sail.pMatWorld, eye),
                                                 storm::math::inverseTransformPoint(*sail.pMatWorld, end));
        if (met && (!nearest || met->distance < hit.distance))
        {
            nearest = &sail;
            hit = *met;
        }
    }
    if (!nearest)
        return false;
    auto *const hull = static_cast<MODEL *>(core.GetEntityPointer(group->modelEI));
    if (hull && hull->Trace(eye, eye + (end - eye) * hit.distance) < 0.999f) // the canvas itself is no part of it
        return false;
    const std::string only = Text(request, "placementNode");
    if (!only.empty() && !nearest->IsNamed(only, static_cast<int32_t>(request.GetAttributeAsDword("placementGroup"))))
        return false;
    request.SetAttribute("node", std::string_view(nearest->hostNode->GetName()));
    request.SetAttributeUseInt("group", nearest->groupNum);
    request.SetAttributeUseInt("side", hit.face == SailFace::Back);
    request.SetAttributeUseInt("triangle", nearest->ss.eSailType == SAIL_TREANGLE);
    request.SetAttributeUseFloat("sailX", std::clamp(hit.at.x, 0.0f, 1.0f));
    request.SetAttributeUseFloat("sailY", std::clamp(hit.at.y, 0.0f, 1.0f));
    if (only.empty())
        hovered_ = SAILNAME{ship, nearest->hostNode->GetName(), nearest->groupNum};
    return true;
}

// While one sail of a ship is singled out, its others are not drawn.
bool SAIL::Shown(const SAILONE &sail) const
{
    return !isolated_ || gdata[sail.HostNum].shipEI != isolated_->ship ||
           sail.IsNamed(isolated_->node, isolated_->group);
}
