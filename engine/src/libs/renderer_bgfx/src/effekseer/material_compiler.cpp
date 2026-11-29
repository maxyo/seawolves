#include "effekseer/material_compiler.hpp"

#include "texture/core/cache.hpp"

#include <EffekseerRendererCommon/EffekseerRenderer.CommonUtils.h>
#include <GLSLGenerator/ShaderGenerator.h>
#include <SPIRV/GlslangToSpv.h>
#include <bgfx/bgfx.h>
#include <bgfxrenderer.h>
#include <glslang/MachineIndependent/localintermediate.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <mutex>
#include <sstream>

namespace storm::render::effekseer
{
namespace
{
// The one output function of every Effekseer fragment shader (effekseer/shaders/efk_scene_out.sh, with the engine's
// fx_scene_out.sh and fx_tonemap.sh), and its uniform, which the renderer's value fills (efkbgfx SetSceneOut).
constexpr const char *kSceneOut =
#include "efk_scene_out.inc"
    ;
constexpr const char *kSceneOutUniform = "u_fxSceneOut";

constexpr const char *kPins =
#include "efk_material_pins.inc"
    ;

// The game's largest generic code is 2,470 bytes (28.11's 91 materials): beyond a bound the generator's work, its
// std::regex's recursion and the driver's stack copy of the generated text grow with the file.
constexpr size_t kMaxGenericCode = 8 * 1024;

// bgfx's shader container, version 14 (bgfx src/shader.h, renderer_gl.cpp and renderer_vk.cpp ShaderXX::create read
// it; tools/shaderc writes it). The ids below are bgfx's own, from src/vertexlayout.cpp (attribToId), src/shader.cpp
// (textureDimensionToId) and src/bgfx_p.h (kUniformSamplerBit): they are not in its public headers.
constexpr uint8_t kContainerVersion = 14;
constexpr uint8_t kUniformSamplerBit = 0x20;
constexpr uint8_t kTextureDimension2D = 0x02;
// Vulkan binding layout (bgfx src/shader.h): the uniform block of the vertex stage at 0, of the fragment stage at 1;
// the texture of unit s at s + 2, its sampler 16 above.
constexpr int kVertexBlockBinding = 0, kFragmentBlockBinding = 1, kTextureBindingShift = 2, kSamplerBindingShift = 16;

struct Attribute
{
    const char *generated; // the generator's name
    const char *bgfx_name; // bgfx's attribute name (OpenGL ES binds by name)
    uint16_t bgfx_id;      // bgfx's attribute id (Vulkan binds by the container's order)
};
// The sprite program's inputs in efkbgfx's material vertex layout (EffekseerRenderer::GetMaterialSpriteVertexLayout:
// NORMAL 0..2 are colour, normal and tangent), and the model program's in its model layout.
constexpr Attribute kSpriteAttributes[] = {
    {"atPosition", "a_position", 0x0001},      {"atColor", "a_color0", 0x0005},
    {"atNormal", "a_normal", 0x0002},          {"atTangent", "a_tangent", 0x0003},
    {"atTexCoord", "a_texcoord0", 0x0010},     {"atTexCoord2", "a_texcoord1", 0x0011},
    {"atParticleTime", "a_texcoord2", 0x0012},
};
constexpr Attribute kModelAttributes[] = {
    {"a_Position", "a_position", 0x0001},   {"a_Normal", "a_normal", 0x0002},
    {"a_Binormal", "a_bitangent", 0x0004},  {"a_Tangent", "a_tangent", 0x0003},
    {"a_TexCoord1", "a_texcoord0", 0x0010}, {"a_TexCoord2", "a_texcoord1", 0x0011},
    {"a_Color", "a_color0", 0x0005},
};

std::vector<std::string> split_words(const std::string &line)
{
    std::vector<std::string> words;
    std::istringstream in(line);
    for (std::string word; in >> word;)
        words.push_back(word);
    return words;
}

bool is_identifier_char(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

// Every whole-word `from` in `text` becomes `to`.
std::string replace_word(const std::string &text, std::string_view from, std::string_view to)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size();)
    {
        if (text.compare(i, from.size(), from) == 0 && (i == 0 || !is_identifier_char(text[i - 1])) &&
            (i + from.size() == text.size() || !is_identifier_char(text[i + from.size()])))
        {
            out += to;
            i += from.size();
        }
        else
            out += text[i++];
    }
    return out;
}

void init_glslang()
{
    // glslang counts its clients (ncnn is the other); this one stays for the process.
    static std::once_flag once;
    std::call_once(once, [] { glslang::InitializeProcess(); });
}

// The generated stage after glslang's preprocessor (the generator's macros and #ifdefs resolved), sorted into what
// is fitted to bgfx and what is kept as it is.
struct Declaration
{
    std::string type, name;
    int count = 1; // array length
    std::string qualifiers;
};
struct Stage
{
    std::vector<std::string> extensions; // "#extension" lines
    std::vector<std::string> body;       // in order; "\x01" marks the place of the uniform declarations
    std::vector<Declaration> inputs, outputs, values, samplers;
};

// glslang's default limits with loops of GLSL ES 1.00's Appendix A only (a constant-initialised index compared with a
// constant, changed only by its step), the only loops the generator writes (its noise functions): a file's
// `for(;;)` or `while (true)` would hang the driver or the GPU.
const TBuiltInResource &resources()
{
    static const TBuiltInResource limits = [] {
        TBuiltInResource r = *GetDefaultResources();
        r.limits.nonInductiveForLoops = false;
        r.limits.whileLoops = false;
        r.limits.doWhileLoops = false;
        return r;
    }();
    return limits;
}

std::optional<std::string> preprocess(EShLanguage language, const std::string &source, std::string &output)
{
    glslang::TShader shader(language);
    const char *text = source.c_str();
    shader.setStrings(&text, 1);
    glslang::TShader::ForbidIncluder includer;
    if (!shader.preprocess(&resources(), 300, EEsProfile, false, false, EShMsgDefault, &output, includer))
        return std::string("preprocessor: ") + shader.getInfoLog();
    return std::nullopt;
}

// "uniform [precision] type name[N];" and "[centroid] in|out [precision] type name;", or nothing.
std::optional<Declaration> parse_declaration(const std::vector<std::string> &words, size_t first)
{
    Declaration d;
    size_t i = first;
    for (; i < words.size() && (words[i] == "centroid" || words[i] == "flat" || words[i] == "highp" ||
                                words[i] == "mediump" || words[i] == "lowp");
         ++i)
        if (words[i] == "centroid" || words[i] == "flat")
            d.qualifiers += words[i] + " ";
    if (i + 2 != words.size() || words[i + 1].empty() || words[i + 1].back() != ';')
        return std::nullopt;
    d.type = words[i];
    std::string name = words[i + 1].substr(0, words[i + 1].size() - 1);
    if (const size_t open = name.find('['); open != std::string::npos)
    {
        if (name.back() != ']')
            return std::nullopt;
        d.count = std::atoi(name.substr(open + 1).c_str());
        name.resize(open);
        if (d.count <= 0)
            return std::nullopt;
    }
    if (name.empty() || !std::all_of(name.begin(), name.end(), is_identifier_char))
        return std::nullopt;
    d.name = name;
    return d;
}

std::optional<std::string> sort_stage(const std::string &preprocessed, bool vertex, Stage &stage)
{
    std::istringstream in(preprocessed);
    bool marked = false;
    for (std::string line; std::getline(in, line);)
    {
        const std::vector<std::string> words = split_words(line);
        if (words.empty())
            continue;
        if (words[0] == "#version")
            continue;
        if (words[0] == "#extension")
        {
            stage.extensions.push_back(line);
            continue;
        }
        const bool uniform = words[0] == "uniform";
        const size_t io = words[0] == "centroid" || words[0] == "flat" ? 1 : 0;
        const bool input = words.size() > io && words[io] == "in";
        const bool output = words.size() > io && words[io] == "out";
        if (!uniform && !input && !output)
        {
            stage.body.push_back(line);
            continue;
        }
        std::optional<Declaration> d = parse_declaration(words, uniform ? 1 : io + 1);
        if (!d)
            return "unexpected declaration: " + line;
        if (io)
            d->qualifiers = words[0] + " " + d->qualifiers;
        if (uniform)
        {
            if (d->type == "sampler2D")
                stage.samplers.push_back(*d);
            else if (d->type == "vec4" || d->type == "mat4")
                stage.values.push_back(*d);
            else
                return "uniform of an unsupported type: " + line;
            if (!marked)
                stage.body.push_back("\x01");
            marked = true;
        }
        else if (input)
            stage.inputs.push_back(*d);
        else
            stage.outputs.push_back(*d);
    }
    if (!vertex && !stage.outputs.empty())
        return "the generated fragment stage declares outputs";
    return std::nullopt;
}

const Attribute *find_attribute(std::span<const Attribute> table, const std::string &name)
{
    for (const Attribute &a : table)
        if (name == a.generated)
            return &a;
    return nullptr;
}

std::optional<int> offset_of(const std::vector<std::pair<std::string, int>> &offsets, const std::string &name)
{
    for (const auto &[n, offset] : offsets)
        if (n == name)
            return offset;
    return std::nullopt;
}

int slot_of(const std::vector<std::pair<std::string, int>> &samplers, const std::string &name)
{
    for (const auto &[n, slot] : samplers)
        if (n == name)
            return slot;
    return -1;
}

std::string varying_line(const Declaration &d, const char *direction, int location, bool vulkan)
{
    std::string line = vulkan ? "layout(location = " + std::to_string(location) + ") " : std::string();
    return line + d.qualifiers + direction + " highp " + d.type + " " + d.name + ";";
}

// The stage's text for the backend, fitted to bgfx: highp throughout, attributes under bgfx's names (OpenGL ES) or
// at the container's locations (Vulkan), the uniforms in the stage's block at their buffer offsets and the samplers
// split into texture and sampler (Vulkan).
std::optional<std::string> emit_stage(const Stage &stage, bool vertex, bool model, MaterialBackend backend,
                                      const std::vector<std::pair<std::string, int>> &offsets,
                                      const std::vector<std::pair<std::string, int>> &samplers, std::string &text)
{
    const bool vulkan = backend == MaterialBackend::Vulkan;
    const std::span<const Attribute> attributes =
        model ? std::span<const Attribute>(kModelAttributes) : std::span<const Attribute>(kSpriteAttributes);
    std::ostringstream out;
    out << (vulkan ? "#version 450\n" : "#version 300 es\n");
    for (const std::string &line : stage.extensions)
        out << line << "\n";
    if (vulkan)
        out << "#define gl_InstanceID gl_InstanceIndex\n";
    else
        out << "precision highp float;\nprecision highp int;\nprecision highp sampler2D;\n";
    int location = 0;
    if (vertex)
        for (const Declaration &d : stage.inputs)
        {
            const Attribute *a = find_attribute(attributes, d.name);
            if (!a)
                return "unknown vertex input " + d.name;
            if (vulkan)
                out << "layout(location = " << location++ << ") in highp " << d.type << " " << d.name << ";\n";
            else
                out << "in highp " << d.type << " " << a->bgfx_name << ";\n#define " << d.name << " " << a->bgfx_name
                    << "\n";
        }
    location = 0;
    for (const Declaration &d : vertex ? stage.outputs : stage.inputs)
        out << varying_line(d, vertex ? "out" : "in", location++, vulkan) << "\n";
    for (const std::string &line : stage.body)
    {
        if (line != "\x01")
        {
            out << replace_word(replace_word(line, "lowp", "highp"), "mediump", "highp") << "\n";
            continue;
        }
        std::vector<std::pair<int, const Declaration *>> values;
        for (const Declaration &d : stage.values)
        {
            const std::optional<int> offset = offset_of(offsets, d.name);
            if (!offset)
                return "uniform " + d.name + " has no place in the constant buffer";
            values.emplace_back(*offset, &d);
        }
        std::sort(values.begin(), values.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        if (vulkan && !values.empty())
        {
            out << "layout(std140, binding = " << (vertex ? kVertexBlockBinding : kFragmentBlockBinding) << ") uniform "
                << (vertex ? "EfkVertex" : "EfkPixel") << "\n{\n";
            for (const auto &[offset, d] : values)
                out << "    layout(offset = " << offset << ") highp " << d->type << " " << d->name
                    << (d->count > 1 ? "[" + std::to_string(d->count) + "]" : "") << ";\n";
            // A named instance: the two stages' blocks share member names, which anonymous blocks may not.
            const char *instance = vertex ? "efk_vs" : "efk_ps";
            out << "} " << instance << ";\n";
            for (const auto &[offset, d] : values)
                out << "#define " << d->name << " " << instance << "." << d->name << "\n";
        }
        else
            for (const auto &[offset, d] : values)
                out << "uniform highp " << d->type << " " << d->name
                    << (d->count > 1 ? "[" + std::to_string(d->count) + "]" : "") << ";\n";
        for (const Declaration &d : stage.samplers)
        {
            const int slot = slot_of(samplers, d.name);
            if (slot < 0)
                return "sampler " + d.name + " is not a texture of the material";
            if (vulkan)
                out << "layout(binding = " << slot + kTextureBindingShift << ") uniform highp texture2D " << d.name
                    << "_tex;\nlayout(binding = " << slot + kTextureBindingShift + kSamplerBindingShift
                    << ") uniform sampler " << d.name << "_smp;\n#define " << d.name << " sampler2D(" << d.name
                    << "_tex, " << d.name << "_smp)\n";
            else
                out << "uniform highp sampler2D " << d.name << ";\n";
        }
    }
    if (!vertex)
        out << "layout(location = 0) "
            << "out highp vec4 efk_FragColor;\nvoid main()\n{\n    efk_material_main();\n"
               "    efk_FragColor = efkSceneOut(efk_frag_color);\n}\n";
    text = out.str();
    return std::nullopt;
}

void put(std::vector<uint8_t> &out, const void *data, size_t size)
{
    const auto *p = static_cast<const uint8_t *>(data);
    out.insert(out.end(), p, p + size);
}
template <typename T> void put(std::vector<uint8_t> &out, T value)
{
    put(out, &value, sizeof(value));
}

struct ContainerUniform
{
    std::string name;
    uint8_t type;
    uint16_t num, reg_index, reg_count;
    uint8_t dimension = 0;
};

std::vector<uint8_t> container(bool vertex, uint32_t varying_hash, const std::vector<ContainerUniform> &uniforms,
                               const void *code, size_t code_size, const std::vector<uint16_t> &attributes,
                               uint16_t block_size)
{
    std::vector<uint8_t> out;
    put(out, uint32_t(uint32_t(vertex ? 'V' : 'F') | uint32_t('S') << 8 | uint32_t('H') << 16 |
                      uint32_t(kContainerVersion) << 24));
    put(out, vertex ? uint32_t(0) : varying_hash); // the varyings it reads
    put(out, vertex ? varying_hash : uint32_t(0)); // and writes
    put(out, uint32_t(0));                         // raw buffer bindings: none
    put(out, uint32_t(0));
    put(out, uint16_t(uniforms.size()));
    for (const ContainerUniform &u : uniforms)
    {
        put(out, uint8_t(u.name.size()));
        put(out, u.name.data(), u.name.size());
        put(out, u.type);
        put(out, u.num);
        put(out, u.reg_index);
        put(out, u.reg_count);
        put(out, uint8_t(0)); // texture component type: unused by both backends
        put(out, u.dimension);
        put(out, uint16_t(0)); // texture format
    }
    put(out, uint32_t(code_size));
    put(out, code, code_size);
    put(out, uint8_t(0));
    put(out, uint8_t(attributes.size()));
    for (uint16_t id : attributes)
        put(out, id);
    put(out, block_size);
    return out;
}

std::vector<ContainerUniform> container_uniforms(const Stage &stage, MaterialBackend backend,
                                                 const std::vector<std::pair<std::string, int>> &offsets,
                                                 const std::vector<std::pair<std::string, int>> &samplers,
                                                 uint16_t &block_size)
{
    const bool vulkan = backend == MaterialBackend::Vulkan;
    std::vector<ContainerUniform> uniforms;
    block_size = 0;
    for (const Declaration &d : stage.values)
    {
        const bool matrix = d.type == "mat4";
        const int offset = *offset_of(offsets, d.name); // emit_stage refused the ones without
        ContainerUniform u{d.name, uint8_t(matrix ? bgfx::UniformType::Mat4 : bgfx::UniformType::Vec4),
                           uint16_t(d.count), uint16_t(vulkan ? offset : 0), uint16_t(d.count * (matrix ? 4 : 1))};
        block_size = std::max<uint16_t>(block_size, uint16_t(offset + u.reg_count * 16));
        uniforms.push_back(u);
    }
    for (const Declaration &d : stage.samplers)
    {
        const int slot = slot_of(samplers, d.name);
        uniforms.push_back({d.name, uint8_t(kUniformSamplerBit | bgfx::UniformType::Sampler), 1,
                            uint16_t(vulkan ? slot + kTextureBindingShift : slot), 0, kTextureDimension2D});
    }
    if (!vulkan)
        block_size = 0;
    return uniforms;
}

// Every global of the linked stages against what the containers declare: the line sorter sees a declaration only at
// the start of a line, and one hidden after other text would reach the driver with a binding or a set bgfx's layout
// does not have.
std::optional<std::string> check_globals(const glslang::TProgram &program, bool vertex, const Stage &stage, bool vulkan,
                                         bool model, const std::vector<std::pair<std::string, int>> &samplers)
{
    const glslang::TIntermediate *intermediate = program.getIntermediate(vertex ? EShLangVertex : EShLangFragment);
    const glslang::TIntermAggregate *root = intermediate->getTreeRoot()->getAsAggregate();
    const glslang::TIntermAggregate *linker =
        root && !root->getSequence().empty() ? root->getSequence().back()->getAsAggregate() : nullptr;
    if (!linker || linker->getOp() != glslang::EOpLinkerObjects)
        return std::string("glslang left no table of the stage's globals");
    const auto declared = [](const std::vector<Declaration> &list, const std::string &name) {
        return std::any_of(list.begin(), list.end(), [&](const Declaration &d) { return d.name == name; });
    };
    const std::span<const Attribute> attributes =
        model ? std::span<const Attribute>(kModelAttributes) : std::span<const Attribute>(kSpriteAttributes);
    for (TIntermNode *node : linker->getSequence())
    {
        const glslang::TIntermSymbol *symbol = node->getAsSymbolNode();
        if (!symbol)
            continue;
        const std::string name(symbol->getName().c_str());
        const glslang::TType &type = symbol->getType();
        const glslang::TQualifier &q = type.getQualifier();
        // Built-ins: gl_ names, and on Vulkan the vertex stage's anonymous gl_PerVertex block.
        if (name.starts_with("gl_") ||
            (type.getBasicType() == glslang::EbtBlock && type.getTypeName().compare(0, 3, "gl_") == 0))
            continue;
        const bool set_zero = !q.hasSet() || q.layoutSet == 0;
        bool ours = true;
        switch (q.storage)
        {
        case glslang::EvqUniform:
            if (type.getBasicType() == glslang::EbtBlock)
                ours = vulkan && !q.isPushConstant() && set_zero &&
                       type.getTypeName() == (vertex ? "EfkVertex" : "EfkPixel") &&
                       q.layoutBinding == unsigned(vertex ? kVertexBlockBinding : kFragmentBlockBinding);
            else if (vulkan)
            {
                ours = false;
                for (const auto &[sampler, slot] : samplers)
                    if (name == sampler + "_tex" || name == sampler + "_smp")
                        ours = set_zero &&
                               q.layoutBinding == unsigned(slot + kTextureBindingShift +
                                                           (name.ends_with("_smp") ? kSamplerBindingShift : 0));
            }
            else
                ours = !q.hasBinding() && (declared(stage.values, name) || declared(stage.samplers, name));
            break;
        case glslang::EvqVaryingIn:
            // Vertex inputs keep the generator's names on Vulkan and take bgfx's on OpenGL ES.
            ours = !vertex || vulkan ? declared(stage.inputs, name)
                                     : std::any_of(attributes.begin(), attributes.end(), [&](const Attribute &a) {
                                           return name == a.bgfx_name && declared(stage.inputs, a.generated);
                                       });
            break;
        case glslang::EvqVaryingOut:
            ours = vertex ? declared(stage.outputs, name) : name == "efk_FragColor";
            break;
        case glslang::EvqBuffer:
        case glslang::EvqShared:
            ours = false;
            break;
        default:
            break;
        }
        if (!ours)
            return std::string(vertex ? "vertex" : "fragment") +
                   " stage: a global the material does not declare: " + name;
    }
    return std::nullopt;
}

// Parses and links both stages (the interface between them included); on Vulkan, also the SPIR-V of each.
std::optional<std::string> check(const std::string &vs, const std::string &fs, MaterialBackend backend, bool model,
                                 const Stage &vs_stage, const Stage &fs_stage,
                                 const std::vector<std::pair<std::string, int>> &samplers,
                                 std::vector<uint32_t> &vs_spirv, std::vector<uint32_t> &fs_spirv)
{
    const bool vulkan = backend == MaterialBackend::Vulkan;
    const EShMessages messages =
        EShMessages(EShMsgDefault | (vulkan ? EShMsgSpvRules | EShMsgVulkanRules : EShMsgDefault));
    glslang::TShader vertex(EShLangVertex), fragment(EShLangFragment);
    glslang::TProgram program;
    for (auto [shader, text, language] :
         {std::tuple{&vertex, &vs, EShLangVertex}, std::tuple{&fragment, &fs, EShLangFragment}})
    {
        const char *source = text->c_str();
        shader->setStrings(&source, 1);
        if (vulkan)
        {
            shader->setEnvInput(glslang::EShSourceGlsl, language, glslang::EShClientVulkan, 100);
            shader->setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_0);
            shader->setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
        }
        if (!shader->parse(&resources(), vulkan ? 450 : 300, vulkan ? ECoreProfile : EEsProfile, false, false,
                           messages))
            return std::string(language == EShLangVertex ? "vertex" : "fragment") + " stage: " + shader->getInfoLog();
        program.addShader(shader);
    }
    if (!program.link(messages))
        return std::string("link: ") + program.getInfoLog();
    for (const bool vertex : {true, false})
        if (auto error = check_globals(program, vertex, vertex ? vs_stage : fs_stage, vulkan, model, samplers))
            return error;
    if (vulkan)
    {
        glslang::GlslangToSpv(*program.getIntermediate(EShLangVertex), vs_spirv);
        glslang::GlslangToSpv(*program.getIntermediate(EShLangFragment), fs_spirv);
    }
    return std::nullopt;
}

// One program (sprite or model): generated, fitted, checked, packed.
std::optional<std::string> compile_program(Effekseer::MaterialFile &file, bool model, MaterialBackend backend,
                                           std::vector<uint8_t> &vs_out, std::vector<uint8_t> &fs_out)
{
    // Before the first preprocess: glslang's shared symbol tables come from its process pool only once it exists,
    // else from this worker thread's, freed with the thread.
    init_glslang();
    Effekseer::GLSL::ShaderGenerator generator;
    // OpenGL ES 3.0 text without uniform blocks (as Effekseer's GL renderer on GLES 3), the model program instanced.
    const Effekseer::GLSL::ShaderData generated = generator.GenerateShader(
        &file, model ? Effekseer::MaterialShaderType::Model : Effekseer::MaterialShaderType::Standard,
        Effekseer::UserUniformSlotMax, Effekseer::UserTextureSlotMax, false, false, false, false, 0, false, false,
        false, EffekseerRendererBGFX::kModelInstances);
    static constexpr const char *kCommon =
        "#version 300 es\n#define IN in\n#define OUT out\n#define CENTROID centroid\n";
    const std::string vs_source = std::string(kCommon) + "#define TEX2D textureLod\n" + generated.CodeVS;
    // The generated main writes FRAGCOLOR; it becomes efk_material_main, which emit_stage's main passes through
    // efkSceneOut (its uniform is sorted with the generated ones, after Effekseer's constant buffer). FRAGCOLOR is a
    // macro, as the generator's own output, because materials test it to keep code to the fragment stage.
    const std::string fs_source = std::string(kCommon) + "#define vec3_splat(x) vec3(x)\n" + kSceneOut +
                                  "#define TEX2D texture\nvec4 efk_frag_color;\n#define FRAGCOLOR "
                                  "efk_frag_color\n#define main efk_material_main\n" +
                                  generated.CodePS;
    MaterialUniforms offsets = MaterialUniformOffsets(file, model);
    offsets.pixel.emplace_back(kSceneOutUniform, (offsets.pixel_size + 15) / 16 * 16);
    const std::vector<std::pair<std::string, int>> samplers = MaterialSamplers(file);
    Stage vs, fs;
    std::string vs_text, fs_text, preprocessed;
    if (auto error = preprocess(EShLangVertex, vs_source, preprocessed))
        return error;
    if (auto error = sort_stage(preprocessed, true, vs))
        return "vertex stage: " + *error;
    preprocessed.clear();
    if (auto error = preprocess(EShLangFragment, fs_source, preprocessed))
        return error;
    if (auto error = sort_stage(preprocessed, false, fs))
        return "fragment stage: " + *error;
    if (auto error = emit_stage(vs, true, model, backend, offsets.vertex, samplers, vs_text))
        return "vertex stage: " + *error;
    if (auto error = emit_stage(fs, false, model, backend, offsets.pixel, samplers, fs_text))
        return "fragment stage: " + *error;
    std::vector<uint32_t> vs_spirv, fs_spirv;
    if (auto error = check(vs_text, fs_text, backend, model, vs, fs, samplers, vs_spirv, fs_spirv))
        return error;

    std::string varyings;
    for (const Declaration &d : vs.outputs)
        varyings += d.type + " " + d.name + ";";
    const uint32_t varying_hash = uint32_t(texture::hash64(varyings.data(), varyings.size(), 0));
    std::vector<uint16_t> attributes;
    const std::span<const Attribute> table =
        model ? std::span<const Attribute>(kModelAttributes) : std::span<const Attribute>(kSpriteAttributes);
    for (const Declaration &d : vs.inputs)
        attributes.push_back(find_attribute(table, d.name)->bgfx_id);
    uint16_t vs_block = 0, fs_block = 0;
    const std::vector<ContainerUniform> vs_uniforms =
        container_uniforms(vs, backend, offsets.vertex, samplers, vs_block);
    const std::vector<ContainerUniform> fs_uniforms =
        container_uniforms(fs, backend, offsets.pixel, samplers, fs_block);
    if (backend == MaterialBackend::Vulkan)
    {
        vs_out = container(true, varying_hash, vs_uniforms, vs_spirv.data(), vs_spirv.size() * 4, attributes, vs_block);
        fs_out = container(false, varying_hash, fs_uniforms, fs_spirv.data(), fs_spirv.size() * 4, {}, fs_block);
    }
    else
    {
        vs_out = container(true, varying_hash, vs_uniforms, vs_text.data(), vs_text.size(), attributes, 0);
        fs_out = container(false, varying_hash, fs_uniforms, fs_text.data(), fs_text.size(), {}, 0);
    }
    return std::nullopt;
}
} // namespace

namespace
{
// A texture or parameter name becomes a GLSL identifier and a bgfx uniform name (one length byte): the game's longest
// is 23 characters.
constexpr size_t kMaxNameLength = 64;

bool is_name(std::string_view name)
{
    return !name.empty() && name.size() <= kMaxNameLength && !std::isdigit(static_cast<unsigned char>(name[0])) &&
           std::all_of(name.begin(), name.end(), is_identifier_char);
}
} // namespace

std::string MaterialRefusal(const Effekseer::MaterialFile &file)
{
    // A driver may refuse an extension glslang accepts (none of the game's materials asks for one).
    if (std::strstr(file.GetGenericCode(), "#extension"))
        return "its code asks for a GLSL extension";
    if (std::strlen(file.GetGenericCode()) > kMaxGenericCode)
        return "its code is longer than " + std::to_string(kMaxGenericCode) + " bytes";
    for (int32_t i = 0; i < file.GetTextureCount(); ++i)
        if (!is_name(file.GetTextureName(i)))
            return "a texture name is not an identifier of at most " + std::to_string(kMaxNameLength) + " characters";
    for (int32_t i = 0; i < file.GetUniformCount(); ++i)
        if (!is_name(file.GetUniformName(i)))
            return "a parameter name is not an identifier of at most " + std::to_string(kMaxNameLength) + " characters";
    if (file.GetShadingModel() != Effekseer::ShadingModelType::Unlit)
        return "its shading model is lit";
    if (file.GetHasRefraction())
        return "it refracts (no copy of the scene behind it)";
    if (file.GetCustomData1Count() > 0 || file.GetCustomData2Count() > 0)
        return "it reads custom data";
    if (!file.Gradients.empty())
        return "it has gradient parameters";
    if (file.GetTextureCount() > Effekseer::UserTextureSlotMax)
        return "it has more than " + std::to_string(Effekseer::UserTextureSlotMax) + " textures";
    if (file.GetUniformCount() > Effekseer::UserUniformSlotMax)
        return "it has more than " + std::to_string(Effekseer::UserUniformSlotMax) + " parameters";
    // Effekseer's renderers give texture i of the effect to the sampler of index i: the indices must be 0..n-1.
    std::vector<bool> seen(size_t(file.GetTextureCount()), false);
    for (int32_t i = 0; i < file.GetTextureCount(); ++i)
    {
        const int32_t index = file.GetTextureIndex(i);
        if (index < 0 || index >= file.GetTextureCount() || seen[size_t(index)])
            return "its texture indices are not 0.." + std::to_string(file.GetTextureCount() - 1);
        seen[size_t(index)] = true;
    }
    return {};
}

uint64_t MaterialCompilerInputs()
{
    static const uint64_t hash = [] {
        const std::string inputs = std::string(kSceneOut) + kPins + std::to_string(BGFX_API_VERSION);
        return texture::hash64(inputs.data(), inputs.size(), 0);
    }();
    return hash;
}

MaterialUniforms MaterialUniformOffsets(const Effekseer::MaterialFile &file, bool model)
{
    const EffekseerRenderer::MaterialShaderParameterGenerator g(file, model, 0,
                                                                model ? EffekseerRendererBGFX::kModelInstances : 1);
    MaterialUniforms u;
    if (model)
        u.vertex = {{"ProjectionMatrix", g.VertexProjectionMatrixOffset},
                    {"ModelMatrix", g.VertexModelMatrixOffset},
                    {"UVOffset", g.VertexModelUVOffset},
                    {"ModelColor", g.VertexModelColorOffset},
                    {"ModelParticleTime", g.VertexModelParticleTimeOffset}};
    else
        u.vertex = {{"uMatCamera", g.VertexCameraMatrixOffset}, {"uMatProjection", g.VertexProjectionMatrixOffset}};
    u.vertex.insert(u.vertex.end(), {{"mUVInversed", g.VertexInversedFlagOffset},
                                     {"predefined_uniform", g.VertexPredefinedOffset},
                                     {"cameraPosition", g.VertexCameraPositionOffset}});
    u.pixel = {{"mUVInversedBack", g.PixelInversedFlagOffset},
               {"predefined_uniform", g.PixelPredefinedOffset},
               {"cameraPosition", g.PixelCameraPositionOffset},
               {"reconstructionParam1", g.PixelReconstructionParam1Offset},
               {"reconstructionParam2", g.PixelReconstructionParam2Offset},
               {"lightDirection", g.PixelLightDirectionOffset},
               {"lightColor", g.PixelLightColorOffset},
               {"lightAmbientColor", g.PixelLightAmbientColorOffset}};
    for (int32_t i = 0; i < file.GetUniformCount(); ++i)
    {
        u.vertex.emplace_back(file.GetUniformName(i), g.VertexUserUniformOffset + 16 * i);
        u.pixel.emplace_back(file.GetUniformName(i), g.PixelUserUniformOffset + 16 * i);
    }
    u.vertex_size = g.VertexShaderUniformBufferSize;
    u.pixel_size = g.PixelShaderUniformBufferSize;
    return u;
}

std::vector<std::pair<std::string, int>> MaterialSamplers(const Effekseer::MaterialFile &file)
{
    std::vector<std::pair<std::string, int>> samplers;
    for (int32_t i = 0; i < file.GetTextureCount(); ++i)
        samplers.emplace_back(file.GetTextureName(i), file.GetTextureIndex(i));
    samplers.emplace_back("efk_background", file.GetTextureCount());
    samplers.emplace_back("efk_depth", file.GetTextureCount() + 1);
    return samplers;
}

MaterialCompileResult CompileMaterial(const Effekseer::MaterialFile &file, MaterialBackend backend)
{
    MaterialCompileResult result;
    if (std::string refusal = MaterialRefusal(file); !refusal.empty())
    {
        result.error = refusal;
        return result;
    }
    Effekseer::MaterialFile copy = file; // the generator takes it by a non-const pointer
    MaterialShaders shaders;
    for (int model = 0; model < 2; ++model)
        if (std::optional<std::string> error =
                compile_program(copy, model == 1, backend, shaders.vertex[model], shaders.fragment[model]))
        {
            result.error = (model ? "model program: " : "sprite program: ") + *error;
            return result;
        }
    result.shaders = std::move(shaders);
    return result;
}

std::vector<uint8_t> SerializeMaterialShaders(const MaterialShaders &shaders)
{
    std::vector<uint8_t> out;
    for (int i = 0; i < 2; ++i)
        for (const std::vector<uint8_t> *c : {&shaders.vertex[i], &shaders.fragment[i]})
        {
            put(out, uint32_t(c->size()));
            put(out, c->data(), c->size());
        }
    return out;
}

std::optional<MaterialShaders> DeserializeMaterialShaders(std::span<const uint8_t> bytes)
{
    MaterialShaders shaders;
    size_t at = 0;
    for (int i = 0; i < 2; ++i)
        for (std::vector<uint8_t> *c : {&shaders.vertex[i], &shaders.fragment[i]})
        {
            uint32_t size = 0;
            if (bytes.size() - at < sizeof(size))
                return std::nullopt;
            std::memcpy(&size, bytes.data() + at, sizeof(size));
            at += sizeof(size);
            if (size == 0 || bytes.size() - at < size)
                return std::nullopt;
            c->assign(bytes.begin() + std::ptrdiff_t(at), bytes.begin() + std::ptrdiff_t(at + size));
            at += size;
        }
    if (at != bytes.size())
        return std::nullopt;
    return shaders;
}
} // namespace storm::render::effekseer
