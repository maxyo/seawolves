#include "sailors_way_points.h"

#include "core.h"

#include "v_file_service.h"
#include "vma.hpp"

#include <fmt/ranges.h>
#include <spdlog/spdlog.h>

#include <set>

bool Point::IsMast() const
{
    return (pointType == PT_TYPE_MAST_1 || pointType == PT_TYPE_MAST_2 || pointType == PT_TYPE_MAST_3 ||
            pointType == PT_TYPE_MAST_4 || pointType == PT_TYPE_MAST_5);
};

bool Point::IsCannon() const
{
    return (pointType == PT_TYPE_CANNON_L || pointType == PT_TYPE_CANNON_R || pointType == PT_TYPE_CANNON_F ||
            pointType == PT_TYPE_CANNON_B);
};

bool Point::IsNest() const
{
    return pointType >= PT_TYPE_NEST_1 && pointType <= PT_TYPE_NEST_5;
}

bool Point::IsOnMast(int mast) const
{
    return pointType == PT_TYPE_MAST_1 + mast - 1 || (IsNest() && pointType == PT_TYPE_NEST_1 + mast - 1);
}

glm::vec3 Point::Position() const
{
    return {x, y, z};
}

Path SailorsPoints::FindPath(int from, int to) const
{
    return {.point = FindDeckWay(steps, from, to).points};
}

void SailorsPoints::UpdateLinks()
{
    steps.assign(points.point.size(), {});
    for (const auto &link : links.link)
    {
        const float length = Dest(points.point[link.first].Position(), points.point[link.next].Position());
        steps[link.first].push_back({link.next, length});
        steps[link.next].push_back({link.first, length});
    }
}

int SailorsPoints::WriteToFile(std::string fileName)
{

    auto pIni = fio->OpenIniFile(fileName.c_str());
    if (!pIni)
        pIni = fio->CreateIniFile(fileName.c_str(), false);

    if (!pIni)
    {
        core.Trace("Warning! Can`t open '%s' for write", fileName.c_str());
        return 0;
    }

    pIni->DeleteSection("SIZE");
    pIni->DeleteSection("POINT_DATA");
    pIni->DeleteSection("LINK_DATA");

    pIni->WriteLong("SIZE", "points", points.count);
    pIni->WriteLong("SIZE", "links", links.count);

    char buffer[256];
    char str[64];

    for (auto i = 0; i < points.count; i++)
    {
        sprintf_s(str, sizeof(str), "%s%d", "point ", i);
        sprintf_s(buffer, sizeof(buffer), "%f,%f,%f,%d", points.point[i].x, points.point[i].y, points.point[i].z,
                  points.point[i].pointType);
        pIni->WriteString("POINT_DATA", str, buffer);
    }

    for (auto i = 0; i < links.count; i++)
    {
        sprintf_s(str, sizeof(str), "%s%d", "link ", i);
        sprintf_s(buffer, sizeof(buffer), "%d,%d", links.link[i].first, links.link[i].next);
        pIni->WriteString("LINK_DATA", str, buffer);
    }

    return 0;
    // UNGUARD
};

int SailorsPoints::ReadFromFile(std::string fileName)
{

    char param[256];
    char str[64];

    auto pIni = fio->OpenIniFile(fileName.c_str());

    if (!pIni)
    {
        core.Trace("Sailors : Can`t open '%s'", fileName.c_str());
        return 0;
    }

    pIni->ReadString("SIZE", "points", param, sizeof(param) - 1);
    sscanf(param, "%d", &points.count);

    float x, y, z;
    uint32_t type;

    // A point of an unknown type is kept as a step of the way that no sailor heads for.
    std::set<uint32_t> unknown;
    std::vector<int> untyped;
    points.point.resize(points.count);
    for (auto i = 0; i < points.count; i++)
    {
        sprintf_s(str, sizeof(str), "%s%d", "point ", i);
        pIni->ReadString("POINT_DATA", str, param, sizeof(param) - 1);

        x = y = z = 0.0f;
        type = PT_TYPE_NORMAL;
        if (sscanf(param, "%f,%f,%f,%u", &x, &y, &z, &type) < 4)
            untyped.push_back(i);
        if (type > PT_TYPE_NEST_5 || type == 12)
        {
            unknown.insert(type);
            type = PT_TYPE_NOT_TARGETPOINT;
        }

        points.point[i].x = x;
        points.point[i].y = y;
        points.point[i].z = z;
        points.point[i].pointType = static_cast<PointType>(type);
    }
    if (!unknown.empty())
        spdlog::error("Sailors: {}: point types {} are not point types; no sailor heads for those points", fileName,
                      fmt::join(unknown, ", "));

    if (!untyped.empty())
        spdlog::error("Sailors: {}: points {} have no type; they are plain points", fileName, fmt::join(untyped, ", "));

    pIni->ReadString("SIZE", "links", param, sizeof(param) - 1);
    sscanf(param, "%d", &links.count);

    int first, next;

    links.link.clear();
    for (auto i = 0; i < links.count; i++)
    {
        sprintf_s(str, sizeof(str), "%s%d", "link ", i);
        pIni->ReadString("LINK_DATA", str, param, sizeof(param) - 1);

        if (sscanf(param, "%d,%d", &first, &next) != 2 || first < 0 || first >= points.count || next < 0 ||
            next >= points.count)
        {
            spdlog::error("Sailors: {}: link {} = '{}' joins no two points; left out", fileName, i, param);
            continue;
        }
        links.link.push_back({first, next});
    }
    links.count = static_cast<int>(links.link.size());

    UpdateLinks();

    return 0;
    // UNGUARD
};
