//    Spirenkov Maxim, 2001
//    Sea Dogs II
//    WdmShip
//

#include "wdm_ship.h"
#include "wdm_islands.h"

#include "core.h"
#include "v_data.h"

#include <bit>

namespace
{
// The trail's depth is this much nearer than it lies: 0.1 of the map's units over the water from a camera 100 away, 3
// from 600.
constexpr float kTrailDepthBias = 1.0e-6f;
} // namespace

#define WDM_SHIP_MAXDTIME 0.1f   // The largest allowed time period for calculations
#define WDM_SHIP_CLAMPDTIME 0.5f // Longest valid time period in Update


#define WDM_SHIP_WMSZ (sizeof(lines) / sizeof(Line))

// Construction, destruction

WdmShip::WdmShip()
{
    modelL05 = 6.0f;
    modelW05 = 1.9f;
    modelRadius2 = modelL05 * modelL05 + modelW05 * modelW05;
    modelRadius = sqrtf(modelRadius2);
    dltAx = 60.0f * (0.01f + rand() * (0.005f / RAND_MAX));
    dltAz = 60.0f * (0.02f + rand() * (0.005f / RAND_MAX));
    ax = ay = az = 0.0f;
    speed = 0.0f;
    rspeed = glm::vec3(0.0f);
    turnspd = 0.0f;
    slope = 0.0f;
    for (int32_t i = 1; i < sizeof(lines) / sizeof(Line); i++)
    {
        lines[i].x = 0.0f;
        lines[i].z = 0.0f;
        lines[i].ay = 0.0f;
        lines[i].size = 0.0f;
    }
    wmtexture = -1;
    wdmObjects->AddShip(this);
    kMaxSpeed = 1.0f;
    wmtexture = wdmObjects->rs->TextureCreate("WorldMap\\watermark.tga");
    isLive = true;
    isSelect = false;
    collisionCounter = 0;
}

WdmShip::~WdmShip()
{
    wdmObjects->DelShip(this);
    wdmObjects->rs->TextureRelease(wmtexture);
    if ((WdmShip *)wdmObjects->enemyShip == this)
        wdmObjects->enemyShip = nullptr;
}

bool WdmShip::Load(const char *modelName)
{
    const auto res = WdmRenderModel::Load(modelName);
    if (geo)
    {
        GEOS::INFO ginfo;
        geo->GetInfo(ginfo);
        modelL05 = ginfo.boxsize.z * 0.25f;
        modelW05 = ginfo.boxsize.x * 0.25f;
    }
    return res;
}

void WdmShip::Teleport(float x, float z, float ay)
{
    mtx = storm::math::eulerMatrix(0.0f, ay, 0.0f, x, 0.0f, z);
    this->ay = ay;
    for (int32_t i = 0; i < WDM_SHIP_WMSZ; i++)
    {
        lines[i].x = x;
        lines[i].z = z;
        lines[i].ay = ay;
        lines[i].size = 0.0f;
    }
}

void WdmShip::GetPosition(float &x, float &z, float &ay) const
{
    x = storm::math::pos(mtx).x;
    z = storm::math::pos(mtx).z;
    ay = this->ay;
}

void WdmShip::SetMaxSpeed(float k)
{
    if (k > 5.0f)
        k = 5.0f;
    if (k < 0.0f)
        k = 0.0f;
    kMaxSpeed = k;
}

void WdmShip::Update(float dltTime)
{
    if (dltTime > WDM_SHIP_CLAMPDTIME)
        dltTime = WDM_SHIP_CLAMPDTIME;
    for (; dltTime >= WDM_SHIP_MAXDTIME; dltTime -= WDM_SHIP_MAXDTIME)
        ShipUpdate(WDM_SHIP_MAXDTIME);
    if (dltTime > 0.0f)
        ShipUpdate(dltTime);
}

// Calculations
void WdmShip::ShipUpdate(float dltTime)
{
    const auto pi2 = 3.14159265f * 2.0f;
    // Uncheck the render flag
    isWMRender = false;
    // Keep the previous position
    const auto oay = ay;
    auto opos = storm::math::pos(mtx);
    // Limiting the speed
    if (speed > WDM_SHIP_MAX_SPEED * kMaxSpeed)
        speed = WDM_SHIP_MAX_SPEED * kMaxSpeed;
    if (speed < -0.4f * WDM_SHIP_MAX_SPEED * kMaxSpeed)
        speed = -0.4f * WDM_SHIP_MAX_SPEED * kMaxSpeed;
    if (turnspd > WDM_SHIP_MAX_TURNSPD)
        turnspd = WDM_SHIP_MAX_TURNSPD;
    if (turnspd < -WDM_SHIP_MAX_TURNSPD)
        turnspd = -WDM_SHIP_MAX_TURNSPD;
    // swing
    ax += dltAx * dltTime;
    az += dltAz * dltTime;
    // Turning
    ay += turnspd * dltTime;
    // Limiting the angles
    if (ax > pi2)
        ax -= pi2;
    if (ax < -pi2)
        ax += pi2;
    if (ay > pi2)
        ay -= pi2;
    if (ay < -pi2)
        ay += pi2;
    if (az > pi2)
        az -= pi2;
    if (az < -pi2)
        az += pi2;
    // Coefficient of dependence of speed on wind
    glm::vec3 windDir(0.0f);
    auto kWind = wdmObjects->GetWind(storm::math::pos(mtx).x, storm::math::pos(mtx).z, windDir);
    kWind *= (sinf(ay) * windDir.x + cosf(ay) * windDir.z) * 0.5f + 0.5f;
    kWind =
        wdmObjects->shipSpeedOppositeWind + (wdmObjects->shipSpeedOverWind - wdmObjects->shipSpeedOppositeWind) * kWind;
    // Find a new position
    glm::vec3 pos = storm::math::pos(mtx);
    const float dltMove = speed * kWind * dltTime;
    pos += storm::math::vz(mtx) * dltMove + rspeed * dltTime;
    baseV -= dltMove * 0.04f;
    if (baseV < -1.0f)
        baseV += 1.0f;
    pos.y = 0.0f;
    float k = WDM_SHIP_INER_BR * dltTime;
    if (k > 1.0f)
        k = 1.0f;
    turnspd -= turnspd * k;
    speed -= k * speed;
    rspeed -= k * rspeed;
    slope += (turnspd * speed * (0.5f / WDM_SHIP_MAX_SPEED) - slope) * k;
    // recalculate the matrix
    mtx = storm::math::eulerMatrix(0.1f * sinf(ax), ay, 0.1f * sinf(az) + slope, pos.x, 0.0f, pos.z);
    // Collision with the ground
    if (wdmObjects->islands)
    {
        if (wdmObjects->islands->CollisionTest(mtx, modelL05, modelW05))
        {
            collisionCounter++;
            static glm::vec3 moveDir = pos - wdmObjects->islands->centPos;
            if (collisionCounter > 10)
            {
                if (collisionCounter == 11)
                {
                    if (storm::math::lengthSquared(moveDir) > 1e-20f)
                    {
                        moveDir = storm::math::normalizeOrZero(moveDir);
                    }
                    else
                    {
                        moveDir = glm::vec3(1.0f);
                    }
                    moveDir *= 5.0f;
                }
                opos += moveDir * dltTime;
            }
            ay = oay;
            // calculate the reaction to a collision
            pos = wdmObjects->islands->centPos - pos;
            k = storm::math::lengthSquared(pos);
            if (k)
            {
                pos *= 1.0f / sqrtf(k);
                k = speed;
                if (k >= 0.0f)
                {
                    if (k < 0.8f)
                        k = 0.8f;
                }
                else
                {
                    k = -0.1f;
                }
                rspeed += pos * (-0.8f) * (k);
                k = storm::math::lengthSquared(rspeed);

                pos = storm::math::inverseTransformNormal(mtx, glm::vec3(pos));
                turnspd = -1.5f * 2.0f * pos.x * pos.z * (pos.z > 0.0f ? 2.0f : 1.0f);

                // Limiting the kick-back speed
                if (k > 25.0f)
                    rspeed *= 5.0f / k;
            }
            // return the ship to the previous position
            mtx = storm::math::eulerMatrix(0.1f * sinf(ax), oay, 0.1f * sinf(az) + slope, opos.x, 0.0f, opos.z);
            speed = 0.0f;
            Collide();
        }
        else
        {
            collisionCounter = 0;
        }
    }
    // Limiting coordinates
    if (storm::math::pos(mtx).x < -0.5f * wdmObjects->worldSizeX)
        storm::math::pos(mtx).x = -0.5f * wdmObjects->worldSizeX;
    if (storm::math::pos(mtx).x > 0.5f * wdmObjects->worldSizeX)
        storm::math::pos(mtx).x = 0.5f * wdmObjects->worldSizeX;
    if (storm::math::pos(mtx).z < -0.5f * wdmObjects->worldSizeZ)
        storm::math::pos(mtx).z = -0.5f * wdmObjects->worldSizeZ;
    if (storm::math::pos(mtx).z > 0.5f * wdmObjects->worldSizeZ)
        storm::math::pos(mtx).z = 0.5f * wdmObjects->worldSizeZ;
    // Update trail
    UpdateWaterMark(dltTime);
}

void WdmShip::LRender(VRenderer *rs)
{
    if (wmtexture >= 0 && isWMRender)
    {
        isWMRender = false;
        // draw trail
        float al = alpha * 255.0f;
        if (al < 0.0f)
            al = 0.0f;
        if (al > 255.0f)
            al = 255.0f;
        // Vertices
        static Vertex vrt[WDM_SHIP_WMSZ * 2 + 1];
        const float y = 0.01f;
        uint32_t color = (static_cast<uint32_t>(al) << 16) | (static_cast<uint32_t>(al) << 8) |
                         (static_cast<uint32_t>(al) << 0) | 0xff000000;
        vrt[0].x = storm::math::pos(mtx).x + (lines[0].x - storm::math::pos(mtx).x) * 1.2f;
        vrt[0].y = y;
        vrt[0].z = storm::math::pos(mtx).z + (lines[0].z - storm::math::pos(mtx).z) * 1.2f;
        vrt[0].color = color;
        vrt[0].tu = 0.5f;
        vrt[0].tv = 0.0f;
        for (int32_t i = 0; i < WDM_SHIP_WMSZ; i++)
        {
            float k = (WDM_SHIP_SPEED / 5.0f) * powf((i + 1) * 1.0f / WDM_SHIP_WMSZ, 0.4f) * lines[i].size;
            const float dx = -cosf(lines[i].ay) * k;
            const float dz = sinf(lines[i].ay) * k;
            k = (1.0f - powf(i * 1.0f / (WDM_SHIP_WMSZ - 1.0f), 0.3f)); //*lines[i].size;
            k = al * k;
            if (k < 0.0f)
                k = 0.0f;
            if (k > 255.0f)
                k = 255.0f;
            color = static_cast<uint32_t>(k);
            color |= 0xff000000 | (color << 16) | (color << 8) | color;
            vrt[i * 2 + 1].x = lines[i].x - dx;
            vrt[i * 2 + 1].y = y;
            vrt[i * 2 + 1].z = lines[i].z - dz;
            vrt[i * 2 + 1].color = color;
            vrt[i * 2 + 1].tu = 0.0f;
            vrt[i * 2 + 1].tv = baseV + (i + 1) * (1.0f / WDM_SHIP_WMSZ);
            vrt[i * 2 + 2].x = lines[i].x + dx;
            vrt[i * 2 + 2].y = y;
            vrt[i * 2 + 2].z = lines[i].z + dz;
            vrt[i * 2 + 2].color = color;
            vrt[i * 2 + 2].tu = 1.0f;
            vrt[i * 2 + 2].tv = baseV + (i + 1) * (1.0f / WDM_SHIP_WMSZ);
        }
        // draw a strip
        // Textures
        rs->TextureSet(0, wmtexture);
        // Transform
        static glm::mat4 identity;
        rs->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(identity));
        // Render
        // A sea that writes its depth (WdmMapSea) lies closer under the trail than the depth's step from a high camera.
        rs->SetRenderState(D3DRS_DEPTHBIAS, std::bit_cast<uint32_t>(-kTrailDepthBias));
        rs->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, WDM_SHIP_WMSZ * 2 - 1, vrt,
                            sizeof(Vertex), "WdmShipWaterTrack");
        rs->SetRenderState(D3DRS_DEPTHBIAS, 0);
    }
    else
    {
        isWMRender = true;
        // Draw a model
        WdmRenderModel::LRender(rs);
        if (icon_)
            DrawIcon(rs);
    }
}

bool WdmShip::SetIcon(const std::string &name)
{
    auto *icons = static_cast<VDATA *>(core.GetScriptVariable("gWdmIcons"));
    ATTRIBUTES *root = icons ? icons->GetAClass() : nullptr;
    ATTRIBUTES *atlas = root ? root->FindAClass(root, "Atlas") : nullptr;
    ATTRIBUTES *entry = root ? root->FindAClass(root, name.c_str()) : nullptr;
    if (!atlas || !entry)
    {
        core.Trace("ERROR: Ship icon %s not found in gWdmIcons!", name.c_str());
        return false;
    }
    if (wdmObjects->shipIconAtlas < 0)
    {
        const char *texture = atlas->GetAttribute("texture");
        wdmObjects->shipIconAtlas = texture ? wdmObjects->rs->TextureCreate(texture) : -1;
        if (wdmObjects->shipIconAtlas < 0)
        {
            core.Trace("World map: the encounter icon atlas '%s' cannot be loaded", texture ? texture : "");
            return false;
        }
    }
    // The atlas is a grid of sub-textures, numbered by rows.
    const uint32_t columns = std::max(atlas->GetAttributeAsDword("dwSubTexturesX", 1), 1u);
    const uint32_t rows = std::max(atlas->GetAttributeAsDword("dwSubTexturesY", 1), 1u);
    const uint32_t index = entry->GetAttributeAsDword("dwSubTexture", 0);
    const float du = 1.0f / float(columns), dv = 1.0f / float(rows);
    const float u0 = float(index % columns) * du, v0 = float(index / columns % rows) * dv;
    icon_ = Icon{u0, v0, u0 + du, v0 + dv, entry->GetAttributeAsFloat("size", 1.0f),
                 entry->GetAttributeAsDword("color", 0xff808080)};
    return true;
}

void WdmShip::DrawIcon(VRenderer *rs) const
{
    // Caribbean Legend draws it facing the camera at the ship's point moved 5 units along +x and +z, its colour
    // doubled (the scripts' grey is white) and faded with the ship.
    glm::mat4 view, projection;
    rs->GetTransform(D3DTS_VIEW, storm::math::d3dMatrix(view));
    rs->GetTransform(D3DTS_PROJECTION, storm::math::d3dMatrix(projection));
    const glm::vec3 at = storm::math::pos(mtx) + glm::vec3(5.0f, 0.0f, 5.0f);
    const glm::vec4 eye = view * glm::vec4(at, 1.0f);
    if (eye.z <= 0.1f)
        return;
    float w, h;
    wdmObjects->GetVPSize(w, h);
    const glm::vec4 clip = projection * eye;
    const float x = (clip.x / clip.w * 0.5f + 0.5f) * w, y = (0.5f - clip.y / clip.w * 0.5f) * h;
    const float rx = icon_->size * projection[0][0] / eye.z * 0.5f * w;
    const float ry = icon_->size * projection[1][1] / eye.z * 0.5f * h;
    const auto channel = [&](int shift) { return std::min(((icon_->color >> shift) & 0xffu) * 2u, 255u); };
    const uint32_t a = static_cast<uint32_t>(std::clamp(alpha, 0.0f, 1.0f) * float((icon_->color >> 24) & 0xffu));
    const uint32_t color = (a << 24) | (channel(16) << 16) | (channel(8) << 8) | channel(0);
    struct
    {
        float x, y, z, rhw;
        uint32_t c;
        float tu, tv;
    } quad[4] = {{x - rx, y - ry, 0.0f, 0.5f, color, icon_->u0, icon_->v0},
                 {x - rx, y + ry, 0.0f, 0.5f, color, icon_->u0, icon_->v1},
                 {x + rx, y - ry, 0.0f, 0.5f, color, icon_->u1, icon_->v0},
                 {x + rx, y + ry, 0.0f, 0.5f, color, icon_->u1, icon_->v1}};
    rs->TextureSet(0, wdmObjects->shipIconAtlas);
    rs->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, 2, quad, sizeof(quad[0]),
                        "WdmDrawIcon");
}

void WdmShip::UpdateWaterMark(float dltTime)
{
    const float inrtPos = 5.5f;
    const float inrtAng = 3.5f;
    const float inrtSize = 12.0f;
    const float pi = 3.14159265f;
    float kSpeed = speed * (1.5f / WDM_SHIP_MAX_SPEED);
    if (kSpeed < 0.0f)
        kSpeed = 0.0f;
    if (kSpeed > 0.8f)
        kSpeed = 0.8f;
    lines[0].x = storm::math::pos(mtx).x + sinf(ay) * modelL05 * 0.4f * kSpeed;
    lines[0].z = storm::math::pos(mtx).z + cosf(ay) * modelL05 * 0.4f * kSpeed;
    lines[0].ay = ay;
    lines[0].size = kSpeed * modelW05 * 0.36f;
    float kp = inrtPos * dltTime;
    if (kp > 1.0f)
        kp = 1.0f;
    float ka = inrtAng * dltTime;
    if (ka > 1.0f)
        ka = 1.0f;
    float ks = inrtSize * dltTime;
    ks *= modelW05 * 1.33f;
    if (ks > 1.0f)
        ks = 1.0f;
    for (int32_t i = 1; i < WDM_SHIP_WMSZ; i++)
    {
        lines[i].x += (lines[i - 1].x - lines[i].x) * kp;
        lines[i].z += (lines[i - 1].z - lines[i].z) * kp;
        while (lines[i - 1].ay - lines[i].ay > pi)
            lines[i].ay += 2 * pi;
        while (lines[i - 1].ay - lines[i].ay < -pi)
            lines[i].ay -= 2 * pi;
        lines[i].ay += (lines[i - 1].ay - lines[i].ay) * ka;
        float kSize = 1.0f - i / static_cast<float>(WDM_SHIP_WMSZ);
        kSize = kSize * kSize * kSpeed * 0.6f;
        lines[i].size += (lines[i - 1].size - lines[i].size + kSize) * ks;
    }
}

// true if free
bool WdmShip::CheckPosition(float x, float z, float objRadius)
{
    // World
    if (x - objRadius < -0.5f * wdmObjects->worldSizeX)
        return false;
    if (x + objRadius > 0.5f * wdmObjects->worldSizeX)
        return false;
    if (z - objRadius < -0.5f * wdmObjects->worldSizeZ)
        return false;
    if (z + objRadius > 0.5f * wdmObjects->worldSizeZ)
        return false;
    // The ships
    int32_t i;
    for (i = 0; i < wdmObjects->ships.size(); i++)
    {
        if (!wdmObjects->ships[i]->isLive)
            continue;
        if (wdmObjects->ships[i]->killMe)
            continue;
        const float dx = storm::math::pos(wdmObjects->ships[i]->mtx).x - x;
        const float dz = storm::math::pos(wdmObjects->ships[i]->mtx).z - z;
        if (dx * dx + dz * dz < wdmObjects->ships[i]->modelRadius2)
            return false;
    }
    // Islands
    if (i >= wdmObjects->ships.size())
    {
        if (wdmObjects->islands)
        {
            if (!wdmObjects->islands->ObstacleTest(x, z, objRadius))
                return true;
        }
        else
            return true;
    }
    return false;
}
