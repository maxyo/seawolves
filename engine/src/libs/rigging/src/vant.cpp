#include "loading_transaction.hpp"
#include "vant.h"
#include "entity.h"
#include "core.h"
#include "math_inlines.h"
#include "shared/sail_msg.h"
#include "ship_base.h"
#include "v_file_service.h"

static const char *RIGGING_INI_FILE = "resource\\ini\\rigging.ini";

VANT_BASE::VANT_BASE()
{
    bUse = false;
    RenderService = nullptr;
    TextureName = nullptr;
    texl = -1;
    bRunFirstTime = true;
    bYesDeleted = false;
    wVantLast = 0;
    gdata = nullptr;
    groupQuantity = 0;
    vlist = nullptr;
    vantQuantity = 0;
    vBuf = iBuf = -1;
    nVert = nIndx = 0;
    VantId = 0;
}

VANT_BASE::~VANT_BASE()
{
    TEXTURE_RELEASE(RenderService, texl);
    delete[] TextureName;
    TextureName = nullptr;
    while (groupQuantity > 0)
    {
        groupQuantity--;
        delete[] gdata[groupQuantity].vantIdx;
        gdata[groupQuantity].vantIdx = nullptr;
    }
    delete[] gdata;
    gdata = nullptr;
    while (vantQuantity > 0)
    {
        vantQuantity--;
        STORM_DELETE(vlist[vantQuantity]);
    }
    delete[] vlist;
    vlist = nullptr;
    VERTEX_BUFFER_RELEASE(RenderService, vBuf);
    INDEX_BUFFER_RELEASE(RenderService, iBuf);
    nVert = nIndx = 0;
}

bool VANT_BASE::Init()
{
    SetDevice();
    return true;
}

void VANT_BASE::SetDevice()
{
    // get render service
    RenderService = static_cast<VRenderer *>(core.GetService("renderer"));
    if (!RenderService)
    {
        throw std::runtime_error("No service: renderer");
    }

    LoadIni();

    if (texl == -1)
        texl = RenderService->TextureCreate(TextureName);
}

void VANT_BASE::Execute(uint32_t Delta_Time)
{
    if (bRunFirstTime)
        FirstRun();
    if (bYesDeleted)
        DoSTORM_DELETE();

    if (bUse)
    {

        doMove();
    }
}

void VANT_BASE::Realize(uint32_t Delta_Time)
{
    if (bUse)
    {
        // _asm rdtsc _asm mov rtm,eax

        RenderService->TextureSet(0, texl);
        uint32_t ambient;
        RenderService->GetRenderState(D3DRS_AMBIENT, &ambient);
        RenderService->SetRenderState(D3DRS_TEXTUREFACTOR, ambient);
        const auto bDraw = RenderService->TechniqueExecuteStart("ShipVant");
        if (!bDraw)
            return;

        const storm::rigging::Material::Drawing lit(material_);
        // draw nature vants
        glm::vec3 cp, ca;
        float pr;
        RenderService->GetCamera(cp, ca, pr);
        pr = tanf(pr * .5f);
        for (auto gn = 0; gn < groupQuantity; gn++)
            if (gdata[gn].nIndx && nVert && (storm::math::lengthSquared(storm::math::pos(*gdata[gn].pMatWorld) - cp)) * pr < fVantMaxDist)
            {
                static_cast<SHIP_BASE *>(core.GetEntityPointer(gdata[gn].shipEI))->SetLightAndFog(true);
                static_cast<SHIP_BASE *>(core.GetEntityPointer(gdata[gn].shipEI))->SetLights();

                RenderService->SetTransform(D3DTS_WORLD, storm::math::d3dMatrix(*gdata[gn].pMatWorld));
                const storm::render::PreviousWorld moved(gdata[gn].motion.Track(*gdata[gn].pMatWorld));
                RenderService->DrawBuffer(vBuf, material_.format().stride(), iBuf, 0, nVert, gdata[gn].sIndx, gdata[gn].nIndx);

                static_cast<SHIP_BASE *>(core.GetEntityPointer(gdata[gn].shipEI))->UnSetLights();
                static_cast<SHIP_BASE *>(core.GetEntityPointer(gdata[gn].shipEI))->RestoreLightAndFog();
                //_asm rdtsc  _asm sub eax,rtm _asm mov rtm,eax
            }
        while (RenderService->TechniqueExecuteNext())
        {
        }
    }
}

uint64_t VANT_BASE::ProcessMessage(MESSAGE &message)
{
    const auto code = message.Long();

    switch (code)
    {
    case MSG_VANT_INIT: {
        const auto oldvantQuantity = vantQuantity;
        if (gdata == nullptr)
        {
            if ((gdata = new GROUPDATA[1]) == nullptr)
                throw std::runtime_error("Not memory allocation");
            groupQuantity = 1;
        }
        else
        {
            auto *const oldgdata = gdata;
            if ((gdata = new GROUPDATA[groupQuantity + 1]) == nullptr)
                throw std::runtime_error("Not memory allocation");
            memcpy(gdata, oldgdata, sizeof(GROUPDATA) * groupQuantity);
            delete[] oldgdata;
            groupQuantity++;
        }
        gdata[groupQuantity - 1] = {};
        gdata[groupQuantity - 1].shipEI = message.EntityID();
        gdata[groupQuantity - 1].model_id = message.EntityID();
        MODEL *mdl;
        mdl = static_cast<MODEL *>(core.GetEntityPointer(gdata[groupQuantity - 1].model_id));
        if (mdl == nullptr)
            throw std::runtime_error("Bad Vant INIT");

        gdata[groupQuantity - 1].pMatWorld = &mdl->mtx;
        NODE *nod;
        GEOS::INFO gi;
        GEOS::LABEL gl;
        int i, j;
        for (j = 0; j < 1000; j++)
        {
            nod = mdl->GetNode(j);
            if (!nod)
                break;

            nod->geo->GetInfo(gi);
            for (i = 0; i < gi.nlabels; i++)
            {
                nod->geo->GetLabel(i, gl);
                if (VantId == 0)
                {
                    if (!strncmp(gl.name, "vant", 4))
                        AddLabel(gl, nod);
                }
                if (VantId == 1)
                {
                    if (!strncmp(gl.name, "vanx", 4))
                        AddLabel(gl, nod);
                }
                if (VantId == 2)
                {
                    if (!strncmp(gl.name, "vanz", 4))
                        AddLabel(gl, nod);
                }
            }
        }

        if (vantQuantity == oldvantQuantity) // there were no shrouds - delete the whole group
        {
            if (groupQuantity == 1)
            {
                delete[] gdata;
                gdata = nullptr;
                groupQuantity = 0;
            }
            else
            {
                groupQuantity--;
                auto *const oldgdata = gdata;
                gdata = new GROUPDATA[groupQuantity];
                if (gdata == nullptr)
                    gdata = oldgdata;
                else
                {
                    memcpy(gdata, oldgdata, sizeof(GROUPDATA) * groupQuantity);
                    delete[] oldgdata;
                }
            }
            return 0;
        }

        bRunFirstTime = true;
        SetAdd(oldvantQuantity);

        nIndx *= 3;
        gdata[groupQuantity - 1].sIndx = nIndx;
        gdata[groupQuantity - 1].nIndx = 0;
        gdata[groupQuantity - 1].sVert = nVert;
        gdata[groupQuantity - 1].nVert = 0;

        gdata[groupQuantity - 1].vantQuantity = vantQuantity - oldvantQuantity;
        gdata[groupQuantity - 1].vantIdx = new int[vantQuantity - oldvantQuantity];
        if (gdata[groupQuantity - 1].vantIdx == nullptr)
        {
            throw std::runtime_error("allocate memory error");
        }

        auto idx = 0;
        for (int vn = oldvantQuantity; vn < vantQuantity; vn++)
        {
            gdata[groupQuantity - 1].vantIdx[idx++] = vn;
            vlist[vn]->sv = nVert;
            vlist[vn]->st = nIndx;
            gdata[groupQuantity - 1].nIndx += vlist[vn]->nt;
            gdata[groupQuantity - 1].nVert += vlist[vn]->nv;
            nVert += vlist[vn]->nv;
            nIndx += vlist[vn]->nt * 3;
        }

        nIndx /= 3;
    }
    break;

    case MSG_VANT_DEL_GROUP: {
        const entid_t tmp_id = message.EntityID();
        for (int i = 0; i < groupQuantity; i++)
            if (gdata[i].model_id == tmp_id)
            {
                gdata[i].bDeleted = true;
                bYesDeleted = true;
                break;
            }
    }
    break;

    case MSG_VANT_DEL_MAST: {
        const entid_t tmp_id = message.EntityID();
        auto mastNode = (NODE *)message.Pointer();
        if (mastNode == nullptr)
            break;
        for (int i = 0; i < groupQuantity; i++)
            if (gdata[i].model_id == tmp_id)
            {
                for (int j = 0; j < gdata[i].vantQuantity; j++)
                    if (&mastNode->glob_mtx == vlist[gdata[i].vantIdx[j]]->pUpMatWorld)
                    {
                        vlist[gdata[i].vantIdx[j]]->bDeleted = true;
                        bYesDeleted = true;
                    }
                break;
            }
    }
    break;
    }

    return 0;
}

void VANT_BASE::SetIndex() const
{
    int i, j;
    int ti, vi;

    auto pt = static_cast<uint16_t *>(RenderService->LockIndexBuffer(iBuf));
    if (pt)
    {
        for (int vn = 0; vn < vantQuantity; vn++)
        {
            ti = vlist[vn]->st;
            vi = vlist[vn]->sv;

            // set center treangle & square
            pt[ti++] = vi;
            pt[ti++] = vi + 2;
            pt[ti++] = vi + 1;
            pt[ti++] = vi + 3;
            pt[ti++] = vi + 4;
            pt[ti++] = vi + 5;
            pt[ti++] = vi + 4;
            pt[ti++] = vi + 6;
            pt[ti++] = vi + 5;
            vi += 7;

            // set balk treangles
            pt[ti++] = vi;
            pt[ti++] = vi + 1;
            pt[ti++] = vi + 2;
            pt[ti++] = vi + 3;
            pt[ti++] = vi + 4;
            pt[ti++] = vi + 5;
            pt[ti++] = vi;
            pt[ti++] = vi + 3;
            pt[ti++] = vi + 4;
            pt[ti++] = vi;
            pt[ti++] = vi + 4;
            pt[ti++] = vi + 1;
            pt[ti++] = vi;
            pt[ti++] = vi + 2;
            pt[ti++] = vi + 3;
            pt[ti++] = vi + 3;
            pt[ti++] = vi + 2;
            pt[ti++] = vi + 5;
            pt[ti++] = vi + 2;
            pt[ti++] = vi + 4;
            pt[ti++] = vi + 5;
            pt[ti++] = vi + 1;
            pt[ti++] = vi + 4;
            pt[ti++] = vi + 2;
            vi += 6;

            int dIdx = vi + (VANT_EDGE + 1) * ROPE_QUANT;
            // set ropes treangles
            for (i = 0; i < ROPE_QUANT; i++)
            {
                for (j = 0; j < VANT_EDGE; j++)
                {
                    pt[ti] = pt[ti + 3] = vi + j;
                    pt[ti + 2] = dIdx + j;
                    pt[ti + 4] = vi + j + 1;
                    pt[ti + 1] = pt[ti + 5] = dIdx + j + 1;
                    ti += 6;
                }
                dIdx += VANT_EDGE + 1;
                vi += VANT_EDGE + 1;
            }
        }

        RenderService->UnLockIndexBuffer(iBuf);
    }
}

void VANT_BASE::SetVertexes() const
{
    int j, i;
    uint32_t iv;
    glm::vec3 uPos, lPos, rPos;

    const storm::rigging::Vertices pv(RenderService->LockVertexBuffer(vBuf), material_.format());
    if (pv)
    {
        for (int vn = 0; vn < vantQuantity; vn++)
        {
            if (gdata[vlist[vn]->HostGroup].bDeleted)
                continue;
            iv = vlist[vn]->sv;

            uPos = storm::math::inverseTransformPoint(*gdata[vlist[vn]->HostGroup].pMatWorld, storm::math::transformPoint(*vlist[vn]->pUpMatWorld, vlist[vn]->pUp));
            lPos = storm::math::inverseTransformPoint(*gdata[vlist[vn]->HostGroup].pMatWorld, storm::math::transformPoint(*vlist[vn]->pDownMatWorld, vlist[vn]->pLeft));
            rPos = storm::math::inverseTransformPoint(*gdata[vlist[vn]->HostGroup].pMatWorld, storm::math::transformPoint(*vlist[vn]->pDownMatWorld, vlist[vn]->pRight));

            // Set last parameters
            vlist[vn]->pLeftStart = vlist[vn]->pLeftOld = lPos;
            vlist[vn]->pUpStart = vlist[vn]->pUpOld = uPos;

            PlaceVertices(pv, *vlist[vn], uPos, lPos, rPos);

            // Set angles point
            pv.SetUv(iv, (treangXl + treangXr) * .5f, treangYu);
            pv.SetUv(iv + 1, treangXl, treangYd);
            pv.SetUv(iv + 2, treangXr, treangYd);
            const float fh = sqrtf(storm::math::lengthSquared((rPos + lPos) * .5f - uPos));
            const auto rungs = static_cast<float>(static_cast<int>(fh / hRopeHeight + .5f));
            pv.SetUv(iv + 3, ropeXl, 0.f);
            pv.SetUv(iv + 4, ropeXr, 0.f);
            pv.SetUv(iv + 5, ropeXl, rungs);
            pv.SetUv(iv + 6, ropeXr, rungs);
            iv += 7;

            // set beam points
            for (i = 0; i < 6; i++)
                pv.SetUv(iv + i, i < 3 ? treangXl : treangXr, i % 3 == 0 ? balkYu : balkYd);
            iv += 6;

            // Set up and down ropes points
            const float dtmp = (vRopeXr - vRopeXl) / static_cast<float>(VANT_EDGE);
            for (i = 0; i < 2 * ROPE_QUANT; i++)
            {
                for (j = 0; j <= VANT_EDGE; j++)
                    pv.SetUv(iv + j, vRopeXl + dtmp * static_cast<float>(j), i < ROPE_QUANT ? 0.f : fh / vRopeHeight);
                iv += VANT_EDGE + 1;
            }
        }

        RenderService->UnLockVertexBuffer(vBuf);
    }
}

void VANT_BASE::AddLabel(GEOS::LABEL &lbl, NODE *nod)
{
    VANTDATA *vd;
    int vantNum;

    if (nod == nullptr)
        return;

    vantNum = atoi(&lbl.name[4]);

    int vn;
    for (vn = 0; vn < vantQuantity; vn++)
        if ((vlist[vn]->HostGroup == groupQuantity - 1) && (vlist[vn]->vantNum == vantNum))
        {
            vd = vlist[vn];
            break;
        }
    if (vn == vantQuantity)
    {
        // create a new guy
        vd = new VANTDATA{};
        vd->bDeleted = false;
        vd->vantNum = vantNum;
        vd->pUpMatWorld = vd->pDownMatWorld = nullptr;
        vd->HostGroup = groupQuantity - 1;

        if (vantQuantity == 0)
        {
            vlist = new VANTDATA *[1];
            vantQuantity = 1;
        }
        else
        {
            VANTDATA **oldvlist = vlist;
            vlist = new VANTDATA *[vantQuantity + 1];
            if (vlist == nullptr)
                throw std::runtime_error("Not memory allocate");
            memcpy(vlist, oldvlist, sizeof(VANTDATA *) * vantQuantity);
            delete[] oldvlist;
            vantQuantity++;
        }

        vlist[vantQuantity - 1] = vd;
    }

    switch (lbl.name[5])
    {
    case 'u': // up edge of vant
        vd->pUp = glm::vec3(lbl.m[3][0], lbl.m[3][1], lbl.m[3][2]) - storm::math::pos(*gdata[groupQuantity - 1].pMatWorld);
        vd->pUpMatWorld = &nod->glob_mtx; // get host matrix
        break;
    case 'l': // left edge of vant
        vd->pLeft = glm::vec3(lbl.m[3][0], lbl.m[3][1], lbl.m[3][2]) - storm::math::pos(*gdata[groupQuantity - 1].pMatWorld);
        if (vd->pDownMatWorld == nullptr)
            vd->pDownMatWorld = &nod->glob_mtx; // get host matrix
        else if (vd->pDownMatWorld != &nod->glob_mtx)
            vd->pLeft = storm::math::inverseTransformPoint(*vd->pDownMatWorld, storm::math::transformPoint(nod->glob_mtx, vd->pLeft));
        break;
    case 'r': // right edge of vant
        vd->pRight = glm::vec3(lbl.m[3][0], lbl.m[3][1], lbl.m[3][2]) - storm::math::pos(*gdata[groupQuantity - 1].pMatWorld);
        if (vd->pDownMatWorld == nullptr)
            vd->pDownMatWorld = &nod->glob_mtx; // get host matrix
        else if (vd->pDownMatWorld != &nod->glob_mtx)
            vd->pLeft = storm::math::inverseTransformPoint(*vd->pDownMatWorld, storm::math::transformPoint(nod->glob_mtx, vd->pLeft));
        break;
    }
}

void VANT::LoadIni()
{
    char section[256];
    char param[256];

    auto ini = fio->OpenIniFile("resource\\ini\\rigging.ini");
    if (!ini)
    {
        throw std::runtime_error("rigging.ini file not found!");
    }

    sprintf_s(section, "VANTS");

    // texture name
    ini->ReadString(section, "TextureName", param, sizeof(param) - 1, "vant.tga");
    if (texl != -1)
    {
        if (strcmp(TextureName, param))
            if (RenderService)
            {
                delete[] TextureName;
                const auto len = strlen(param) + 1;
                TextureName = new char[len];
                memcpy(TextureName, param, len);
                RenderService->TextureRelease(texl);
                texl = RenderService->TextureCreate(TextureName);
            }
    }
    else
    {
        const auto len = strlen(param) + 1;
        TextureName = new char[len];
        memcpy(TextureName, param, len);
    }
    // rope thickness
    ROPE_WIDTH = ini->GetFloat(section, "fWidth", 0.1f);
    // number of ropes
    ROPE_QUANT = static_cast<int>(ini->GetInt(section, "fRopeQuant", 5));
    if (ROPE_QUANT < 2)
        ROPE_QUANT = 2;
    // xBeg horizontal rope texture coordinates
    ropeXl = ini->GetFloat(section, "fHRopeXbeg", 0.5f);
    ropeXr = ini->GetFloat(section, "fHRopeXend", 1.f);
    // triangle texture coordinates
    treangXl = ini->GetFloat(section, "fTreangXbeg", 0.f);
    treangXr = ini->GetFloat(section, "fTreangXend", 0.5f);
    treangYu = ini->GetFloat(section, "fTreangYbeg", 0.f);
    treangYd = ini->GetFloat(section, "fTreangYend", 1.f);
    // beam texture coordinates
    balkYu = ini->GetFloat(section, "fBalkYbeg", 0.6f);
    balkYd = ini->GetFloat(section, "fBalkYend", 1.f);
    // vertical rope texture coordinates
    vRopeXl = ini->GetFloat(section, "fVRopeXbeg", 0.f);
    vRopeXr = ini->GetFloat(section, "fVRopeXend", 0.1f);
    // upper triangle width
    upWidth = ini->GetFloat(section, "fTreangWidth", 1.f);
    // the height of the upper triangle
    upHeight = ini->GetFloat(section, "fTreangHeight", 1.f);
    // vertical rope height
    vRopeHeight = ini->GetFloat(section, "fVRopeHeight", 1.f);
    // horizontal rope height
    hRopeHeight = ini->GetFloat(section, "fHRopeHeight", 1.f);
    // beam height relative to triangle height
    fBalkHeight = ini->GetFloat(section, "fBalkHeight", 0.1f);
    fBalkWidth = ini->GetFloat(section, "fBalkWidth", 1.2f);
    // the square of the distance from which the cables are not visible
    fVantMaxDist = ini->GetFloat(section, "fVantMaxDist", 10000.f);
    // Guy motion sampling step
    ZERO_CMP_VAL = ini->GetFloat(section, "fDiscrValue", 0.01f);
    // the maximum change in the guy position at which the guy stops being displayed
    MAXFALL_CMP_VAL = ini->GetFloat(section, "fDisapearValue", 5.f);

    VantId = 0;
}

void VANTL::LoadIni()
{
    char section[256];
    char param[256];

    auto ini = fio->OpenIniFile("resource\\ini\\rigging.ini");
    if (!ini)
    {
        throw std::runtime_error("rigging.ini file not found!");
    }

    sprintf(section, "VANTS_L");

    // texture name
    ini->ReadString(section, "TextureName", param, sizeof(param) - 1, "vant.tga");
    if (texl != -1)
    {
        if (strcmp(TextureName, param))
            if (RenderService)
            {
                delete[] TextureName;
                const auto len = strlen(param) + 1;
                TextureName = new char[len];
                memcpy(TextureName, param, len);
                RenderService->TextureRelease(texl);
                texl = RenderService->TextureCreate(TextureName);
            }
    }
    else
    {
        const auto len = strlen(param) + 1;
        TextureName = new char[len];
        memcpy(TextureName, param, len);
    }
    // rope thickness
    ROPE_WIDTH = ini->GetFloat(section, "fWidth", 0.1f);
    // number of ropes
    ROPE_QUANT = (int)ini->GetInt(section, "fRopeQuant", 5);
    if (ROPE_QUANT < 2)
        ROPE_QUANT = 2;
    // xBeg horizontal rope texture coordinates
    ropeXl = ini->GetFloat(section, "fHRopeXbeg", 0.5f);
    ropeXr = ini->GetFloat(section, "fHRopeXend", 1.f);
    // triangle texture coordinates
    treangXl = ini->GetFloat(section, "fTreangXbeg", 0.f);
    treangXr = ini->GetFloat(section, "fTreangXend", 0.5f);
    treangYu = ini->GetFloat(section, "fTreangYbeg", 0.f);
    treangYd = ini->GetFloat(section, "fTreangYend", 1.f);
    // beam texture coordinates
    balkYu = ini->GetFloat(section, "fBalkYbeg", 0.6f);
    balkYd = ini->GetFloat(section, "fBalkYend", 1.f);
    // vertical rope texture coordinates
    vRopeXl = ini->GetFloat(section, "fVRopeXbeg", 0.f);
    vRopeXr = ini->GetFloat(section, "fVRopeXend", 0.1f);
    // upper triangle width
    upWidth = ini->GetFloat(section, "fTreangWidth", 1.f);
    // the height of the upper triangle
    upHeight = ini->GetFloat(section, "fTreangHeight", 1.f);
    // vertical rope height
    vRopeHeight = ini->GetFloat(section, "fVRopeHeight", 1.f);
    // horizontal rope height
    hRopeHeight = ini->GetFloat(section, "fHRopeHeight", 1.f);
    // beam height relative to triangle height
    fBalkHeight = ini->GetFloat(section, "fBalkHeight", 0.1f);
    fBalkWidth = ini->GetFloat(section, "fBalkWidth", 1.2f);
    // the square of the distance from which the cables are not visible
    fVantMaxDist = ini->GetFloat(section, "fVantMaxDist", 10000.f);
    // Guy motion sampling step
    ZERO_CMP_VAL = ini->GetFloat(section, "fDiscrValue", 0.01f);
    // the maximum change in the guy position at which the guy stops being displayed
    MAXFALL_CMP_VAL = ini->GetFloat(section, "fDisapearValue", 5.f);

    VantId = 1;
}

void VANTZ::LoadIni()
{
    char section[256];
    char param[256];

    auto ini = fio->OpenIniFile("resource\\ini\\rigging.ini");
    if (!ini)
    {
        throw std::runtime_error("rigging.ini file not found!");
    }

    sprintf(section, "VANTS_Z");

    // texture name
    ini->ReadString(section, "TextureName", param, sizeof(param) - 1, "vant.tga");
    if (texl != -1)
    {
        if (strcmp(TextureName, param))
            if (RenderService)
            {
                delete[] TextureName;
                const auto len = strlen(param) + 1;
                TextureName = new char[len];
                memcpy(TextureName, param, len);
                RenderService->TextureRelease(texl);
                texl = RenderService->TextureCreate(TextureName);
            }
    }
    else
    {
        const auto len = strlen(param) + 1;
        TextureName = new char[len];
        memcpy(TextureName, param, len);
    }
    // rope thickness
    ROPE_WIDTH = ini->GetFloat(section, "fWidth", 0.1f);
    // number of ropes
    ROPE_QUANT = (int)ini->GetInt(section, "fRopeQuant", 5);
    if (ROPE_QUANT < 2)
        ROPE_QUANT = 2;
    // xBeg horizontal rope texture coordinates
    ropeXl = ini->GetFloat(section, "fHRopeXbeg", 0.5f);
    ropeXr = ini->GetFloat(section, "fHRopeXend", 1.f);
    // triangle texture coordinates
    treangXl = ini->GetFloat(section, "fTreangXbeg", 0.f);
    treangXr = ini->GetFloat(section, "fTreangXend", 0.5f);
    treangYu = ini->GetFloat(section, "fTreangYbeg", 0.f);
    treangYd = ini->GetFloat(section, "fTreangYend", 1.f);
    // beam texture coordinates
    balkYu = ini->GetFloat(section, "fBalkYbeg", 0.6f);
    balkYd = ini->GetFloat(section, "fBalkYend", 1.f);
    // vertical rope texture coordinates
    vRopeXl = ini->GetFloat(section, "fVRopeXbeg", 0.f);
    vRopeXr = ini->GetFloat(section, "fVRopeXend", 0.1f);
    // upper triangle width
    upWidth = ini->GetFloat(section, "fTreangWidth", 1.f);
    // the height of the upper triangle
    upHeight = ini->GetFloat(section, "fTreangHeight", 1.f);
    // vertical rope height
    vRopeHeight = ini->GetFloat(section, "fVRopeHeight", 1.f);
    // horizontal rope height
    hRopeHeight = ini->GetFloat(section, "fHRopeHeight", 1.f);
    // beam height relative to triangle height
    fBalkHeight = ini->GetFloat(section, "fBalkHeight", 0.1f);
    fBalkWidth = ini->GetFloat(section, "fBalkWidth", 1.2f);
    // the square of the distance from which the cables are not visible
    fVantMaxDist = ini->GetFloat(section, "fVantMaxDist", 10000.f);
    // Guy motion sampling step
    ZERO_CMP_VAL = ini->GetFloat(section, "fDiscrValue", 0.01f);
    // the maximum change in the guy position at which the guy stops being displayed
    MAXFALL_CMP_VAL = ini->GetFloat(section, "fDisapearValue", 5.f);

    VantId = 2;
}

void VANT_BASE::PlaceVertices(const storm::rigging::Vertices &vertices, const VANTDATA &vant, const glm::vec3 &uPos,
                              const glm::vec3 &lPos, const glm::vec3 &rPos) const
{
    const glm::vec3 horzDirect = storm::math::normalizeOrZero(rPos - lPos);
    const glm::vec3 vertDirect = storm::math::normalizeOrZero((rPos + lPos) * .5f - uPos);
    const glm::vec3 half = horzDirect * (upWidth * .5f);
    const glm::vec3 drop = vertDirect * upHeight * (1.f - fBalkHeight);
    uint32_t iv = vant.sv;

    // Set angles point: a flat net, seen and lit from both sides
    const glm::vec3 net[7] = {uPos, uPos - half + drop, uPos + half + drop, uPos - half + drop, uPos + half + drop,
                              lPos, rPos};
    for (const glm::vec3 &position : net)
    {
        vertices.SetPosition(iv, position);
        vertices.SetNormal(iv++, glm::cross(horzDirect, vertDirect));
    }

    // set beam points
    for (const glm::vec3 &side : {-half, half})
    {
        const glm::vec3 beam = uPos + side + vertDirect * upHeight;
        vertices.SetPosition(iv, uPos + side + drop);
        vertices.SetNormal(iv++, -vertDirect);
        for (const int edge : {0, VANT_EDGE / 2})
        {
            vertices.SetPosition(iv, beam + vant.pos[edge] * fBalkWidth);
            vertices.SetNormal(iv++, vant.pos[edge]);
        }
    }

    // Set up ropes points, then down ones
    const glm::vec3 starts[2] = {uPos - half + vertDirect * upHeight, lPos};
    const glm::vec3 steps[2] = {horzDirect * (upWidth / static_cast<float>(ROPE_QUANT - 1)),
                                (rPos - lPos) / static_cast<float>(ROPE_QUANT - 1)};
    for (int end = 0; end < 2; end++)
    {
        glm::vec3 sp = starts[end];
        for (int i = 0; i < ROPE_QUANT; i++)
        {
            for (int j = 0; j <= VANT_EDGE; j++)
            {
                vertices.SetPosition(iv, sp + vant.pos[j % VANT_EDGE]);
                vertices.SetNormal(iv++, vant.pos[j % VANT_EDGE]);
            }
            sp += steps[end];
        }
    }
}

void VANT_BASE::doMove()
{
    glm::vec3 uPos, lPos, rPos;

    const storm::rigging::Vertices pv(RenderService->LockVertexBuffer(vBuf), material_.format());
    if (pv)
    {
        for (int vn = 0; vn < vantQuantity; vn++)
        {
            if (gdata[vlist[vn]->HostGroup].bDeleted || vlist[vn]->bDeleted)
            {
                if (!storm::loading::active) bYesDeleted = true;
                continue;
            }
            uPos = storm::math::inverseTransformPoint(*gdata[vlist[vn]->HostGroup].pMatWorld, storm::math::transformPoint(*vlist[vn]->pUpMatWorld, vlist[vn]->pUp));
            lPos = storm::math::inverseTransformPoint(*gdata[vlist[vn]->HostGroup].pMatWorld, storm::math::transformPoint(*vlist[vn]->pDownMatWorld, vlist[vn]->pLeft));
            rPos = storm::math::inverseTransformPoint(*gdata[vlist[vn]->HostGroup].pMatWorld, storm::math::transformPoint(*vlist[vn]->pDownMatWorld, vlist[vn]->pRight));

            if (!storm::loading::active &&
                (!VectCmp(lPos, vlist[vn]->pLeftStart, MAXFALL_CMP_VAL) ||
                 !VectCmp(uPos, vlist[vn]->pUpStart, MAXFALL_CMP_VAL)))
            {
                vlist[vn]->bDeleted = true; // set the sign of guy removal
                bYesDeleted = true;
            }

            if (!VectCmp(lPos, vlist[vn]->pLeftOld, ZERO_CMP_VAL) || !VectCmp(uPos, vlist[vn]->pUpOld, ZERO_CMP_VAL))
            {
                // Set last parameters
                vlist[vn]->pLeftOld = lPos;
                vlist[vn]->pUpOld = uPos;

                PlaceVertices(pv, *vlist[vn], uPos, lPos, rPos);
            }
        }

        RenderService->UnLockVertexBuffer(vBuf);
    }
}

bool VANT_BASE::VectCmp(glm::vec3 v1, glm::vec3 v2, float minCmpVal) // return true if equal
{
    const glm::vec3 dv = v1 - v2;

    if (dv.x > minCmpVal || dv.x < -minCmpVal || dv.y > minCmpVal || dv.y < -minCmpVal || dv.z > minCmpVal ||
        dv.z < -minCmpVal)
        return false;
    return true;
}

void VANT_BASE::FirstRun()
{
    if (nVert > 0 && nIndx > 0)
    {
        VERTEX_BUFFER_RELEASE(RenderService, vBuf);
        INDEX_BUFFER_RELEASE(RenderService, iBuf);
        vBuf = RenderService->CreateVertexBuffer(material_.format().fvf(), nVert * material_.format().stride(),
                                                 D3DUSAGE_WRITEONLY);
        iBuf = RenderService->CreateIndexBuffer(nIndx * 6);
        SetVertexes();
        SetIndex();
    }

    bUse = (vBuf != -1 && iBuf != -1);

    bRunFirstTime = false;
    wVantLast = vantQuantity;
}

void VANT_BASE::SetAdd(int firstNum)
{
    // set vertex and index buffers
    for (int vn = firstNum; vn < vantQuantity; vn++)
    {
        while (vlist[vn]->pUpMatWorld == nullptr || vlist[vn]->pDownMatWorld == nullptr)
        {
            delete vlist[vn];
            vantQuantity--;
            if (vantQuantity > 0)
            {
                VANTDATA **oldvlist = vlist;
                vlist = new VANTDATA *[vantQuantity];
                if (vlist == nullptr)
                    vlist = oldvlist;
                if (vn > 0)
                    memcpy(vlist, oldvlist, sizeof(VANTDATA *) * vn);
                if (vn < vantQuantity)
                    memcpy(&vlist[vn], &oldvlist[vn + 1], sizeof(VANTDATA *) * (vantQuantity - vn));
                if (vlist != oldvlist)
                    delete[] oldvlist;
            }
            else
            {
                delete[] vlist;
                vlist = nullptr;
            }
            if (vn == vantQuantity)
                break;
        }
        if (vn == vantQuantity)
            break;

        // Set normals with length equal the rope width
        glm::mat4 tmat;
        storm::math::viewMatrix(tmat, .5f * (vlist[vn]->pLeft + vlist[vn]->pRight), vlist[vn]->pUp, glm::vec3(0.f, 0.f, 1.f));
        float ca, sa;
        for (int i = 0; i < VANT_EDGE; i++)
        {
            ca = cosf(static_cast<float>(i) / static_cast<float>(VANT_EDGE) * 2.f * PI);
            sa = sinf(static_cast<float>(i) / static_cast<float>(VANT_EDGE) * 2.f * PI);
            vlist[vn]->pos[i] = storm::math::inverseTransformNormal(tmat, glm::vec3(ROPE_WIDTH / 2.f * ca, ROPE_WIDTH / 2.f * sa, 0.f));
        }

        vlist[vn]->nv = (VANT_EDGE + 1) * ROPE_QUANT * 2 + 7 + 6;
        vlist[vn]->nt = VANT_EDGE * ROPE_QUANT * 2 + 3 + 8;
    }
}

void VANT_BASE::DoSTORM_DELETE()
{
    // for all deleted groups, delete the guys that belong them
    int ngn = 0;
    int nvn = 0;
    nVert = 0;
    nIndx = 0;
    for (int gn = 0; gn < groupQuantity; gn++)
    {
        int gs = 0; // group size
        gdata[gn].sVert = nVert;
        gdata[gn].sIndx = nIndx;
        gdata[gn].nVert = 0;
        gdata[gn].nIndx = 0;
        for (int idx = 0; idx < gdata[gn].vantQuantity; idx++)
        {
            const int vn = gdata[gn].vantIdx[idx];
            if (vlist[vn]->bDeleted || gdata[gn].bDeleted)
            {
                delete vlist[vn];
                continue;
            }

            vlist[vn]->HostGroup = ngn;
            vlist[vn]->sv = nVert;
            vlist[vn]->st = nIndx;
            gdata[gn].nVert += vlist[vn]->nv;
            gdata[gn].nIndx += vlist[vn]->nt;
            nVert += vlist[vn]->nv;
            nIndx += vlist[vn]->nt * 3;

            gdata[gn].vantIdx[gs++] = nvn;

            // put the guy on the right places in the list
            vlist[nvn++] = vlist[vn];
        }

        // if the group is empty, then delete it
        if (gs == 0)
        {
            delete[] gdata[gn].vantIdx;
            continue;
        }

        gdata[gn].vantQuantity = gs;
        // put the group in the right place in the list
        if (ngn < gn)
            memcpy(&gdata[ngn], &gdata[gn], sizeof(GROUPDATA));
        ngn++;
    }

    nIndx /= 3;
    // if there are no more guys, then remove them all
    if (ngn == 0 || nvn == 0)
    {
        vantQuantity = groupQuantity = 0;
        VERTEX_BUFFER_RELEASE(RenderService, vBuf);
        INDEX_BUFFER_RELEASE(RenderService, iBuf);
        delete[] vlist;
        vlist = nullptr;
        delete[] gdata;
        gdata = nullptr;
    }
    else if (nvn != vantQuantity || ngn != groupQuantity)
    {
        vantQuantity = nvn;
        groupQuantity = ngn;
        VERTEX_BUFFER_RELEASE(RenderService, vBuf);
        INDEX_BUFFER_RELEASE(RenderService, iBuf);
        vBuf = RenderService->CreateVertexBuffer(material_.format().fvf(), nVert * material_.format().stride(),
                                                 D3DUSAGE_WRITEONLY);
        iBuf = RenderService->CreateIndexBuffer(nIndx * 6);
        SetVertexes();
        SetIndex();
    }

    bYesDeleted = false;
    wVantLast = vantQuantity;
    bUse = vantQuantity > 0;
}
