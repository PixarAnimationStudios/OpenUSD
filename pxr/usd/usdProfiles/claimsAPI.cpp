//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usd/usdProfiles/claimsAPI.h"
#include "pxr/usd/usd/schemaRegistry.h"
#include "pxr/usd/usd/typed.h"

#include "pxr/usd/sdf/types.h"
#include "pxr/usd/sdf/assetPath.h"

PXR_NAMESPACE_OPEN_SCOPE

// Register the schema with the TfType system.
TF_REGISTRY_FUNCTION(TfType)
{
    TfType::Define<UsdProfilesClaimsAPI,
        TfType::Bases< UsdAPISchemaBase > >();
    
}

/* virtual */
UsdProfilesClaimsAPI::~UsdProfilesClaimsAPI()
{
}

/* static */
UsdProfilesClaimsAPI
UsdProfilesClaimsAPI::Get(const UsdStagePtr &stage, const SdfPath &path)
{
    if (!stage) {
        TF_CODING_ERROR("Invalid stage");
        return UsdProfilesClaimsAPI();
    }
    return UsdProfilesClaimsAPI(stage->GetPrimAtPath(path));
}


/* virtual */
UsdSchemaKind UsdProfilesClaimsAPI::_GetSchemaKind() const
{
    return UsdProfilesClaimsAPI::schemaKind;
}

/* static */
bool
UsdProfilesClaimsAPI::CanApply(
    const UsdPrim &prim, std::string *whyNot)
{
    return prim.CanApplyAPI<UsdProfilesClaimsAPI>(whyNot);
}

/* static */
UsdProfilesClaimsAPI
UsdProfilesClaimsAPI::Apply(const UsdPrim &prim)
{
    if (prim.ApplyAPI<UsdProfilesClaimsAPI>()) {
        return UsdProfilesClaimsAPI(prim);
    }
    return UsdProfilesClaimsAPI();
}

/* static */
const TfType &
UsdProfilesClaimsAPI::_GetStaticTfType()
{
    static TfType tfType = TfType::Find<UsdProfilesClaimsAPI>();
    return tfType;
}

/* static */
bool 
UsdProfilesClaimsAPI::_IsTypedSchema()
{
    static bool isTyped = _GetStaticTfType().IsA<UsdTyped>();
    return isTyped;
}

/* virtual */
const TfType &
UsdProfilesClaimsAPI::_GetTfType() const
{
    return _GetStaticTfType();
}

/*static*/
const TfTokenVector&
UsdProfilesClaimsAPI::GetSchemaAttributeNames(bool includeInherited)
{
    static TfTokenVector localNames;
    static TfTokenVector allNames =
        UsdAPISchemaBase::GetSchemaAttributeNames(true);

    if (includeInherited)
        return allNames;
    else
        return localNames;
}

PXR_NAMESPACE_CLOSE_SCOPE

// ===================================================================== //
// Feel free to add custom code below this line. It will be preserved by
// the code generator.
//
// Just remember to wrap code in the appropriate delimiters:
// 'PXR_NAMESPACE_OPEN_SCOPE', 'PXR_NAMESPACE_CLOSE_SCOPE'.
// ===================================================================== //
// --(BEGIN CUSTOM CODE)--

#include "pxr/usd/usdProfiles/profileRegistry.h"
#include "pxr/usd/usdProfiles/tokens.h"
#include "pxr/usd/usd/primRange.h"
#include "pxr/usd/usd/schemaRegistry.h"
#include "pxr/usd/usd/stage.h"
#include "pxr/usd/sdf/fileFormat.h"
#include "pxr/usd/sdf/layer.h"
#include "pxr/base/tf/hash.h"
#include "pxr/base/tf/type.h"
#include "pxr/base/vt/array.h"
#include "pxr/base/vt/dictionary.h"

#include <unordered_map>
#include <unordered_set>

PXR_NAMESPACE_OPEN_SCOPE

// Static key paths for the two top-level sub-dictionaries.
// Dynamic leaf paths (e.g. per-capability) are built by _ExtendKey at runtime.
TF_DEFINE_PRIVATE_TOKENS(
    _profilesTokens,
    (capabilityUsages)
    (profileCompatibility)
    ((capabilityUsagesKey,        "capabilityUsages"))
    ((profileCompatibilityKey,    "profileCompatibility"))
);

// Append a dynamic leaf token to a static prefix.
// e.g. _ExtendKey(capabilityUsagesKey, "usd.geom.mesh")
//      -> "profiles:capabilityUsages:usd.geom.mesh"
static TfToken
_ExtendKey(const TfToken &prefix, const TfToken &leaf)
{
    return TfToken(prefix.GetString() + ":" + leaf.GetString());
}

// ---------------------------------------------------------------------- //
// _GetProfilesInfoByKey
// ---------------------------------------------------------------------- //

template <typename T>
bool
UsdProfilesClaimsAPI::_GetProfilesInfoByKey(const TfToken &keyPath, T *val) const
{
    VtValue v;
    if (!GetPrim().GetMetadataByDictKey(
            UsdProfilesTokens->profiles, keyPath, &v)) {
        return false;
    }
    if (!v.IsHolding<T>()) {
        return false;
    }
    *val = v.UncheckedGet<T>();
    return true;
}

// ---------------------------------------------------------------------- //
// Raw dictionary access
// ---------------------------------------------------------------------- //

VtDictionary
UsdProfilesClaimsAPI::GetProfilesInfo() const
{
    VtDictionary result;
    GetPrim().GetMetadata(UsdProfilesTokens->profiles, &result);
    return result;
}

void
UsdProfilesClaimsAPI::SetProfilesInfo(const VtDictionary &info) const
{
    GetPrim().SetMetadata(UsdProfilesTokens->profiles, info);
}

// ---------------------------------------------------------------------- //
// Capability Usage
// ---------------------------------------------------------------------- //

VtDictionary
UsdProfilesClaimsAPI::GetCapabilityUsages() const
{
    VtDictionary result;
    _GetProfilesInfoByKey(_profilesTokens->capabilityUsagesKey, &result);
    return result;
}

void
UsdProfilesClaimsAPI::SetCapabilityUsages(const VtDictionary &usages) const
{
    GetPrim().SetMetadataByDictKey(
        UsdProfilesTokens->profiles,
        _profilesTokens->capabilityUsagesKey,
        usages);
}

void
UsdProfilesClaimsAPI::SetCapabilityUsage(const TfToken &capability,
                                   const TfToken &degradationClass) const
{
    GetPrim().SetMetadataByDictKey(
        UsdProfilesTokens->profiles,
        _ExtendKey(_profilesTokens->capabilityUsagesKey, capability),
        VtValue(degradationClass));
}

TfToken
UsdProfilesClaimsAPI::GetCapabilityUsage(const TfToken &capability) const
{
    TfToken result;
    _GetProfilesInfoByKey(
        _ExtendKey(_profilesTokens->capabilityUsagesKey, capability), &result);
    return result;
}

// ---------------------------------------------------------------------- //
// Profile Compatibility
// ---------------------------------------------------------------------- //

VtArray<TfToken>
UsdProfilesClaimsAPI::GetCompatibleProfiles() const
{
    VtDictionary compat;
    if (!_GetProfilesInfoByKey(
            _profilesTokens->profileCompatibilityKey, &compat)) {
        return {};
    }
    VtArray<TfToken> profiles;
    profiles.reserve(compat.size());
    for (const auto &entry : compat) {
        profiles.push_back(TfToken(entry.first));
    }
    return profiles;
}

void
UsdProfilesClaimsAPI::SetProfileCompatible(const TfToken &profile) const
{
    GetPrim().SetMetadataByDictKey(
        UsdProfilesTokens->profiles,
        _ExtendKey(_profilesTokens->profileCompatibilityKey, profile),
        VtValue(VtArray<TfToken>()));
}

void
UsdProfilesClaimsAPI::SetProfileCompatibleWithExceptions(
    const TfToken &profile,
    const VtArray<TfToken> &exceptions) const
{
    GetPrim().SetMetadataByDictKey(
        UsdProfilesTokens->profiles,
        _ExtendKey(_profilesTokens->profileCompatibilityKey, profile),
        VtValue(exceptions));
}

VtArray<TfToken>
UsdProfilesClaimsAPI::GetProfileExceptions(const TfToken &profile) const
{
    VtArray<TfToken> result;
    _GetProfilesInfoByKey(
        _ExtendKey(_profilesTokens->profileCompatibilityKey, profile), &result);
    return result;
}

void
UsdProfilesClaimsAPI::ClearProfileCompatibility(const TfToken &profile) const
{
    GetPrim().ClearMetadataByDictKey(
        UsdProfilesTokens->profiles,
        _ExtendKey(_profilesTokens->profileCompatibilityKey, profile));
}

// ---------------------------------------------------------------------- //
// IsCompatibleWith
// ---------------------------------------------------------------------- //

// Collects implied capability names (no strength) from every applied schema on
// the prim and every distinct file format among the stage's used layers.
// Uses std::set internally for dedup across the walk.
static std::set<TfToken>
_GatherImpliedCapabilities(const UsdPrim& rootPrim)
{
    std::set<TfToken> implied;

    std::unordered_map<TfType, std::set<TfToken>, TfHash> typeCache;

    for (const UsdPrim& prim : UsdPrimRange(rootPrim)) {
        for (const TfToken& schemaToken : prim.GetAppliedSchemas()) {
            // Drop instance suffix for multi-apply schemas.
            const TfToken typeName =
                UsdSchemaRegistry::GetTypeNameAndInstance(schemaToken).first;
            const TfType schemaType = UsdSchemaRegistry::GetTypeFromName(typeName);
            if (schemaType.IsUnknown()) {
                continue;
            }

            auto cacheIt = typeCache.find(schemaType);
            if (cacheIt == typeCache.end()) {
                cacheIt = typeCache.emplace(
                    schemaType,
                    UsdProfileRegistry::GetSchemaImpliedCapabilities(schemaType)).first;
            }
            implied.insert(cacheIt->second.begin(), cacheIt->second.end());
        }
    }

    if (UsdStagePtr stage = rootPrim.GetStage()) {
        std::unordered_set<TfType, TfHash> seenFormatTypes;
        // skipping inputs from value clips.
        for (const SdfLayerHandle& layer : stage->GetUsedLayers(false)) {
            if (!layer || layer->IsAnonymous()) {
                continue;
            }
            SdfFileFormatConstPtr fmt = layer->GetFileFormat();
            if (!fmt) {
                continue;
            }
            TfType formatType = TfType::Find(*fmt);
            if (formatType.IsUnknown()
                    || !seenFormatTypes.insert(formatType).second) {
                continue;
            }

            std::set<TfToken> fmtCaps =
                UsdProfileRegistry::GetFileFormatImpliedCapabilities(formatType);
            implied.insert(fmtCaps.begin(), fmtCaps.end());
        }
    }

    return implied;
}

VtDictionary
UsdProfilesClaimsAPI::ComputeCapabilityUsages() const
{
    UsdPrim rootPrim = GetPrim();
    if (!rootPrim) {
        return VtDictionary();
    }

    // Start from whatever the user has already authored on this prim.
    // Authored strengths are load-bearing: the user has explicitly declared
    // how the application consumes the capability ("enhancement", "soft", or
    // "hard"). These survive verbatim.
    VtDictionary merged = GetCapabilityUsages();

    // Fill in implied capabilities that the user has not declared. Default
    // strength for an undeclared implication is "hard".
    for (const TfToken& cap : _GatherImpliedCapabilities(rootPrim)) {
        const std::string capStr = cap.GetString();
        if (merged.find(capStr) == merged.end()) {
            merged[capStr] = VtValue(UsdProfilesTokens->hard);
        }
    }

    return merged;
}

VtDictionary
UsdProfilesClaimsAPI::PopulateCapabilityUsages() const
{
    UsdPrim rootPrim = GetPrim();
    if (!rootPrim) {
        return VtDictionary();
    }

    VtDictionary merged = ComputeCapabilityUsages();
    SetCapabilityUsages(merged);
    return merged;
}

UsdProfileRegistry::QueryStatus
UsdProfilesClaimsAPI::IsCompatibleWith(
    const TfToken &profile,
    std::set<UsdProfileRegistry::CapabilityResult> *results) const
{
    // A compatibility entry must exist for this profile.
    VtDictionary compat;
    if (!_GetProfilesInfoByKey(
            _profilesTokens->profileCompatibilityKey, &compat)
        || compat.find(profile.GetString()) == compat.end()) {
        return UsdProfileRegistry::QueryStatus::NoPath;
    }

    // Collect required capabilities from the usage map.
    VtDictionary usages = GetCapabilityUsages();
    if (usages.empty()) {
        return UsdProfileRegistry::QueryStatus::NoPath;
    }
    std::set<TfToken> required;
    for (const auto &entry : usages) {
        required.insert(TfToken(entry.first));
    }

    // Pass the stored exception set for this profile.
    VtArray<TfToken> exceptions = GetProfileExceptions(profile);
    std::set<TfToken> excepted(exceptions.begin(), exceptions.end());

    return UsdProfileRegistry::CoversCapabilities(
        profile, required, excepted, results);
}

PXR_NAMESPACE_CLOSE_SCOPE
