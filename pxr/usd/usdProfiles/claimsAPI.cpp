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
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/hash.h"
#include "pxr/base/vt/array.h"
#include "pxr/base/vt/dictionary.h"

#include <unordered_set>
#include <vector>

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

// XXX: A capability usage should name a capability, not a profile. Profiles
// are bundles of requirements: SatisfiesCapabilities ignores a profile token
// in the provided set, and CoversCapabilities can't reach a profile from
// itself, so claiming one makes the prim incompatible with that very
// profile. When ClaimsAPI validation is added, flag profile tokens in
// capabilityUsages, whether set here, by SetCapabilityUsages, or authored
// directly.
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

// ---------------------------------------------------------------------- //
// Usage aggregation
// ---------------------------------------------------------------------- //

// Rank of a degradation class: hard > soft > enhancement. An
// unknown class ranks as hard, and a value that isn't a token or string ranks
// below every class.
static int
_UsageStrengthRank(const VtValue& value)
{
    TfToken cls;
    if (value.IsHolding<TfToken>()) {
        cls = value.UncheckedGet<TfToken>();
    } else if (value.IsHolding<std::string>()) {
        cls = TfToken(value.UncheckedGet<std::string>());
    } else {
        return 0;
    }

    if (cls == UsdProfilesTokens->soft) {
        return 2;
    }
    if (cls == UsdProfilesTokens->enhancement) {
        return 1;
    }
    return 3;
}

// Merge one usage into \p merged, keeping the stronger class.
static void
_MergeUsage(VtDictionary* merged, const std::string& capability,
                    const VtValue& value)
{
    auto it = merged->find(capability);
    if (it == merged->end()) {
        (*merged)[capability] = value;
    } else if (_UsageStrengthRank(value) > _UsageStrengthRank(it->second)) {
        it->second = value;
    }
}

// Computes the capability usages of \p rootPrim, its descendants, and the
// prototypes of any instances among them. Each prototype is visited once.
//
// Each visited prim contributes the classes authored on it, and "hard" for
// every capability it implies (UsdProfileRegistry::GetPrimImpliedCapabilities)
// without authoring a class for it. The result is the strongest class each
// capability gets from any prim. Because this is a pure maximum, writing the
// result back with PopulateCapabilityUsages() doesn't change what a later
// call computes for the same prims, whichever prims it is run on first.
static VtDictionary
_GatherCapabilityUsages(const UsdPrim& rootPrim)
{
    VtDictionary merged;
    if (!rootPrim) {
        return merged;
    }

    const VtValue hard(UsdProfilesTokens->hard);
    UsdProfileRegistry::PrimCapabilityCache cache;
    std::unordered_set<UsdPrim, TfHash> visitedPrototypes;
    std::vector<UsdPrim> prototypeStack;

    // Visit rootPrim's subtree, or a prototype's, queuing the prototype of
    // every instance found.
    auto inspectPrimRange = [&](const UsdPrim& traversePrim) {
        for (const UsdPrim& prim : UsdPrimRange(traversePrim)) {
            const VtDictionary authored =
                UsdProfilesClaimsAPI(prim).GetCapabilityUsages();
            for (const auto& entry : authored) {
                _MergeUsage(&merged, entry.first, entry.second);
            }

            // A class authored on the prim overrides the prim's own
            // implications.
            for (const TfToken& cap :
                     UsdProfileRegistry::GetPrimImpliedCapabilities(
                         prim, &cache)) {
                const std::string& capStr = cap.GetString();
                if (authored.find(capStr) == authored.end()) {
                    _MergeUsage(&merged, capStr, hard);
                }
            }

            if (prim.IsInstance()) {
                UsdPrim proto = prim.GetPrototype();
                if (proto && visitedPrototypes.insert(proto).second) {
                    prototypeStack.push_back(proto);
                }
            }
        }
    };

    inspectPrimRange(rootPrim);

    // Prototypes can contain instances too, so keep going until none are
    // left.
    while (!prototypeStack.empty()) {
        const UsdPrim protoRoot = prototypeStack.back();
        prototypeStack.pop_back();
        inspectPrimRange(protoRoot);
    }

    return merged;
}

VtDictionary
UsdProfilesClaimsAPI::ComputeCapabilityUsages() const
{
    return _GatherCapabilityUsages(GetPrim());
}

VtDictionary
UsdProfilesClaimsAPI::PopulateCapabilityUsages() const
{
    UsdPrim rootPrim = GetPrim();
    if (!rootPrim) {
        return VtDictionary();
    }

    // Instance proxies and prims in prototypes have no specs to author, so
    // writing would fail. An instance prim itself can be authored: its own
    // metadata doesn't affect instancing.
    VtDictionary merged = ComputeCapabilityUsages();
    if (rootPrim.IsInstanceProxy() || rootPrim.IsInPrototype()) {
        TF_WARN("Cannot populate capability usages on <%s>, which is an "
                "instance proxy or in a prototype.",
                rootPrim.GetPath().GetText());
    } else {
        SetCapabilityUsages(merged);
    }
    return merged;
}

// Return the capability tokens of every usage authored on \p api.
static std::set<TfToken>
_GetUsageTokens(const UsdProfilesClaimsAPI &api)
{
    std::set<TfToken> tokens;
    for (const auto &entry : api.GetCapabilityUsages()) {
        tokens.insert(TfToken(entry.first));
    }
    return tokens;
}

UsdProfileRegistry::QueryStatus
UsdProfilesClaimsAPI::IsCompatibleWith(
    const TfToken &profile,
    std::set<UsdProfileRegistry::CapabilityResult> *results,
    bool allowExceptions) const
{
    using QS = UsdProfileRegistry::QueryStatus;

    if (results) {
        results->clear();
    }

    // A compatibility entry must exist for this profile, or for a profile it
    // reaches: a newer profile builds on the profiles it reaches, so a
    // declaration for an older one counts for it too. An entry for the
    // profile itself is used alone. Otherwise the exceptions of every
    // reached declaration apply; an exception only applies to a capability
    // the profile doesn't reach, so extra ones are harmless.
    const TfToken resolvedProfile =
        UsdProfileRegistry::ResolveCapability(profile);
    std::set<TfToken> excepted;
    bool declared = false;
    for (const TfToken &d : GetCompatibleProfiles()) {
        const bool same = d == profile
            || (!resolvedProfile.IsEmpty()
                && UsdProfileRegistry::ResolveCapability(d) == resolvedProfile);
        if (same) {
            const VtArray<TfToken> exceptions = GetProfileExceptions(d);
            excepted = std::set<TfToken>(exceptions.begin(), exceptions.end());
            declared = true;
            break;
        }
        const QS reach = UsdProfileRegistry::HasPredecessor(profile, d);
        if (reach != QS::NoPath && reach != QS::CycleFound) {
            const VtArray<TfToken> exceptions = GetProfileExceptions(d);
            excepted.insert(exceptions.begin(), exceptions.end());
            declared = true;
        }
    }
    if (!declared) {
        return QS::NoPath;
    }

    const std::set<TfToken> required = _GetUsageTokens(*this);
    if (required.empty()) {
        return QS::NoPath;
    }

    return UsdProfileRegistry::CoversCapabilities(
        profile, required, excepted, results, allowExceptions);
}

UsdProfileRegistry::QueryStatus
UsdProfilesClaimsAPI::IsSupportedBy(
    const TfToken &profile,
    std::set<UsdProfileRegistry::CapabilityResult> *results) const
{
    if (results) {
        results->clear();
    }

    const std::set<TfToken> required = _GetUsageTokens(*this);
    if (required.empty()) {
        return UsdProfileRegistry::QueryStatus::NoPath;
    }

    return UsdProfileRegistry::CoversCapabilities(
        profile, required, {}, results);
}

UsdProfileRegistry::QueryStatus
UsdProfilesClaimsAPI::Satisfies(
    const TfToken &capability,
    std::set<UsdProfileRegistry::CapabilityResult> *results) const
{
    return UsdProfileRegistry::SatisfiesCapabilities(
        capability, _GetUsageTokens(*this), results);
}

PXR_NAMESPACE_CLOSE_SCOPE
