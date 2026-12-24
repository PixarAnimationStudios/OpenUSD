//
// Copyright 2020 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/hdSt/materialXShaderGen.h"
#include "pxr/imaging/hdSt/materialXFilter.h"
#include "pxr/imaging/hdSt/udimTextureObject.h"
#include "pxr/imaging/hdMtlx/combinedMtlxVersion.h"
#include "pxr/base/tf/stringUtils.h"

#include <MaterialXCore/Value.h>
#include <MaterialXGenShader/Shader.h>
#include <MaterialXGenShader/ShaderGenerator.h>
#include <MaterialXGenShader/Syntax.h>
#include <MaterialXGenGlsl/Nodes/SurfaceNodeGlsl.h>

#ifdef PXR_METAL_SUPPORT_ENABLED
#include <MaterialXGenMsl/Nodes/SurfaceNodeMsl.h>
#include <MaterialXGenMsl/MslResourceBindingContext.h>
#endif  // PXR_METAL_SUPPORT_ENABLED

namespace mx = MaterialX;

PXR_NAMESPACE_OPEN_SCOPE


static const std::string MxHdWorldSpaceVectors = 
R"(
    // Calculate the worldspace position and normal vectors
    vec3 positionWorld = vec3(HdGet_worldToViewInverseMatrix() * Peye);
    vec3 normalWorld = vec3(HdGet_worldToViewInverseMatrix() * vec4(Neye, 0.0));

    // Calculate the worldspace tangent vector 
#ifdef HD_HAS_%s
    mat3 TBN = ComputeTBNMatrix(positionWorld, normalWorld, HdGet_%s());
    vec3 tangentWorld = TBN[0];
    vec3 bitangentWorld = TBN[1];
#else 
    vec3 bitangentWorld = vec3(0, 1, 0);
    vec3 tangentWorld = cross(normalWorld, bitangentWorld);
    if (length(tangentWorld) < M_FLOAT_EPS) {
        bitangentWorld = vec3(1, 0, 0);
        tangentWorld = cross(normalWorld, bitangentWorld);
    }
#endif

)";

static const std::string MxHdLightString = 
R"(#if NUM_LIGHTS > 0
    for (int i = 0; i < GetLightCount(); ++i) {
        LightSource light = GetLightSource(i);
        float intensityAdj = 1.0;

        // Save the indirect light transformation
        if (light.isIndirectLight) {
            hdTransformationMatrix = light.worldToLightTransform;
            // Note: in Storm, diffuse = lightColor * intensity;
            u_envLightIntensity = max( max(light.diffuse.r, light.diffuse.g), 
                                   light.diffuse.b);
        }
        // Save the direct light data
        else {
            // Light Type and Position/Direction
            // Distant lights have Hydra attenuation = vec3(0.0, 0.0, 0.0)
            if (light.attenuation.x == 0.0 && light.attenuation.y == 0.0 && 
                light.attenuation.z == 0.0) {
                $lightData[u_numActiveLightSources].type = 2; // directional

                // Direction (Hydra position in ViewSpace)
                $lightData[u_numActiveLightSources].direction = 
                    (HdGet_worldToViewInverseMatrix() * -light.position).xyz;
            }
            // Spot lights should have an authored spot cutoff < 180 
            else if (light.spotCutoffAndFalloff.x < 180.0) {
                // We pre-apply the spot light attenuation and treat this as 
                // a point light.
                $lightData[u_numActiveLightSources].type = 1; // point

                // Position (Hydra position in ViewSpace)
                $lightData[u_numActiveLightSources].position = 
                    (HdGet_worldToViewInverseMatrix() * light.position).xyz;

                // The only difference between spot and point lights is the 
                // attenuation calculation. They differ a lot between 
                // MaterialX and USD. This is the USD calculation that we 
                // pre-apply to the intensity instead of using MaterialX's 
                // spot light calculation. 
                vec3 l = (light.position.w == 0.0)
                            ? normalize(light.position.xyz)
                            : normalize(light.position - Peye).xyz;
                intensityAdj = lightSpotAttenuation(l, i);
                intensityAdj *= lightDistanceAttenuation(Peye, i);
            }
            // Treat all other lights as Point lights
            else {
                $lightData[u_numActiveLightSources].type = 1; // point

                // Position (Hydra position in ViewSpace)
                $lightData[u_numActiveLightSources].position = 
                    (HdGet_worldToViewInverseMatrix() * light.position).xyz;
                
                // Pre-apply Attenuation to the intensity instead of using 
                // MaterialX's attenuation calculation. 
                intensityAdj = lightDistanceAttenuation(Peye, i);
            }

            // Color and Intensity 
            // Note: in Storm, diffuse = lightColor * intensity;
            float intensity = max( max(light.diffuse.r, light.diffuse.g), 
                                   light.diffuse.b);
            vec3 lightColor = (intensity == 0.0) 
                ? light.diffuse.rgb : light.diffuse.rgb/intensity;
            $lightData[u_numActiveLightSources].color = lightColor;
            $lightData[u_numActiveLightSources].intensity = intensity * intensityAdj;

            // Attenuation 
            // We use MaterialX's constant attenuation (decay_rate of 0.0) 
            // because we are pre-applying the USD calculation for light 
            // distance Attenuation when applicable.
            $lightData[u_numActiveLightSources].decay_rate = 0.0;

            // ShadowOcclusion value
            #if USE_SHADOWS
                u_lightData[u_numActiveLightSources].shadowOcclusion = 
                    light.hasShadow ? shadowing(i, Peye) : 1.0;
            #else 
                u_lightData[u_numActiveLightSources].shadowOcclusion = 1.0;
            #endif

            u_numActiveLightSources++;
        }
    }
#endif
)";

static const std::string MxHdDomeLightTextureMappingsGlsl = 
R"(#ifdef HD_HAS_domeLightIrradiance
#define u_envRadiance HdGetSampler_domeLightPrefilter()
#define u_envIrradiance HdGetSampler_domeLightIrradiance()
#else
#define u_envRadiance HdGetSampler_domeLightFallback()
#define u_envIrradiance HdGetSampler_domeLightFallback()
#endif
)";

static const std::string MxHdLatLongLookupCubemapGlsl = 
R"(vec3 mx_latlong_map_lookup(vec3 dir, mat4 transform, float lod, samplerCube envSampler)
{
    vec3 envDir = normalize((transform * vec4(dir,0.0)).xyz);
    return textureLod(envSampler, envDir, lod).rgb;
}
)";

static const std::string MxHdUdimToImageGlsl = 
R"(// Image Nodes
vec2 mx_transform_uv(vec2 uv, vec2 uv_scale, vec2 uv_offset);

void mx_image_float(sampler2DArray tex_array, int layer, float defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out float result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv)).r;
}
void mx_image_color3(sampler2DArray tex_array, int layer, vec3 defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out vec3 result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv)).rgb;
}
void mx_image_color4(sampler2DArray tex_array, int layer, vec4 defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out vec4 result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv));
}
void mx_image_vector2(sampler2DArray tex_array, int layer, vec2 defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out vec2 result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv)).rg;
}
void mx_image_vector3(sampler2DArray tex_array, int layer, vec3 defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out vec3 result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv)).rgb;
}
void mx_image_vector4(sampler2DArray tex_array, int layer, vec4 defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out vec4 result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv));
}

// TiledImage Nodes
void NG_tiledimage_float(sampler2DArray file, float default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out float out1)
{
    vec2 N_mult_float_out = texcoord * uvtiling;
    vec2 N_sub_float_out = N_mult_float_out - uvoffset;
    vec2 N_divtilesize_float_out = N_sub_float_out / realworldimagesize;
    vec2 N_multtilesize_float_out = N_divtilesize_float_out * realworldtilesize;
    float N_img_float_out = 0.0;
    mx_image_float(file, 0, default1, N_multtilesize_float_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_float_out);
    out1 = N_img_float_out;
}

void NG_tiledimage_color3(sampler2DArray file, vec3 default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out vec3 out1)
{
    vec2 N_mult_color3_out = texcoord * uvtiling;
    vec2 N_sub_color3_out = N_mult_color3_out - uvoffset;
    vec2 N_divtilesize_color3_out = N_sub_color3_out / realworldimagesize;
    vec2 N_multtilesize_color3_out = N_divtilesize_color3_out * realworldtilesize;
    vec3 N_img_color3_out = vec3(0.0);
    mx_image_color3(file, 0, default1, N_multtilesize_color3_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_color3_out);
    out1 = N_img_color3_out;
}
void NG_tiledimage_color4(sampler2DArray file, vec4 default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out vec4 out1)
{
    vec2 N_mult_color4_out = texcoord * uvtiling;
    vec2 N_sub_color4_out = N_mult_color4_out - uvoffset;
    vec2 N_divtilesize_color4_out = N_sub_color4_out / realworldimagesize;
    vec2 N_multtilesize_color4_out = N_divtilesize_color4_out * realworldtilesize;
    vec4 N_img_color4_out = vec4(0.0);
    mx_image_color4(file, 0, default1, N_multtilesize_color4_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_color4_out);
    out1 = N_img_color4_out;
}
void NG_tiledimage_vector2(sampler2DArray file, vec2 default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out vec2 out1)
{
    vec2 N_mult_vector2_out = texcoord * uvtiling;
    vec2 N_sub_vector2_out = N_mult_vector2_out - uvoffset;
    vec2 N_divtilesize_vector2_out = N_sub_vector2_out / realworldimagesize;
    vec2 N_multtilesize_vector2_out = N_divtilesize_vector2_out * realworldtilesize;
    vec2 N_img_vector2_out = vec2(0.0);
    mx_image_vector2(file, 0, default1, N_multtilesize_vector2_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_vector2_out);
    out1 = N_img_vector2_out;
}
void NG_tiledimage_vector3(sampler2DArray file, vec3 default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out vec3 out1)
{
    vec2 N_mult_vector3_out = texcoord * uvtiling;
    vec2 N_sub_vector3_out = N_mult_vector3_out - uvoffset;
    vec2 N_divtilesize_vector3_out = N_sub_vector3_out / realworldimagesize;
    vec2 N_multtilesize_vector3_out = N_divtilesize_vector3_out * realworldtilesize;
    vec3 N_img_vector3_out = vec3(0.0);
    mx_image_vector3(file, 0, default1, N_multtilesize_vector3_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_vector3_out);
    out1 = N_img_vector3_out;
}
void NG_tiledimage_vector4(sampler2DArray file, vec4 default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out vec4 out1)
{
    vec2 N_mult_vector4_out = texcoord * uvtiling;
    vec2 N_sub_vector4_out = N_mult_vector4_out - uvoffset;
    vec2 N_divtilesize_vector4_out = N_sub_vector4_out / realworldimagesize;
    vec2 N_multtilesize_vector4_out = N_divtilesize_vector4_out * realworldtilesize;
    vec4 N_img_vector4_out = vec4(0.0);
    mx_image_vector4(file, 0, default1, N_multtilesize_vector4_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_vector4_out);
    out1 = N_img_vector4_out;
}

// UsdUVTexture Node
void IMP_UsdUVTexture_22(sampler2DArray file, vec2 st, int wrapS, int wrapT, vec4 fallback, vec4 scale, vec4 bias, out float r, out float g, out float b, out float a, out vec3 rgb, out vec4 rgba)
{
    vec4 image_reader_out = vec4(0.0);
    mx_image_color4(file, 0, fallback, st, wrapS, wrapT, 1, 0, 0, 0, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), image_reader_out);
    vec4 image_scale_out = image_reader_out * scale;
    vec4 image_bias_out = image_scale_out + bias;
    r = image_bias_out[0];
    g = image_bias_out[1];
    b = image_bias_out[2];
    a = image_bias_out[3];
    rgb = vec3(r,g,b);
}
)";

static bool 
_IsHardcodedPublicUniform(const mx::TypeDesc& varType)
{
    // Most major types of public uniforms are set through 
    // HdSt_MaterialParamVector in HdStMaterialXFilter's
    // _AddMaterialXParams function, the rest are hardcoded 
    // in the shader
    if (varType.getBaseType() != mx::TypeDesc::BASETYPE_FLOAT &&
        varType.getBaseType() != mx::TypeDesc::BASETYPE_INTEGER &&
        varType.getBaseType() != mx::TypeDesc::BASETYPE_BOOLEAN) {
        return true;
    }
    if (varType.getSize() < 1 || varType.getSize() > 4) {
        return true;
    }

    return false;
}

static std::string
_GetSamplerName(std::string const& textureName)
{
    // Make sure we don't have double '_' in the HdGet call.
    std::string samplerName = textureName;
    if (TfStringStartsWith(samplerName, "_")) {
        samplerName.erase(0,1);
    }
    return samplerName;
}

template<typename Base>
HdStMaterialXShaderGen<Base>::HdStMaterialXShaderGen(
    HdSt_MxShaderGenInfo const& mxHdInfo)
#if MTLX_COMBINED_VERSION <= 13902
    : Base(),
#else
    : Base(mx::TypeSystem::create()),
#endif
      _mxHdTextureNames(mxHdInfo.textureNames),
      _mxHdPrimvarMap(mxHdInfo.primvarMap),
      _mxHdPrimvarDefaultValueMap(mxHdInfo.primvarDefaultValueMap),
      _materialTag(mxHdInfo.materialTag),
      _bindlessTexturesEnabled(mxHdInfo.bindlessTexturesEnabled),
      _emittingSurfaceNode(false)
{
    _defaultTexcoordName =
        (mxHdInfo.defaultTexcoordName == mx::EMPTY_STRING)
            ? "st" : mxHdInfo.defaultTexcoordName;
}

// Map a MaterialX type name to a type name understood by HioGlslfxConfig.
// The glslfx config parser only recognizes a fixed set of type names
// (float/int/vec2/vec3/vec4). Returns an empty string for unsupported types.
static std::string
_GetGlslfxPrimvarTypeName(std::string const& mxTypeName)
{
    static const std::unordered_map<std::string, std::string> typeMap = {
        { "float",    "float" },
        { "integer",  "int" },
        { "boolean",  "int" },
        { "vector2",  "vec2" },
        { "vector3",  "vec3" },
        { "color3",   "vec3" },
        { "vector4",  "vec4" },
        { "color4",   "vec4" },
    };
    const auto it = typeMap.find(mxTypeName);
    return it != typeMap.end() ? it->second : std::string();
}

template<typename Base>
void
HdStMaterialXShaderGen<Base>::_EmitGlslfxHeader(
    mx::GenContext& mxContext,
    mx::ShaderStage& mxStage) const
{
    // Glslfx version and configuration
    emitLine("-- glslfx version 0.1", mxStage, false);
    Base::emitLineBreak(mxStage);
    Base::emitComment("File Generated with HdStMaterialXShaderGen.", mxStage);
    Base::emitLineBreak(mxStage);
    Base::emitString("#import $TOOLS/hdSt/shaders/surfaceHelpers.glslfx\n", mxStage);
    Base::emitLineBreak(mxStage);
    Base::emitString(
        R"(-- configuration)" "\n"
        R"({)" "\n", mxStage);

    // insert materialTag metadata
    {
        Base::emitString(R"(    "metadata": {)" "\n", mxStage);
        std::string line = "";
        line += "        \"materialTag\": \"" + _materialTag + "\"\n";
        Base::emitString(line, mxStage);
        Base::emitString(R"(    }, )""\n", mxStage);
    }

    // insert primvar information if needed
    if (!_mxHdPrimvarMap.empty()) {
        Base::emitString(R"(    "attributes": {)" "\n", mxStage);
        std::string line = ""; unsigned int i = 0;
        for (auto const& [primvarName, primvarType] : _mxHdPrimvarMap) {
            const std::string type = _GetGlslfxPrimvarTypeName(primvarType);
            if (type.empty() ) {
                TF_WARN("MaterialX geomprop '%s' has unknown type '%s'",
                        primvarName.c_str(), primvarType.c_str());
            }

            line += "        \"" + primvarName + "\": {\n";
            line += "            \"type\": \"" + type + "\"\n";
            line += "        }";
            line += (i < _mxHdPrimvarMap.size() - 1) ? ",\n" : "\n";
            i++;
        }
        Base::emitString(line, mxStage);
        Base::emitString(R"(    }, )""\n", mxStage);
    }
    // insert texture information if needed
    if (!_mxHdTextureNames.empty()) {
        Base::emitString(R"(    "textures": {)" "\n", mxStage);
        std::string line = ""; unsigned int i = 0;
        for (auto const& [textureName, textureFilePath] : _mxHdTextureNames) {
            line += "        \"" + textureName + "\": {\n        }";
            line += (i < _mxHdTextureNames.size() - 1) ? ",\n" : "\n";
            i++;
        }
        Base::emitString(line, mxStage);
        Base::emitString(R"(    }, )""\n", mxStage);
    }
    Base::emitString(
        R"(    "techniques": {)" "\n"
        R"(        "default": {)" "\n"
        R"(            "surfaceShader": { )""\n"
        R"(                "source": [ "SurfaceHelpers.TangentSpace",)""\n"
        R"(                            "MaterialX.Surface" ])""\n"
        R"(            })""\n"
        R"(        })""\n"
        R"(    })""\n"
        R"(})" "\n\n", mxStage);
    emitLine("-- glsl MaterialX.Surface", mxStage, false);
    Base::emitLineBreak(mxStage);
    Base::emitLineBreak(mxStage);
}

// Similar to GlslShaderGenerator::emitPixelStage() with alterations and 
// additions to match Pxr's codeGen
template<typename Base>
void 
HdStMaterialXShaderGen<Base>::_EmitMxSurfaceShader(
    const mx::ShaderGraph& mxGraph,
    mx::GenContext& mxContext,
    mx::ShaderStage& mxStage) const
{
    // Add surfaceShader function
    Base::setFunctionName("surfaceShader", mxStage);
    emitLine("vec4 surfaceShader("
                "vec4 Peye, vec3 Neye, "
                "vec4 color, vec4 patchCoord)", mxStage, false);
    Base::emitScopeBegin(mxStage);

    Base::emitComment("Initialize MaterialX Variables", mxStage);
    emitLine("mxInit(Peye, Neye)", mxStage);

    const mx::ShaderGraphOutputSocket* outputSocket = mxGraph.getOutputSocket();
    if (mxGraph.hasClassification(mx::ShaderNode::Classification::CLOSURE) &&
        !mxGraph.hasClassification(mx::ShaderNode::Classification::SHADER)) {
        // Handle the case where the mxGraph is a direct closure.
        // We don't support rendering closures without attaching 
        // to a surface shader, so just output black.
        emitLine(outputSocket->getVariable() + " = vec4(0.0, 0.0, 0.0, 1.0)",
                 mxStage);
    }
    else if (mxContext.getOptions().hwWriteDepthMoments) {
        emitLine(outputSocket->getVariable() + 
                " = vec4(mx_compute_depth_moments(), 0.0, 1.0)", mxStage);
    }
    else if (mxContext.getOptions().hwWriteAlbedoTable) {
        emitLine(outputSocket->getVariable() + 
                " = vec4(mx_ggx_directional_albedo_generate_table(), 0.0, 1.0)",
                mxStage);
    }
    else {
        // Surface shaders need special handling.
        if (mxGraph.hasClassification(mx::ShaderNode::Classification::SHADER | 
                                      mx::ShaderNode::Classification::SURFACE)){
            // Emit all texturing nodes. These are inputs to any
            // closure/shader nodes and need to be emitted first.
            Base::emitFunctionCalls(mxGraph, mxContext, mxStage,
                mx::ShaderNode::Classification::TEXTURE);
            // Emit function calls for "root" closure/shader nodes.
            // These will internally emit function calls for any dependent 
            // closure nodes upstream.
            for (mx::ShaderGraphOutputSocket *socket : 
                    mxGraph.getOutputSockets()) {
                if (socket->getConnection()) {
                    const mx::ShaderNode* upstream =
                        socket->getConnection()->getNode();
                    if (upstream->getParent() == &mxGraph &&
                        (upstream->hasClassification(
                            mx::ShaderNode::Classification::CLOSURE) ||
                         upstream->hasClassification(
                            mx::ShaderNode::Classification::SHADER))) {
                        Base::emitFunctionCall(*upstream, mxContext, mxStage);
                    }
                }
            }
        }
        else {
            // No surface shader graph so just generate all
            // function calls in order.
            Base::emitFunctionCalls(mxGraph, mxContext, mxStage);
        }

        // Emit final output
        std::string finalOutputReturn = "vec4 mxOut = " ;
        const mx::ShaderOutput* outputConnection = outputSocket->getConnection();
        if (outputConnection) {

            std::string finalOutput = outputConnection->getVariable();
#if MTLX_COMBINED_VERSION < 13900
            // channels feature removed in MaterialX 1.39
            const std::string& channels = outputSocket->getChannels();
            if (!channels.empty()) {
                finalOutput = Base::_syntax->getSwizzledVariable(
                    finalOutput, outputConnection->getType(),
                    channels, outputSocket->getType());
            }
#endif
            if (mxGraph.hasClassification(
                    mx::ShaderNode::Classification::SURFACE)) {
                if (mxContext.getOptions().hwTransparency) {
                    emitLine("float outAlpha = clamp(1.0 - dot(" + finalOutput 
                            + ".transparency, vec3(0.3333)), 0.0, 1.0)", mxStage);
                    emitLine(finalOutputReturn + "vec4(" 
                            + finalOutput + ".color, outAlpha)", mxStage);
                    emitLine("if (outAlpha < " + mx::HW::T_ALPHA_THRESHOLD + ")",
                             mxStage, false);
                    Base::emitScopeBegin(mxStage);
                    emitLine("discard", mxStage);
                    Base::emitScopeEnd(mxStage);
                }
                else {
                    emitLine(finalOutputReturn + 
                             "vec4(" + finalOutput + ".color, 1.0)", mxStage);
                }
            }
            else {
                if (!HdStMaterialXHelpers::GetMxTypeDesc(
                        outputSocket).isFloat4()) {
                    Base::toVec4(outputSocket->getType(), finalOutput);
                }
                emitLine(finalOutputReturn + 
                         "vec4(" + finalOutput + ".color, 1.0)", mxStage);
            }
        }
        else {
            const std::string outputValue = outputSocket->getValue() 
                ? Base::_syntax->getValue(
                    outputSocket->getType(), *outputSocket->getValue()) 
                : Base::_syntax->getDefaultValue(outputSocket->getType());
            if (!HdStMaterialXHelpers::GetMxTypeDesc(outputSocket).isFloat4()) {
                std::string finalOutput = outputSocket->getVariable() + "_tmp";
                emitLine(Base::_syntax->getTypeName(outputSocket->getType()) 
                        + " " + finalOutput + " = " + outputValue, mxStage);
                Base::toVec4(outputSocket->getType(), finalOutput);
                emitLine(finalOutputReturn + finalOutput, mxStage);
            }
            else {
                emitLine(finalOutputReturn + outputValue, mxStage);
            }
        }

        // Emit color overrides (mainly for selection highlighting)
        emitLine("mxOut = ApplyColorOverrides(mxOut)", mxStage);
    }
    emitLine("return mxOut", mxStage);

    // End surfaceShader function
    Base::emitScopeEnd(mxStage);
    Base::emitLineBreak(mxStage);
}

static std::string
_GetTexcoordName(
    mx::VariableBlock const& vertexDataBlock,
    std::string const& defaultTexcoordName)
{
    // Texcoords could come from either a texcoord or a geomprop value node.
    // We prioritize using the texcoord name over the geomprop. 

    // Cycle through the vertexDataBlock to find the texcoord name.
    std::string texcoordName = defaultTexcoordName;
    for (size_t i = 0; i < vertexDataBlock.size(); ++i) {
        const mx::ShaderPort* variable = vertexDataBlock[i];
        const std::string mxVariableName = variable->getVariable();

        // If we have a texcoord node, use the default texcoord name.
        if (mxVariableName.compare(
                0, mx::HW::T_TEXCOORD.size(), mx::HW::T_TEXCOORD) == 0) {
            return defaultTexcoordName;
        }
        // Use the geomprop name if this is a vec2 geomprop value node 
        if (mxVariableName.compare(
                0, mx::HW::T_IN_GEOMPROP.size(), mx::HW::T_IN_GEOMPROP) == 0 &&
            variable->getType() == mx::Type::VECTOR2) {
            texcoordName = mxVariableName.substr(mx::HW::T_IN_GEOMPROP.size()+1);
        }
    }
    return texcoordName;
}

template<typename Base>
void 
HdStMaterialXShaderGen<Base>::_EmitMxInitFunction(
    mx::VariableBlock const& vertexData,
    mx::ShaderStage& mxStage) const
{
    Base::setFunctionName("mxInit", mxStage);
    emitLine("void mxInit(vec4 Peye, vec3 Neye)", mxStage, false);
    Base::emitScopeBegin(mxStage);

    Base::emitComment("Convert HdData to MxData", mxStage);

    // Initialize the position of the view in worldspace
    if (mxStage.getUniformBlock(mx::HW::PRIVATE_UNIFORMS).find(mx::HW::T_VIEW_POSITION)) {
        emitLine("u_viewPosition = vec3(HdGet_worldToViewInverseMatrix()"
            " * vec4(0.0, 0.0, 0.0, 1.0))", mxStage);
    }
    
    // Calculate the worldspace position, normal and tangent vectors
    const std::string texcoordName =
        _GetTexcoordName(vertexData, _defaultTexcoordName);
    Base::emitString(
        TfStringPrintf(MxHdWorldSpaceVectors.c_str(), 
            texcoordName.c_str(), texcoordName.c_str()), 
        mxStage);

    // Add the vd declaration that translates HdVertexData -> MxVertexData
    if (!vertexData.empty()) {
        std::string mxVertexDataName = "mx" + vertexData.getName();
        _EmitMxVertexDataDeclarations(vertexData, mxVertexDataName,
            vertexData.getInstance(),
            mx::Syntax::COMMA, mxStage);
        Base::emitLineBreak(mxStage);
    }

    // Initialize MaterialX parameters with HdGet_ equivalents
    Base::emitComment("Initialize Material Parameters", mxStage);
    const mx::VariableBlock& paramsBlock =
        mxStage.getUniformBlock(mx::HW::PUBLIC_UNIFORMS);
    for (size_t i = 0; i < paramsBlock.size(); ++i) {
        const mx::ShaderPort* variable = paramsBlock[i];
        const mx::TypeDesc variableType =
            HdStMaterialXHelpers::GetMxTypeDesc(variable);
        if (!_IsHardcodedPublicUniform(variableType)) {
            // Make sure we don't have double '_' in the HdGet call.
            std::string variableName = variable->getVariable();
            if (TfStringStartsWith(variableName, "_")) {
                variableName.erase(0,1);
            }
            emitLine(variable->getVariable() + " = HdGet_" +
                variableName + "()", mxStage);
        }
    }
    Base::emitLineBreak(mxStage);

    // Initialize the Indirect Light Textures
    // Note: the dome light samplers, and other textures are always mapped in
    // HdStMaterialXShaderGen*::_EmitMxFunctions.
    Base::emitComment("Initialize Indirect Light Texture values", mxStage);
    emitLine("u_envRadianceMips = textureQueryLevels(u_envRadiance)", mxStage);
    Base::emitLineBreak(mxStage);

    // Gather Direct light data from Hydra and assign the Hydra transformation 
    // matrix to the environment map matrix (u_envMatrix) to account for the
    // domeLight's transform. 
    // Note: We are ignoring default MaterialX initialization of u_envMatrix as
    // a 180 rotation about the Y-axis (Y-up).
    emitLine("mat4 hdTransformationMatrix = mat4(1.0)", mxStage);
    Base::emitString(MxHdLightString, mxStage);
    emitLine("u_envMatrix = hdTransformationMatrix", mxStage);

    Base::emitScopeEnd(mxStage);
    Base::emitLineBreak(mxStage);
}

// Generates the Mx VertexData that is needed for the Mx Shader
template<typename Base>
void 
HdStMaterialXShaderGen<Base>::_EmitMxVertexDataDeclarations(
    mx::VariableBlock const& block, 
    std::string const& mxVertexDataName, 
    std::string const& mxVertexDataVariable,
    std::string const& separator,
    mx::ShaderStage& mxStage) const
{
    // vd = mxVertexData
    std::string line = mxVertexDataVariable + " = " + mxVertexDataName;

    const std::string &targetShadingLanguage = Base::getTarget();

    // add beginning ( or {
    if (targetShadingLanguage == mx::GlslShaderGenerator::TARGET) {
        line += "(";
    }
#ifdef PXR_METAL_SUPPORT_ENABLED
    else if (targetShadingLanguage == mx::MslShaderGenerator::TARGET) {
        line += "{";
    }
#endif  // PXR_METAL_SUPPORT_ENABLED
    else {
        TF_CODING_ERROR("MaterialX Shader Generator doesn't support %s",
                        targetShadingLanguage.c_str());
    }

    for (size_t i = 0; i < block.size(); ++i) {
        auto const& lineSeparator =
            (i == block.size() - 1) ? mx::EMPTY_STRING : separator;
        line += _EmitMxVertexDataLine(block[i], lineSeparator);
    }

    // add ending ) or }
    if (targetShadingLanguage == mx::GlslShaderGenerator::TARGET) {
        line += ")";
    }
#ifdef PXR_METAL_SUPPORT_ENABLED
    else if (targetShadingLanguage == mx::MslShaderGenerator::TARGET) {
        line += "}";
    }
#endif  // PXR_METAL_SUPPORT_ENABLED

    emitLine(line, mxStage);
}

template<typename Base>
std::string
HdStMaterialXShaderGen<Base>::_EmitMxVertexDataLine(
    const mx::ShaderPort* variable,
    std::string const& separator) const
{
    // Connect the mxVertexData variable with the appropriate pxr variable
    // making sure to convert the Hd data (viewSpace) to Mx data (worldSpace)
    std::string hdVariableDef;
    const std::string mxVariableName = variable->getVariable();

    if (mxVariableName.compare(mx::HW::T_POSITION_WORLD) == 0 ||
        mxVariableName.compare(mx::HW::T_NORMAL_WORLD) == 0 ||
        mxVariableName.compare(mx::HW::T_TANGENT_WORLD) == 0 ||
        mxVariableName.compare(mx::HW::T_BITANGENT_WORLD) == 0) {

        // Calculated in MxHdWorldSpaceVectors
        hdVariableDef = mxVariableName.substr(1) + separator;
    }
    else if (mxVariableName.compare(mx::HW::T_POSITION_OBJECT) == 0) {

        hdVariableDef  = "HdGet_points()" + separator;
    }
    else if (mxVariableName.compare(mx::HW::T_NORMAL_OBJECT) == 0) {

        hdVariableDef  = "HdGet_normals()" + separator;
    }
    else if (mxVariableName.compare(0, mx::HW::T_TEXCOORD.size(), 
                                    mx::HW::T_TEXCOORD) == 0) {
        
        // Wrap initialization inside #ifdef in case the object does not have 
        // the st primvar
        hdVariableDef = TfStringPrintf("\n"
                "    #ifdef HD_HAS_%s\n"
                "        HdGet_%s()%s\n"
                "    #else\n"
                "        %s(0.0)%s\n"
                "    #endif\n        ", 
                _defaultTexcoordName.c_str(), _defaultTexcoordName.c_str(),
                separator.c_str(),
                Base::_syntax->getTypeName(variable->getType()).c_str(),
                separator.c_str());
    }
    else if (mxVariableName.compare(0, mx::HW::T_IN_GEOMPROP.size(), 
                                    mx::HW::T_IN_GEOMPROP) == 0) {
        // Wrap initialization inside #ifdef in case the object does not have 
        // the geomprop primvar
        // Note: variable name format: 'T_IN_GEOMPROP_geomPropName';
        const std::string geompropName = mxVariableName.substr(
                                            mx::HW::T_IN_GEOMPROP.size()+1);
        
        // Get the Default Value for the gromprop
        std::string defaultValueString = 
            Base::_syntax->getDefaultValue(variable->getType());
        mx::StringMap::const_iterator defaultValueIt = 
            _mxHdPrimvarDefaultValueMap.find(geompropName);
        if (defaultValueIt != _mxHdPrimvarDefaultValueMap.end()) {
            if (!defaultValueIt->second.empty()) {
                defaultValueString =
                    Base::_syntax->getTypeName(variable->getType())
                    + "(" + defaultValueIt->second + ")";
            }
        }
        hdVariableDef = TfStringPrintf("\n"
                "    #ifdef HD_HAS_%s\n"
                "        HdGet_%s()%s\n"
                "    #else\n"
                "        %s%s\n"
                "    #endif\n        ", 
                geompropName.c_str(), geompropName.c_str(),
                separator.c_str(),
                defaultValueString.c_str(),
                separator.c_str());
    }
    else {
        const std::string valueStr = variable->getValue() 
            ? Base::_syntax->getValue(
                variable->getType(), *variable->getValue(), true)
            : Base::_syntax->getDefaultValue(variable->getType(), true);
        hdVariableDef = valueStr.empty() 
            ? mx::EMPTY_STRING : valueStr + separator;
    }

    return hdVariableDef.empty() ? mx::EMPTY_STRING : hdVariableDef;
}

template<typename Base>
void
HdStMaterialXShaderGen<Base>::emitVariableDeclarations(
    mx::VariableBlock const& block,
    std::string const& qualifier,
    std::string const& separator,
    mx::GenContext& context,
    mx::ShaderStage& stage,
    bool assignValue) const
{
    // Mx variables that need to be initialized with Hd Values
    static const mx::StringSet MxHdVariables = {
        mx::HW::T_VIEW_POSITION, 
        mx::HW::T_ENV_RADIANCE_MIPS,
        mx::HW::T_ENV_RADIANCE_SAMPLES,
    };

    // Most public uniforms are set from outside the shader
    const bool isPublicUniform = block.getName() == mx::HW::PUBLIC_UNIFORMS;

    for (size_t i = 0; i < block.size(); ++i)
    {
        Base::emitLineBegin(stage);
        const mx::ShaderPort* variable = block[i];
        const mx::TypeDesc varType = HdStMaterialXHelpers::GetMxTypeDesc(variable);

        // The texture samplers are never declared as variables since MaterialX
        // always uses 2D textures, but we use cubemaps for dome light textures
        // and 2DArrays for UDIMS. These mappings are #defined to the 
        // appropriate HdGetSampler call instead in _EmitMxFunctions
        if (HdStMaterialXHelpers::MxTypeDescIsFilename(varType)) {
            continue;
        }

        // Only declare the variables that we need to initialize with Hd Data
        if ( (isPublicUniform && !_IsHardcodedPublicUniform(varType))
            || MxHdVariables.count(variable->getName()) ) {
            Base::emitVariableDeclaration(variable,
                mx::EMPTY_STRING, context, stage, false /* assignValue */);
        }
        // Otherwise assign the value from MaterialX
        else {
            Base::emitVariableDeclaration(
                variable, qualifier, context, stage, assignValue);
        }
        Base::emitString(separator, stage);
        Base::emitLineEnd(stage, false);
    }
}

template<typename Base>
void 
HdStMaterialXShaderGen<Base>::emitLine(
    const std::string& str, 
    mx::ShaderStage& stage, 
    bool semicolon) const
{
    Base::emitLine(str, stage, semicolon);

    // When emitting the Light loop code for the Surface node, the variable
    // 'occlusion' represents shadow occlusion. We don't use MaterialX's
    // shadow implementation (hwShadowMap is false). Instead, use our own 
    // per-light occlusion value calculated in mxInit() and stored in lightData.
    if (_emittingSurfaceNode &&
        TfStringEndsWith(str, "L = lightShader.direction")) {
        emitLine(
            "occlusion = u_lightData[activeLightIndex].shadowOcclusion", stage);
    }
}


template<typename Base>
void
HdStMaterialXShaderGen<Base>::_EmitConstantsUniformsAndTypeDefs(
    mx::GenContext& mxContext,
    mx::ShaderStage& mxStage,
    const std::string& constQualifier) const
{
    // Add global constants and type definitions
    emitLine("#if NUM_LIGHTS > 0", mxStage, false);
    emitLine("#define MAX_LIGHT_SOURCES NUM_LIGHTS", mxStage, false);
    emitLine("#else", mxStage, false);
    emitLine("#define MAX_LIGHT_SOURCES 1", mxStage, false);
    emitLine("#endif", mxStage, false);
    emitLine("#define DIRECTIONAL_ALBEDO_METHOD " +
            std::to_string(int(
                mxContext.getOptions().hwDirectionalAlbedoMethod)),
            mxStage, false);

#if MTLX_COMBINED_VERSION >= 13905
    // Define Airy Fresnel iterations
    emitLine("#define AIRY_FRESNEL_ITERATIONS " + 
        std::to_string(mxContext.getOptions().hwAiryFresnelIterations), 
        mxStage, false);
#endif

    Base::emitLineBreak(mxStage);

    // Add all constants and ensure that values are initialized
    const mx::VariableBlock& constants = mxStage.getConstantBlock();
    if (!constants.empty()) {
        emitVariableDeclarations(constants, constQualifier,
                                 mx::Syntax::SEMICOLON,
                                 mxContext, mxStage, true /* assignValue */);
        Base::emitLineBreak(mxStage);
    }

    // Add all uniforms
    for (mx::VariableBlockMap::const_reference it : mxStage.getUniformBlocks()){
        const mx::VariableBlock& uniforms = *it.second;

        // Skip light uniforms as they are handled separately
        if (!uniforms.empty() && uniforms.getName() != mx::HW::LIGHT_DATA) {
            Base::emitComment("Uniform block: " + uniforms.getName(), mxStage);
            emitVariableDeclarations(uniforms, mx::EMPTY_STRING,
                                     mx::Syntax::SEMICOLON, mxContext, 
                                     mxStage, true /* assignValue */);
            Base::emitLineBreak(mxStage);
        }
    }
}

template<typename Base>
void
HdStMaterialXShaderGen<Base>::_EmitDataStructsAndFunctionDefinitions(
    const mx::ShaderGraph& mxGraph,
    mx::GenContext& mxContext,
    mx::ShaderStage& mxStage,
    MaterialX::StringMap* tokenSubstitutions) const
{
    const bool lighting =
        mxGraph.hasClassification(mx::ShaderNode::Classification::SHADER |
                                  mx::ShaderNode::Classification::SURFACE)
        || mxGraph.hasClassification(mx::ShaderNode::Classification::BSDF);
    const bool shadowing =
        (lighting && mxContext.getOptions().hwShadowMap)
        || mxContext.getOptions().hwWriteDepthMoments;

    // Add light data block if needed
    if (lighting) {
        const mx::VariableBlock& lightData =
            mxStage.getUniformBlock(mx::HW::LIGHT_DATA);
        emitLine("struct " + lightData.getName(), mxStage, false);
        Base::emitScopeBegin(mxStage);
        emitVariableDeclarations(lightData, mx::EMPTY_STRING,
                                 mx::Syntax::SEMICOLON,
                                 mxContext, mxStage, false /* assignValue */);
        Base::emitScopeEnd(mxStage, true);
        Base::emitLineBreak(mxStage);
        emitLine(lightData.getName() + " "
                + lightData.getInstance() + "[MAX_LIGHT_SOURCES]", mxStage);
        Base::emitLineBreak(mxStage);
        Base::emitLineBreak(mxStage);
    }

    // Add vertex data struct and the mxInit function which initializes mx
    // values with the Hd equivalents
    const mx::VariableBlock& vertexData =
        mxStage.getInputBlock(mx::HW::VERTEX_DATA);
    if (!vertexData.empty()) {

        // add Mx VertexData
        Base::emitComment("MaterialX's VertexData", mxStage);
        std::string mxVertexDataName = "mx" + vertexData.getName();
        emitLine("struct " + mxVertexDataName, mxStage, false);
        Base::emitScopeBegin(mxStage);
        emitVariableDeclarations(vertexData, mx::EMPTY_STRING,
                                 mx::Syntax::SEMICOLON,
                                 mxContext, mxStage, false /* assignValue */);
        Base::emitScopeEnd(mxStage, false, false);
        Base::emitString(mx::Syntax::SEMICOLON, mxStage);
        Base::emitLineBreak(mxStage);

        // Add the vd declaration
        emitLine(mxVertexDataName + " " + vertexData.getInstance(), mxStage);
        Base::emitLineBreak(mxStage);
        Base::emitLineBreak(mxStage);
    }

    // add the mxInit function to convert Hd -> Mx data
    _EmitMxInitFunction(vertexData, mxStage);

    // Emit lighting and shadowing code
    if (lighting) {
        Base::emitSpecularEnvironment(mxContext, mxStage);
        Base::emitTransmissionRender(mxContext, mxStage);
    }
    if (shadowing) {
        mx::ShaderGenerator::emitLibraryInclude(
            "pbrlib/" + mx::GlslShaderGenerator::TARGET
            + "/lib/mx_shadow.glsl", mxContext, mxStage);
    }

    // Emit directional albedo table code.
    if (mxContext.getOptions().hwDirectionalAlbedoMethod ==
            mx::HwDirectionalAlbedoMethod::DIRECTIONAL_ALBEDO_TABLE ||
        mxContext.getOptions().hwWriteAlbedoTable) {
        mx::ShaderGenerator::emitLibraryInclude(
            "pbrlib/" + mx::GlslShaderGenerator::TARGET
            + "/lib/mx_table.glsl", mxContext, mxStage);
        Base::emitLineBreak(mxStage);
    }

    // Set the include file to use for uv transformations,
    // depending on the vertical flip flag.
    if (mxContext.getOptions().fileTextureVerticalFlip) {
        (*tokenSubstitutions)[mx::ShaderGenerator::T_FILE_TRANSFORM_UV] =
            "mx_transform_uv_vflip.glsl";
    }
    else {
        (*tokenSubstitutions)[mx::ShaderGenerator::T_FILE_TRANSFORM_UV] =
            "mx_transform_uv.glsl";
    }

    // Emit uv transform code globally if needed.
    if (mxContext.getOptions().hwAmbientOcclusion) {
        mx::ShaderGenerator::emitLibraryInclude(
            "stdlib/" + Base::TARGET + "/lib/" +
                (*tokenSubstitutions)[mx::ShaderGenerator::T_FILE_TRANSFORM_UV],
            mxContext, mxStage);
    }

    // Add light sampling functions
    Base::emitLightFunctionDefinitions(mxGraph, mxContext, mxStage);

    // Add all functions for node implementations
    Base::emitFunctionDefinitions(mxGraph, mxContext, mxStage);
}

// ----------------------------------------------------------------------------
// HdSt MaterialX ShaderGen OpenGL GLSL Base Class
// ----------------------------------------------------------------------------

template<typename Base>
HdStMaterialXShaderGenBaseGlsl<Base>::HdStMaterialXShaderGenBaseGlsl(
    HdSt_MxShaderGenInfo const& mxHdInfo)
    : HdStMaterialXShaderGen<Base>(mxHdInfo)
{
}

// Based on GlslShaderGenerator::generate()
// Generates a glslfx shader and stores that in the pixel shader stage where it
// can be retrieved with getSourceCode()
template<typename Base>
mx::ShaderPtr
HdStMaterialXShaderGenBaseGlsl<Base>::generate(
    const std::string& shaderName,
    mx::ElementPtr mxElement,
    mx::GenContext & mxContext) const
{
    mx::ShaderPtr shader = this->createShader(shaderName, mxElement, mxContext);

    // Turn on fixed float formatting to make sure float values are
    // emitted with a decimal point and not as integers, and to avoid
    // any scientific notation which isn't supported by all OpenGL targets.
    mx::ScopedFloatFormatting fmt(mx::Value::FloatFormatFixed);

    // Create the glslfx (Pixel) Shader
    mx::ShaderStage& shaderStage = shader->getStage(mx::Stage::PIXEL);
    _EmitGlslfxShader(shader->getGraph(), mxContext, shaderStage);
    this->replaceTokens(this->_tokenSubstitutions, shaderStage);
    return shader;
}

template<typename Base>
void
HdStMaterialXShaderGenBaseGlsl<Base>::_EmitGlslfxShader(
    const mx::ShaderGraph& mxGraph,
    mx::GenContext& mxContext,
    mx::ShaderStage& mxStage) const
{
    // Add a per-light shadowOcclusion value to the lightData uniform block
    addStageUniform(mx::HW::LIGHT_DATA, mx::Type::FLOAT,
        "shadowOcclusion", mxStage);

    this->_EmitGlslfxHeader(mxContext, mxStage);
    this->_EmitMxFunctions(mxGraph, mxContext, mxStage);
    this->_EmitMxSurfaceShader(mxGraph, mxContext, mxStage);
}

// Similar to GlslShaderGenerator::emitPixelStage() with alterations and
// additions to match Pxr's codeGen
template<typename Base>
void
HdStMaterialXShaderGenBaseGlsl<Base>::_EmitMxFunctions(
    const mx::ShaderGraph& mxGraph,
    mx::GenContext& mxContext,
    mx::ShaderStage& mxStage) const
{
    this->emitLibraryInclude(
        "stdlib/" + this->getTarget()
        + "/lib/mx_math.glsl", mxContext, mxStage);

    // Add type definitions
    this->emitTypeDefinitions(mxContext, mxStage);

    this->_EmitConstantsUniformsAndTypeDefs(
        mxContext, mxStage, this->_syntax->getConstantQualifier());

    // Define mappings for the DomeLight Textures. This is done whether or not
    // bindless textures are enabled since the dome light textures are cubemaps
    // and cannot be assigned to the (2D) MaterialX sampler variables.
    this->emitComment(
        "Define MaterialX to Hydra Dome Light texture mappings", mxStage);
    this->emitString(MxHdDomeLightTextureMappingsGlsl, mxStage);
    this->emitLineBreak(mxStage);

    // Define mappings for the MaterialX Textures. This is similarly done 
    // whether or not bindless textures are enabled since UDIMs use 
    // sampler2DArrays and cannot be assigned to the MaterialX sampler2D 
    // variables. 
    bool emitUdimOverloads = false;
    if (!this->_mxHdTextureNames.empty()) {
        this->emitComment("Define MaterialX to Hydra Sampler mappings", mxStage);
        for (auto const& [textureName, filePath] : this->_mxHdTextureNames) {
            if (textureName == "domeLightFallback") {
                continue;
            }
            this->emitLine(TfStringPrintf("#define %s HdGetSampler_%s()",
                textureName.c_str(), _GetSamplerName(textureName).c_str()),
                mxStage, false);
            
            if (HdStIsSupportedUdimTexture(filePath)) {
                emitUdimOverloads = true;
            }
        }
        this->emitLineBreak(mxStage);
    }

    // Emit an overload of mx_latlong_map_lookup that is able to query the
    // cubemaps generated for the dome light.
    Base::emitComment("Overload lookup function for dome light cubemaps", mxStage);
    Base::emitString(MxHdLatLongLookupCubemapGlsl, mxStage);
    Base::emitLineBreak(mxStage);
    
    // Emit overloads of mx_image_xxx that are able to query the
    // sampler2DArray generated for UDIMS.
    if (emitUdimOverloads) {
        Base::emitComment("Overload image functions for UDIMs", mxStage);
        Base::emitString(MxHdUdimToImageGlsl, mxStage);
        Base::emitLineBreak(mxStage);
    }

    this->_EmitDataStructsAndFunctionDefinitions(
        mxGraph, mxContext, mxStage, &(this->_tokenSubstitutions));
}

// ----------------------------------------------------------------------------
// HdSt MaterialX ShaderGen OpenGL GLSL
// ----------------------------------------------------------------------------

namespace {
    // Create a customized version of the class mx::SurfaceNodeGlsl
    // to be able to notify the shader generator when we start/end
    // emitting the code for the SurfaceNode
    class HdStMaterialXSurfaceNodeGenGlsl : public mx::SurfaceNodeGlsl
    {
    public:
        static mx::ShaderNodeImplPtr create() {
            return std::make_shared<HdStMaterialXSurfaceNodeGenGlsl>();
        }

        void emitFunctionCall(
            const mx::ShaderNode& node, 
            mx::GenContext& context,
            mx::ShaderStage& stage) const override
        {
            HdStMaterialXShaderGenGlsl& shadergen =
                static_cast<HdStMaterialXShaderGenGlsl&>(
                    context.getShaderGenerator());
            
            shadergen.SetEmittingSurfaceNode(true);
            mx::SurfaceNodeGlsl::emitFunctionCall(node, context, stage);
            shadergen.SetEmittingSurfaceNode(false);
        }
    };
}

template class HdStMaterialXShaderGenBaseGlsl<mx::GlslShaderGenerator>;

HdStMaterialXShaderGenGlsl::HdStMaterialXShaderGenGlsl(
    HdSt_MxShaderGenInfo const& mxHdInfo)
    : HdStMaterialXShaderGenBaseGlsl<mx::GlslShaderGenerator>(mxHdInfo)
{
    // Register the customized version of the Surface node generator
    registerImplementation("IM_surface_" + this->getTarget(),
        HdStMaterialXSurfaceNodeGenGlsl::create);
}

// ----------------------------------------------------------------------------
// HdSt MaterialX ShaderGen Vulkan GLSL
// ----------------------------------------------------------------------------

namespace {
    // Create a customized version of the class mx::SurfaceNodeGlsl
    // to be able to notify the shader generator when we start/end
    // emitting the code for the SurfaceNode
    class HdStMaterialXSurfaceNodeGenVkGlsl : public mx::SurfaceNodeGlsl
    {
    public:
        static mx::ShaderNodeImplPtr create() {
            return std::make_shared<HdStMaterialXSurfaceNodeGenVkGlsl>();
        }

        void emitFunctionCall(
            const mx::ShaderNode& node,
            mx::GenContext& context,
            mx::ShaderStage& stage) const override
        {
            HdStMaterialXShaderGenVkGlsl& shadergen =
                static_cast<HdStMaterialXShaderGenVkGlsl&>(
                    context.getShaderGenerator());

            shadergen.SetEmittingSurfaceNode(true);
            mx::SurfaceNodeGlsl::emitFunctionCall(node, context, stage);
            shadergen.SetEmittingSurfaceNode(false);
        }
    };
}

template class HdStMaterialXShaderGenBaseGlsl<mx::VkShaderGenerator>;

HdStMaterialXShaderGenVkGlsl::HdStMaterialXShaderGenVkGlsl(
    HdSt_MxShaderGenInfo const& mxHdInfo)
    : HdStMaterialXShaderGenBaseGlsl<mx::VkShaderGenerator>(mxHdInfo)
{
    // Register the customized version of the Surface node generator
    registerImplementation("IM_surface_" + this->getTarget(),
        HdStMaterialXSurfaceNodeGenVkGlsl::create);
}

#ifdef PXR_METAL_SUPPORT_ENABLED
// ----------------------------------------------------------------------------
// HdSt MaterialX ShaderGen Metal
// ----------------------------------------------------------------------------

static const std::string MxHdDomeLightTextureMappingsMsl = R"(
#ifdef HD_HAS_domeLightIrradiance
#define u_envRadiance MetalTextureCube{HdGetSampler_domeLightPrefilter(), samplerBind_domeLightPrefilter}
#define u_envIrradiance MetalTextureCube{HdGetSampler_domeLightIrradiance(), samplerBind_domeLightIrradiance}
#else
#define u_envRadiance MetalTexture{HdGetSampler_domeLightFallback(), samplerBind_domeLightFallback}
#define u_envIrradiance MetalTexture{HdGetSampler_domeLightFallback(), samplerBind_domeLightFallback}
#endif
)";

static const std::string MxHdLatLongLookupCubemapMsl = R"(
#if !defined(HDST_MTLX_METAL_TEXURE_CUBE)
struct MetalTextureCube
{
    texturecube<float> tex;
    sampler s;

    // needed for Storm
    int get_width() { return tex.get_width(); }
    int get_height() { return tex.get_height(); }
    int get_num_mip_levels() { return tex.get_num_mip_levels(); }
};

float4 texture(MetalTextureCube mtlTex, float3 dir)
{
    return mtlTex.tex.sample(mtlTex.s, dir);
}

float4 textureLod(MetalTextureCube mtlTex, float3 dir, float lod)
{
    return mtlTex.tex.sample(mtlTex.s, dir, level(lod));
}

float4 textureGrad(MetalTextureCube mtlTex, float3 dir, float3 dx, float3 dy)
{
    return mtlTex.tex.sample(mtlTex.s, dir, gradientcube(dx, dy));
}

int2 textureSize(MetalTextureCube mtlTex, int mipLevel)
{
    return int2(mtlTex.tex.get_width(), mtlTex.tex.get_height());
}
#endif

vec3 mx_latlong_map_lookup(vec3 dir, mat4 transform, float lod, MetalTextureCube envSampler)
{
    vec3 envDir = normalize((transform * vec4(dir,0.0)).xyz);
    return textureLod(envSampler, envDir, lod).rgb;
}
)";

static const std::string MxHdUdimToImageMsl = R"(
struct MetalTextureArray
{
    texture2d_array<float> tex;
    sampler s;

    // needed for Storm
    int get_width() { return tex.get_width(); }
    int get_height() { return tex.get_height(); }
    int get_num_mip_levels() { return tex.get_num_mip_levels(); }
};

float4 texture(MetalTextureArray mtlTex, float3 coord)
{
    return mtlTex.tex.sample(mtlTex.s, coord.xy, coord.z);
}

float4 textureLod(MetalTextureArray mtlTex, float3 coord, float lod)
{
    return mtlTex.tex.sample(mtlTex.s, coord.xy, coord.z, level(lod));
}

float4 textureGrad(MetalTextureArray mtlTex, float3 coord, float2 dx, float2 dy)
{
    return mtlTex.tex.sample(mtlTex.s, coord.xy, coord.z, gradient2d(dx, dy));
}

int2 textureSize(MetalTextureArray mtlTex, int mipLevel)
{
    return int2(mtlTex.tex.get_width(), mtlTex.tex.get_height());
}


// Image Nodes
void mx_image_float(MetalTextureArray tex_array, int layer, float defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out float result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv)).r;
}
void mx_image_color3(MetalTextureArray tex_array, int layer, vec3 defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out vec3 result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv)).rgb;
}
void mx_image_color4(MetalTextureArray tex_array, int layer, vec4 defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out vec4 result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv));
}
void mx_image_vector2(MetalTextureArray tex_array, int layer, vec2 defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out vec2 result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv)).rg;
}
void mx_image_vector3(MetalTextureArray tex_array, int layer, vec3 defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out vec3 result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv)).rgb;
}
void mx_image_vector4(MetalTextureArray tex_array, int layer, vec4 defaultval, vec2 texcoord, int uaddressmode, int vaddressmode, int filtertype, int framerange, int frameoffset, int frameendaction, vec2 uv_scale, vec2 uv_offset, out vec4 result)
{
    vec2 uv = mx_transform_uv(texcoord, uv_scale, uv_offset);
    result = texture(tex_array, hd_sample_udim(uv));
}


// TiledImage Nodes
void NG_tiledimage_float(MetalTextureArray file, float default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out float out1)
{
    vec2 N_mult_float_out = texcoord * uvtiling;
    vec2 N_sub_float_out = N_mult_float_out - uvoffset;
    vec2 N_divtilesize_float_out = N_sub_float_out / realworldimagesize;
    vec2 N_multtilesize_float_out = N_divtilesize_float_out * realworldtilesize;
    float N_img_float_out = 0.0;
    mx_image_float(file, 0, default1, N_multtilesize_float_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_float_out);
    out1 = N_img_float_out;
}

void NG_tiledimage_color3(MetalTextureArray file, vec3 default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out vec3 out1)
{
    vec2 N_mult_color3_out = texcoord * uvtiling;
    vec2 N_sub_color3_out = N_mult_color3_out - uvoffset;
    vec2 N_divtilesize_color3_out = N_sub_color3_out / realworldimagesize;
    vec2 N_multtilesize_color3_out = N_divtilesize_color3_out * realworldtilesize;
    vec3 N_img_color3_out = vec3(0.0);
    mx_image_color3(file, 0, default1, N_multtilesize_color3_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_color3_out);
    out1 = N_img_color3_out;
}
void NG_tiledimage_color4(MetalTextureArray file, vec4 default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out vec4 out1)
{
    vec2 N_mult_color4_out = texcoord * uvtiling;
    vec2 N_sub_color4_out = N_mult_color4_out - uvoffset;
    vec2 N_divtilesize_color4_out = N_sub_color4_out / realworldimagesize;
    vec2 N_multtilesize_color4_out = N_divtilesize_color4_out * realworldtilesize;
    vec4 N_img_color4_out = vec4(0.0);
    mx_image_color4(file, 0, default1, N_multtilesize_color4_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_color4_out);
    out1 = N_img_color4_out;
}
void NG_tiledimage_vector2(MetalTextureArray file, vec2 default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out vec2 out1)
{
    vec2 N_mult_vector2_out = texcoord * uvtiling;
    vec2 N_sub_vector2_out = N_mult_vector2_out - uvoffset;
    vec2 N_divtilesize_vector2_out = N_sub_vector2_out / realworldimagesize;
    vec2 N_multtilesize_vector2_out = N_divtilesize_vector2_out * realworldtilesize;
    vec2 N_img_vector2_out = vec2(0.0);
    mx_image_vector2(file, 0, default1, N_multtilesize_vector2_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_vector2_out);
    out1 = N_img_vector2_out;
}
void NG_tiledimage_vector3(MetalTextureArray file, vec3 default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out vec3 out1)
{
    vec2 N_mult_vector3_out = texcoord * uvtiling;
    vec2 N_sub_vector3_out = N_mult_vector3_out - uvoffset;
    vec2 N_divtilesize_vector3_out = N_sub_vector3_out / realworldimagesize;
    vec2 N_multtilesize_vector3_out = N_divtilesize_vector3_out * realworldtilesize;
    vec3 N_img_vector3_out = vec3(0.0);
    mx_image_vector3(file, 0, default1, N_multtilesize_vector3_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_vector3_out);
    out1 = N_img_vector3_out;
}
void NG_tiledimage_vector4(MetalTextureArray file, vec4 default1, vec2 texcoord, vec2 uvtiling, vec2 uvoffset, vec2 realworldimagesize, vec2 realworldtilesize, int filtertype, int framerange, int frameoffset, int frameendaction, out vec4 out1)
{
    vec2 N_mult_vector4_out = texcoord * uvtiling;
    vec2 N_sub_vector4_out = N_mult_vector4_out - uvoffset;
    vec2 N_divtilesize_vector4_out = N_sub_vector4_out / realworldimagesize;
    vec2 N_multtilesize_vector4_out = N_divtilesize_vector4_out * realworldtilesize;
    vec4 N_img_vector4_out = vec4(0.0);
    mx_image_vector4(file, 0, default1, N_multtilesize_vector4_out, 2, 2, filtertype, framerange, frameoffset, frameendaction, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), N_img_vector4_out);
    out1 = N_img_vector4_out;
}

// UsdUVTexture Node
void IMP_UsdUVTexture_22(MetalTextureArray file, vec2 st, int wrapS, int wrapT, vec4 fallback, vec4 scale, vec4 bias, out float r, out float g, out float b, out float a, out vec3 rgb, out vec4 rgba)
{
    vec4 image_reader_out = vec4(0.0);
    mx_image_color4(file, 0, fallback, st, wrapS, wrapT, 1, 0, 0, 0, vec2(1.000000, 1.000000), vec2(0.000000, 0.000000), image_reader_out);
    vec4 image_scale_out = image_reader_out * scale;
    vec4 image_bias_out = image_scale_out + bias;
    r = image_bias_out[0];
    g = image_bias_out[1];
    b = image_bias_out[2];
    a = image_bias_out[3];
    rgb = vec3(r,g,b);
    rgba = image_bias_out;
}
)";

namespace {
    // Create a customized version of the class mx::SurfaceNodeMsl
    // to be able to notify the shader generator when we start/end
    // emitting the code for the SurfaceNode
    class HdStMaterialXSurfaceNodeGenMsl : public mx::SurfaceNodeMsl
    {
    public:
        static mx::ShaderNodeImplPtr create() {
            return std::make_shared<HdStMaterialXSurfaceNodeGenMsl>();
        }

        void emitFunctionCall(
            const mx::ShaderNode& node,
            mx::GenContext& context,
            mx::ShaderStage& stage) const override
        {
            HdStMaterialXShaderGenMsl& shadergen =
                static_cast<HdStMaterialXShaderGenMsl&>(
                    context.getShaderGenerator());

            shadergen.SetEmittingSurfaceNode(true);
            mx::SurfaceNodeMsl::emitFunctionCall(node, context, stage);
            shadergen.SetEmittingSurfaceNode(false);
        }
    };
}

HdStMaterialXShaderGenMsl::HdStMaterialXShaderGenMsl(
    HdSt_MxShaderGenInfo const& mxHdInfo)
    : HdStMaterialXShaderGen<mx::MslShaderGenerator>(mxHdInfo)
{
    // Register the customized version of the Surface node generator
    registerImplementation("IM_surface_" + this->getTarget(),
        HdStMaterialXSurfaceNodeGenMsl::create);
}

// Based on MslShaderGenerator::generate()
// Generates a glslfx shader and stores that in the pixel shader stage where it
// can be retrieved with getSourceCode()
mx::ShaderPtr
HdStMaterialXShaderGenMsl::generate(
    const std::string& shaderName,
    mx::ElementPtr mxElement,
    mx::GenContext & mxContext) const
{
    mx::ShaderPtr shader = createShader(shaderName, mxElement, mxContext);

    // Turn on fixed float formatting to make sure float values are
    // emitted with a decimal point and not as integers, and to avoid
    // any scientific notation which isn't supported by all OpenGL targets.
    mx::ScopedFloatFormatting fmt(mx::Value::FloatFormatFixed);

    // Create the glslfx (Pixel) Shader
    mx::ShaderStage& shaderStage = shader->getStage(mx::Stage::PIXEL);
    _EmitGlslfxMetalShader(shader->getGraph(), mxContext, shaderStage);
    replaceTokens(_tokenSubstitutions, shaderStage);

    // Metalize the glslfx shader
    MetalizeGeneratedShader(shaderStage);

    // USD has its own decleration of radians function.
    // We need to remove MaterialX declaration
    {
        std::string sourceCode = shaderStage.getSourceCode();
        size_t loc = sourceCode.find("float radians(float degree)");
        if(loc != std::string::npos) {
            sourceCode.insert(loc, "//");
        }
        shaderStage.setSourceCode(sourceCode);
    }

    return shader;
}

void
HdStMaterialXShaderGenMsl::_EmitGlslfxMetalShader(
    const mx::ShaderGraph& mxGraph,
    mx::GenContext& mxContext,
    mx::ShaderStage& mxStage) const
{
    _EmitGlslfxMetalHeader(mxContext, mxStage);

    mx::HwResourceBindingContextPtr resourceBindingCtx =
        getResourceBindingContext(mxContext);
    if (!resourceBindingCtx) {
        mxContext.pushUserData(
            mx::HW::USER_DATA_BINDING_CONTEXT,
            mx::MslResourceBindingContext::create());
        resourceBindingCtx = mxContext.getUserData<
            mx::HwResourceBindingContext>(mx::HW::USER_DATA_BINDING_CONTEXT);
    }
    resourceBindingCtx->emitDirectives(mxContext, mxStage);

    // Add a per-light shadowOcclusion value to the lightData uniform block
    addStageUniform(mx::HW::LIGHT_DATA, mx::Type::FLOAT,
        "shadowOcclusion", mxStage);

    // Add type definitions
    emitTypeDefinitions(mxContext, mxStage);

    emitConstantBufferDeclarations(mxContext, resourceBindingCtx, mxStage);

    // Add all constants
    emitConstants(mxContext, mxStage);

    // Add vertex data inputs block
    emitInputs(mxContext, mxStage);

    // Add the pixel shader output. 
    // This needs to be a float4 for rendering and upstream connection will be
    // converted to float4 if needed in emitFinalOutput()
    emitOutputs(mxContext, mxStage);

    _EmitMxFunctions(mxGraph, mxContext, mxStage);
    emitLine("#undef material", mxStage, false);
    _EmitMxSurfaceShader(mxGraph, mxContext, mxStage);
}

void
HdStMaterialXShaderGenMsl::_EmitGlslfxMetalHeader(
    mx::GenContext& mxContext,
    mx::ShaderStage& mxStage) const
{
    _EmitGlslfxHeader(mxContext, mxStage);
    emitLineBreak(mxStage);
    emitLineBreak(mxStage);
    emitLine("//Metal Shading Language version " + getVersion(), mxStage, false);
    emitLine("#define __METAL__ 1", mxStage, false);
    emitMetalTextureClass(mxContext, mxStage);
}

// Similar to MslShaderGenerator::emitPixelStage() with alterations and
// additions to match Pxr's codeGen
void
HdStMaterialXShaderGenMsl::_EmitMxFunctions(
    const mx::ShaderGraph& mxGraph,
    mx::GenContext& mxContext,
    mx::ShaderStage& mxStage) const
{
    mx::ShaderGenerator::emitLibraryInclude(
        "stdlib/" + mx::MslShaderGenerator::TARGET
        + "/lib/mx_math.metal", mxContext, mxStage);
    mx::ShaderGenerator::emitLibraryInclude(
        "pbrlib/" + mx::GlslShaderGenerator::TARGET
        + "/lib/mx_microfacet.glsl", mxContext, mxStage);
    _EmitConstantsUniformsAndTypeDefs(
        mxContext, mxStage,_syntax->getConstantQualifier());

    // Define mappings for the DomeLight Textures. This is done whether or not 
    // bindless textures are enabled since the dome light textures are cubemaps
    // and cannot be assigned to the (2D) MaterialX sampler variables. 
    emitComment("Define MaterialX to Hydra Dome Light texture mappings", mxStage);
    emitString(MxHdDomeLightTextureMappingsMsl, mxStage);
    emitLineBreak(mxStage);

    // Define mappings for the MaterialX Textures. This is similarly done 
    // whether or not bindless textures are enabled since UDIMs use 
    // sampler2DArrays and cannot be assigned to the MaterialX sampler2D 
    // variables. 
    bool emitUdimOverloads = false;
    if (!_mxHdTextureNames.empty()) {
        emitComment("Define MaterialX to Hydra Sampler mappings", mxStage);
        for (auto const& [textureName, filePath] : _mxHdTextureNames) {
            if (textureName == "domeLightFallback") {
                continue;
            }
            
            std::string metalTextureType = "MetalTexture";
            if (HdStIsSupportedUdimTexture(filePath)) {
                metalTextureType = "MetalTextureArray";
                emitUdimOverloads = true;
            }
            emitLine(TfStringPrintf(
                "#define %s %s{HdGetSampler_%s(), samplerBind_%s}",
                    textureName.c_str(), metalTextureType.c_str(),
                    _GetSamplerName(textureName).c_str(),
                    textureName.c_str()),
                mxStage, false);
        }
        emitLineBreak(mxStage);
    }

    // Emit an overload of mx_latlong_map_lookup that is able to query the
    // cubemaps generated for the dome light.
    emitComment("Overload lookup function for dome light cubemaps", mxStage);
    emitString(MxHdLatLongLookupCubemapMsl, mxStage);
    emitLineBreak(mxStage);

    // Emit overloads of mx_image_xxx that are able to query the
    // sampler2DArray generated for UDIMS.
    if (emitUdimOverloads) {
        emitComment("Overload image functions for UDIMs", mxStage);
        emitString(MxHdUdimToImageMsl, mxStage);
        emitLineBreak(mxStage);
    }

    _EmitDataStructsAndFunctionDefinitions(
        mxGraph, mxContext, mxStage, &_tokenSubstitutions);
}
#endif  // PXR_METAL_SUPPORT_ENABLED

// Helper functions to aid building both MaterialX 1.38.X and 1.39.X
bool 
HdStMaterialXHelpers::MxTypeIsNone(mx::TypeDesc typeDesc)
{
#if MTLX_COMBINED_VERSION < 13900
    return typeDesc == *mx::Type::NONE;
#else
    return typeDesc == mx::Type::NONE;
#endif
}

bool 
HdStMaterialXHelpers::MxTypeIsSurfaceShader(mx::TypeDesc typeDesc)
{
#if MTLX_COMBINED_VERSION < 13900
    return typeDesc == *mx::Type::SURFACESHADER;
#else
    return typeDesc == mx::Type::SURFACESHADER;
#endif
}

bool 
HdStMaterialXHelpers::MxTypeDescIsFilename(const mx::TypeDesc typeDesc)
{
#if MTLX_COMBINED_VERSION < 13900
    return typeDesc == *mx::Type::FILENAME;
#else
    return typeDesc == mx::Type::FILENAME;
#endif
}

const mx::TypeDesc 
HdStMaterialXHelpers::GetMxTypeDesc(const mx::ShaderPort* port)
{
#if MTLX_COMBINED_VERSION < 13900
    return port->getType() ? *(port->getType()) : *mx::Type::NONE;
#else
    return port->getType();
#endif
}

const std::string 
HdStMaterialXHelpers::MxGetTypeString(
    mx::SyntaxPtr mxSyntax,
    const mx::GenContext& mxContext,
    const std::string& typeName)
{
#if MTLX_COMBINED_VERSION < 13900
    const mx::TypeDesc* mxType = mx::TypeDesc::get(typeName);
    if (!mxType) {
        return mx::Type::NONE->getName();
    }
#elif MTLX_COMBINED_VERSION <= 13902
     const mx::TypeDesc mxType = mx::TypeDesc::get(typeName);
#else
    const mx::TypeDesc mxType = mxContext.getTypeDesc(typeName);
#endif
    return mxSyntax->getTypeName(mxType);
}

const std::string& 
HdStMaterialXHelpers::GetVector2Name()
{
#if MTLX_COMBINED_VERSION < 13900
    return mx::Type::VECTOR2->getName();
#else
    return mx::Type::VECTOR2.getName();
#endif
}

PXR_NAMESPACE_CLOSE_SCOPE
