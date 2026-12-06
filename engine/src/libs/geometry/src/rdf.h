/******************************************************************************
File:  rdf.h

Author:   Nick Chirkov
Copyright (C) 2000, 2001 Nick Chirkov

Comments:
geometry file format
******************************************************************************/

#pragma once

// Headers before the packing: their types (glm, and the std templates glm pulls in) must keep their normal layout,
// or a TU that includes this file first packs them differently from the rest of the program (ODR violation).
#include <algorithm>
#include <cstdint>

#include "storm_glm.h"

#pragma pack(push, 1)

/*

RDF_HEAD;
NAMES;
textures;
materials;
lights;
labels;
objects;
triangles;
vertex_buffers;
vertices;

BSP_HEAD
BSP_NODE - bsp nodes
BSP_VERTEX - bsp vertices
BSP_TRIANGLE - bsp triangles

*/

// header

#define RDF_VERSION '1.05'
// The newer exporter's files: the records of 1.05 byte for byte (their materials hold fixed defaults; per-object
// materials come from the model's .json file beside it), but for the animated vertex (RDF_AVERTEX4).
#define RDF_VERSION_1_06 '1.06'
inline bool RdfVersionSupported(int32_t version)
{
    return version == RDF_VERSION || version == RDF_VERSION_1_06;
}

enum RDF_FLAGS
{
    FLAGS_VISIBLE_PRESENT = 1,
    FLAGS_BSP_PRESENT = 2,
    RDFFLAGS_FORCEDWORD = 0x7FFFFFFF
};

struct RDF_HEAD
{
    int32_t version; // RDF_VERSION
    int32_t flags;   // combination of RDF_FLAGS
    int32_t name_size;
    int32_t names;
    int32_t ntextures;
    int32_t nmaterials;
    int32_t nlights;
    int32_t nlabels;
    int32_t nobjects;
    int32_t ntriangles;
    int32_t nvrtbuffs;

    glm::vec3 bbox_size, bbox_center;
    float radius;
};

// strings
// char NAMES[name_size];

// names of textures used
struct RDF_TEXTURE
{
    int32_t name;
};

// material
enum RDF_TEXTURE_TYPE
{
    TEXTURE_NONE = 0,
    TEXTURE_BASE,
    TEXTURE_NORMAL,
    TEXTURE_FORCE_DWORD = 0x7FFFFFFF
};

struct RDF_MATERIAL
{
    int32_t group_name;
    int32_t name;
    float diffuse;         // 0 - no diffuse material
    float specular, gloss; // spec=0 - no specular, gloss is a power of cosine
    float selfIllum;       // for area light sources
    RDF_TEXTURE_TYPE texture_type[4];
    int32_t texture[4];
};

// dynamic light
enum RDF_LIGHT_TYPE
{
    LIGHT_POINT = 0,
    LIGHT_SPOT,
    LIGHT_DIRECTIONAL,
    LIGHT_FORCE_DWORD = 0x7FFFFFFF
};

enum RDF_LIGHT_FLAGS
{
    LIGHT_SHADOW = 1,
    LIGHT_FORCEDWORD = 0x7FFFFFFF
};

struct RDF_LIGHT
{
    int32_t flags;
    RDF_LIGHT_TYPE type;
    int32_t group_name;
    int32_t name;
    float r, g, b;
    float range;
    glm::vec3 pos;
    float atten[3];
    float inner, outer, falloff;
    glm::vec3 dir;
};

// label
enum RDF_LABEL_FLAGS
{
    LABEL_FORCEDWORD = 0x7FFFFFFF
};

struct RDF_LABEL
{
    int32_t group_name;
    int32_t name;
    int32_t flags; // combination of LABEL_FLAGS
    float m[4][4];
    int32_t bones[4];
    float weight[4];
};

// object
enum RDF_OBJECT_FLAGS
{
    VISIBLE = (1 << 0),
    STATIC_LIGHT_ENABLE = (1 << 1),
    // if no - object will not be lited
    DINAMIC_LIGHT_ENABLE = (1 << 2),
    // if no - no dynamic lighting perfomed
    CAST_SHADOWS_ENABLE = (1 << 3),
    // if material makes shadows
    COLLISION_ENABLE = (1 << 4),
    // if yes - object will be stored to BSP
    VERTEX_WEIGHT = (1 << 5),
    MERGE = (1 << 6),
    // object is "merged"-type
    CULLENABLE = (1 << 7),
    // single-sided object
    OBJECT_FORCEDWORD = 0x7FFFFFFF
};

struct RDF_OBJECT
{
    int32_t group_name;
    int32_t name;
    int32_t flags;
    glm::vec3 center;
    float radius;
    int32_t vertex_buff;
    int32_t ntriangles, striangle, nvertices, svertex;
    int32_t material;
    int32_t lights[8];
    int32_t bones[4];
    int32_t atriangles;
};

// triangle 16bit indices
struct RDF_TRIANGLE
{
    unsigned short vindex[3];
};

// vertex buffer descriptor
struct RDF_VERTEXBUFF
{
    int32_t type;
    int32_t size;
};

// vertex type
struct RDF_VERTEX0
{
    glm::vec3 pos;
    glm::vec3 norm;
    int32_t color;
    float tu0, tv0;
};

struct RDF_VERTEX1
{
    glm::vec3 pos;
    glm::vec3 norm;
    int32_t color;
    float tu0, tv0;
    float tu1, tv1;
};

struct RDF_VERTEX2
{
    glm::vec3 pos;
    glm::vec3 norm;
    int32_t color;
    float tu0, tv0;
    float tu1, tv1;
    float tu2, tv2;
};

struct RDF_VERTEX3
{
    glm::vec3 pos;
    glm::vec3 norm;
    int32_t color;
    float tu0, tv0;
    float tu1, tv1;
    float tu2, tv2;
    float tu3, tv3;
};

//-------------------animated vertex---------------
struct RDF_AVERTEX0
{
    glm::vec3 pos;
    float weight;
    uint32_t boneid;
    glm::vec3 norm;
    int32_t color;
    float tu0, tv0;
};

// The animated vertex of 1.06 files: up to four bones, the weights of the first three (the fourth has the rest), one
// byte per bone in `bones`, lowest byte first.
struct RDF_AVERTEX4
{
    glm::vec3 pos;
    float weight[3];
    uint32_t bones;
    glm::vec3 norm;
    int32_t color;
    float tu0, tv0;
};
static_assert(sizeof(RDF_AVERTEX4) == sizeof(RDF_AVERTEX0) + 8);

// The bytes a vertex of a buffer of `type` takes in a file of `version`.
inline int32_t RdfVertexStride(int32_t version, int32_t type)
{
    if (type & 4)
        return version == RDF_VERSION_1_06 ? int32_t(sizeof(RDF_AVERTEX4)) : int32_t(sizeof(RDF_AVERTEX0));
    return int32_t(sizeof(RDF_VERTEX0)) + (type & 3) * 8;
}

// A four-bone vertex as the engine's two-bone one: the two strongest bones, their weights scaled to sum to 1.
// Returns the weight of the bones left out.
inline float RdfTwoStrongestBones(const RDF_AVERTEX4 &in, RDF_AVERTEX0 &out)
{
    const float weight[4] = {in.weight[0], in.weight[1], in.weight[2],
                             1.0f - in.weight[0] - in.weight[1] - in.weight[2]};
    int first = 0;
    for (int i = 1; i < 4; ++i)
        if (weight[i] > weight[first])
            first = i;
    int second = first == 0 ? 1 : 0;
    for (int i = 0; i < 4; ++i)
        if (i != first && weight[i] > weight[second])
            second = i;
    const float kept = weight[first] + std::max(weight[second], 0.0f);
    const uint32_t bone_first = (in.bones >> (8 * first)) & 0xFFu;
    const uint32_t bone_second = weight[second] > 0.0f ? (in.bones >> (8 * second)) & 0xFFu : bone_first;
    out.pos = in.pos;
    out.weight = kept > 0.0f ? weight[first] / kept : 1.0f;
    out.boneid = bone_first | (bone_second << 8);
    out.norm = in.norm;
    out.color = in.color;
    out.tu0 = in.tu0;
    out.tv0 = in.tv0;
    return std::max(1.0f - kept, 0.0f);
}

// bsp
struct RDF_BSPHEAD
{
    int32_t nnodes;
    int32_t nvertices;
    int32_t ntriangles;
};

struct RDF_BSPTRIANGLE
{
    unsigned char vindex[3][3];

    constexpr int32_t getIndex(size_t i) const {
        return (vindex[i][0] << 0) | (vindex[i][1] << 8) | (vindex[i][2] << 16);
    }
};

#define RDF_BSPVERTEX glm::vec3

struct BSP_NODE
{
    glm::vec3 norm;
    float pd;
    uint32_t node : 22, sign : 1, left : 1, nfaces : 4, right : 2, type : 2;

    int32_t face;
};

#pragma pack(pop)
