//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef USDPROFILES_GENERATED_CLAIMSAPI_H
#define USDPROFILES_GENERATED_CLAIMSAPI_H

/// \file UsdProfiles/claimsAPI.h

#include "pxr/pxr.h"
#include "pxr/usd/usdProfiles/api.h"
#include "pxr/usd/usd/apiSchemaBase.h"
#include "pxr/usd/usd/prim.h"
#include "pxr/usd/usd/stage.h"
#include "pxr/usd/usdProfiles/tokens.h"

#include "pxr/usd/usdProfiles/profileRegistry.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/vt/array.h"
#include "pxr/base/vt/dictionary.h"
    

#include "pxr/base/vt/value.h"

#include "pxr/base/gf/vec3d.h"
#include "pxr/base/gf/vec3f.h"
#include "pxr/base/gf/matrix4d.h"

#include "pxr/base/tf/token.h"
#include "pxr/base/tf/type.h"

PXR_NAMESPACE_OPEN_SCOPE

class SdfAssetPath;

// -------------------------------------------------------------------------- //
// CLAIMSAPI                                                                  //
// -------------------------------------------------------------------------- //

/// \class UsdProfilesClaimsAPI
///
/// UsdClaimsAPI records a prim's profile compatibility claims 
/// and per-capability usage declarations.
/// 
/// It provides two tiers of data, stored as sub-dictionaries within the
/// prim's \c profiles metadata.
/// 
/// \section profiles_capability_usage Capability Usage (DCC-authored)
/// 
/// The \em capability usage tier records which USD capabilities this prim
/// actually uses, together with a degradation class for each:
/// 
/// - \b hard  — the capability is load-bearing; a consumer that does not
/// support it will produce incorrect results.
/// - \b soft  — it is acceptable that the prim degrades gracefully if the
/// capability is absent (e.g. although the capability may be absent, an
/// application has a fallback representation).
/// - \b enhancement — the capability improves quality but its absence is
/// allowable.
/// 
/// This tier is intended to be written automatically by the DCC tool that
/// saved the prim, or during a tool-based post-process that traverses a stage
/// aggregating capabilities.
/// 
/// \section profiles_compatibility Profile Compatibility (pipeline-authored)
/// 
/// The \em profile compatibility tier records which named profiles (nodes in
/// the UsdProfileRegistry DAG) this prim is compatible with, together with an
/// optional per-profile exception set listing capabilities that are
/// present but known to be out of compliance. As an example, a low-end mobile
/// profile may be able to display a particular material, but the performance
/// is known to be poor. So, while the prim has a `hard` capability declared,
/// the specific embodiment of that prim fails the profile's constraints.
/// 
/// A compatibility claim without exceptions is an unqualified assertion:
/// "this prim satisfies every capability in the profile's transitive closure."
/// A claim with exceptions is an audited, signed degradation declaration:
/// "this prim satisfies the profile except for the listed capabilities, which
/// are present but failing audit."
/// 
/// This tier is appropriate for publishable deliverables.  It is authored by
/// a pipeline conformance step or when performing a platform-compatibility
/// audit.
/// 
/// \section profiles_query Querying Compatibility
/// 
/// Use \c IsCompatibleWith() for the common single-profile check.  It calls
/// \c UsdProfileRegistry::CoversCapabilities() under the hood, passing the
/// stored exception set, and returns the aggregate \c QueryStatus.
/// 
/// Both strict (adversarial) and accommodative (consumer-policy) readings of
/// degradation classes are valid. This query implements the strict reading:
/// every authored capability usage is required, regardless of class
/// (\c hard, \c soft, or \c enhancement). The classes remain available
/// through \c GetCapabilityUsage() and \c GetCapabilityUsages() so a consumer
/// can choose to warn, degrade, or continue; \c Satisfies() and
/// \c CoversCapabilities() compare capability sets without consulting classes.
/// The \p results set is cleared at entry, including on early \c NoPath
/// returns.
/// 
/// For bulk access, \c GetProfilesInfo() / \c SetProfilesInfo() expose the
/// raw \c VtDictionary so callers can read or write the full record at once.
/// 
/// \section profiles_data_layout Data Layout
/// 
/// All data lives in the prim-level \c profiles metadata
/// dictionary:
/// 
/// \code
/// profiles = {
/// dictionary capabilityUsages = {
/// token "usd.geom.mesh"    = "hard"
/// token "usd.geom.hairAndFur" = "soft"
/// token "usd.shading.mtlx" = "hard"
/// }
/// dictionary profileCompatibility = {
/// # profile token and list of present capabilities that 
/// # don't pass audit. (may be empty)
/// token[] "profile.studio.vfx.25.08" = []
/// token[] "vnd.yoyodyne.overthruster_v1" = ["usd.geom.hairAndFur"]
/// }
/// }
/// \endcode
/// 
///
class USDPROFILES_API_TYPE UsdProfilesClaimsAPI
    : public UsdAPISchemaBase
{
public:
    /// Compile time constant representing what kind of schema this class is.
    ///
    /// \sa UsdSchemaKind
    static const UsdSchemaKind schemaKind = UsdSchemaKind::SingleApplyAPI;

    /// Construct a UsdProfilesClaimsAPI on UsdPrim \p prim .
    /// Equivalent to UsdProfilesClaimsAPI::Get(prim.GetStage(), prim.GetPath())
    /// for a \em valid \p prim, but will not immediately throw an error for
    /// an invalid \p prim
    explicit UsdProfilesClaimsAPI(const UsdPrim& prim=UsdPrim())
        : UsdAPISchemaBase(prim)
    {
    }

    /// Construct a UsdProfilesClaimsAPI on the prim held by \p schemaObj .
    /// Should be preferred over UsdProfilesClaimsAPI(schemaObj.GetPrim()),
    /// as it preserves SchemaBase state.
    explicit UsdProfilesClaimsAPI(const UsdSchemaBase& schemaObj)
        : UsdAPISchemaBase(schemaObj)
    {
    }

    /// Destructor.
    USDPROFILES_API
    virtual ~UsdProfilesClaimsAPI();

    /// Return a vector of names of all pre-declared attributes for this schema
    /// class and all its ancestor classes.  Does not include attributes that
    /// may be authored by custom/extended methods of the schemas involved.
    USDPROFILES_API
    static const TfTokenVector &
    GetSchemaAttributeNames(bool includeInherited=true);

    /// Return a UsdProfilesClaimsAPI holding the prim adhering to this
    /// schema at \p path on \p stage.  If no prim exists at \p path on
    /// \p stage, or if the prim at that path does not adhere to this schema,
    /// return an invalid schema object.  This is shorthand for the following:
    ///
    /// \code
    /// UsdProfilesClaimsAPI(stage->GetPrimAtPath(path));
    /// \endcode
    ///
    USDPROFILES_API
    static UsdProfilesClaimsAPI
    Get(const UsdStagePtr &stage, const SdfPath &path);


    /// Returns true if this <b>single-apply</b> API schema can be applied to 
    /// the given \p prim. If this schema can not be a applied to the prim, 
    /// this returns false and, if provided, populates \p whyNot with the 
    /// reason it can not be applied.
    /// 
    /// Note that if CanApply returns false, that does not necessarily imply
    /// that calling Apply will fail. Callers are expected to call CanApply
    /// before calling Apply if they want to ensure that it is valid to 
    /// apply a schema.
    /// 
    /// \sa UsdPrim::GetAppliedSchemas()
    /// \sa UsdPrim::HasAPI()
    /// \sa UsdPrim::CanApplyAPI()
    /// \sa UsdPrim::ApplyAPI()
    /// \sa UsdPrim::RemoveAPI()
    ///
    USDPROFILES_API
    static bool 
    CanApply(const UsdPrim &prim, std::string *whyNot=nullptr);

    /// Applies this <b>single-apply</b> API schema to the given \p prim.
    /// This information is stored by adding "ClaimsAPI" to the 
    /// token-valued, listOp metadata \em apiSchemas on the prim.
    /// 
    /// \return A valid UsdProfilesClaimsAPI object is returned upon success. 
    /// An invalid (or empty) UsdProfilesClaimsAPI object is returned upon 
    /// failure. See \ref UsdPrim::ApplyAPI() for conditions 
    /// resulting in failure. 
    /// 
    /// \sa UsdPrim::GetAppliedSchemas()
    /// \sa UsdPrim::HasAPI()
    /// \sa UsdPrim::CanApplyAPI()
    /// \sa UsdPrim::ApplyAPI()
    /// \sa UsdPrim::RemoveAPI()
    ///
    USDPROFILES_API
    static UsdProfilesClaimsAPI 
    Apply(const UsdPrim &prim);

protected:
    /// Returns the kind of schema this class belongs to.
    ///
    /// \sa UsdSchemaKind
    USDPROFILES_API
    UsdSchemaKind _GetSchemaKind() const override;

private:
    // needs to invoke _GetStaticTfType.
    friend class UsdSchemaRegistry;
    USDPROFILES_API
    static const TfType &_GetStaticTfType();

    static bool _IsTypedSchema();

    // override SchemaBase virtuals.
    USDPROFILES_API
    const TfType &_GetTfType() const override;

public:
    // ===================================================================== //
    // Feel free to add custom code below this line, it will be preserved by 
    // the code generator. 
    //
    // Just remember to: 
    //  - Close the class declaration with }; 
    //  - Close the namespace with PXR_NAMESPACE_CLOSE_SCOPE
    //  - Close the include guard with #endif
    // ===================================================================== //
    // --(BEGIN CUSTOM CODE)--

    /// \anchor UsdProfilesClaimsAPI
    /// \name Claims API
    ///
    /// All profile data is stored in the prim-level \c profiles
    /// metadata, using two sub-dictionaries:
    ///
    /// - \c capabilityUsages — maps capability token → degradation class string
    ///   (\c "hard", \c "soft", or \c "enhancement"). Written by the DCC.
    /// - \c profileCompatibility — maps profile token → array of excepted
    ///   capability tokens (empty array = fully compatible). Written by the
    ///   pipeline audit step.
    ///
    /// @{

    // ---------------------------------------------------------------------- //
    // Raw dictionary access
    // ---------------------------------------------------------------------- //

    /// Returns the composed \c profiles dictionary, or an empty
    /// dictionary if none has been authored.
    USDPROFILES_API
    VtDictionary GetProfilesInfo() const;

    /// Replaces the entire \c profiles dictionary on the current edit
    /// target.
    USDPROFILES_API
    void SetProfilesInfo(const VtDictionary &info) const;

    // ---------------------------------------------------------------------- //
    // Capability Usage (DCC-authored tier)
    // ---------------------------------------------------------------------- //

    /// Returns the capability usage map as a \c VtDictionary whose keys are
    /// capability token strings and whose values are degradation class strings
    /// (\c "hard", \c "soft", or \c "enhancement").
    ///
    /// Returns an empty dictionary if no capability usages have been authored.
    USDPROFILES_API
    VtDictionary GetCapabilityUsages() const;

    /// Replaces the entire capability usage map.
    ///
    /// \p usages must be a dictionary mapping capability token strings to one
    /// of \c "hard", \c "soft", or \c "enhancement".
    USDPROFILES_API
    void SetCapabilityUsages(const VtDictionary &usages) const;

    /// Sets the degradation class for a single capability.
    ///
    /// \p degradationClass must be \c "hard", \c "soft", or \c "enhancement".
    /// Replaces any previously authored value for \p capability.
    USDPROFILES_API
    void SetCapabilityUsage(const TfToken &capability,
                            const TfToken &degradationClass) const;

    /// Returns the degradation class string for \p capability, or an empty
    /// \c TfToken if \p capability has not been recorded.
    USDPROFILES_API
    TfToken GetCapabilityUsage(const TfToken &capability) const;

    // ---------------------------------------------------------------------- //
    // Profile Compatibility (pipeline-authored tier)
    // ---------------------------------------------------------------------- //

    /// Returns all profiles that this prim has been declared compatible with,
    /// as an unordered array of profile tokens.
    ///
    /// This includes both fully-compatible profiles (no exceptions) and those
    /// with a non-empty exception set.
    USDPROFILES_API
    VtArray<TfToken> GetCompatibleProfiles() const;

    /// Declares this prim fully compatible with \p profile (no exceptions).
    ///
    /// Replaces any previously authored compatibility entry for \p profile.
    USDPROFILES_API
    void SetProfileCompatible(const TfToken &profile) const;

    /// Declares this prim compatible with \p profile subject to the given
    /// \p exceptions — capabilities that are intentionally unsupported.
    ///
    /// Replaces any previously authored compatibility entry for \p profile.
    USDPROFILES_API
    void SetProfileCompatibleWithExceptions(
        const TfToken &profile,
        const VtArray<TfToken> &exceptions) const;

    /// Returns the exception set for \p profile — the capabilities that are
    /// intentionally unsupported in the context of that profile.
    ///
    /// Returns an empty array if \p profile is not a declared compatible
    /// profile, or if it is compatible with no exceptions.
    USDPROFILES_API
    VtArray<TfToken> GetProfileExceptions(const TfToken &profile) const;

    /// Removes the compatibility entry for \p profile entirely.
    ///
    /// After this call, \p profile will not appear in \c GetCompatibleProfiles.
    USDPROFILES_API
    void ClearProfileCompatibility(const TfToken &profile) const;

    // ---------------------------------------------------------------------- //
    // Compatibility query
    // ---------------------------------------------------------------------- //

    /// Walks the prim this ClaimsAPI is attached to, all of its
    /// descendants, and the prototypes of any instances among them (each
    /// prototype once), collecting the capabilities implied by each prim as
    /// \c UsdProfileRegistry::GetPrimImpliedCapabilities() does: from every
    /// applied API schema and the prim's type (including capabilities
    /// inherited through the schema type hierarchy), and from the file
    /// format of every non-anonymous layer that contributes to the prim's
    /// expanded prim index.
    ///
    /// Each walked prim contributes the classes authored on it with
    /// \c SetCapabilityUsage, and \c "hard" for each capability it implies
    /// without authoring a class for it. Each capability gets the strongest
    /// class any prim contributes (\c hard > \c soft > \c enhancement; an
    /// unknown class ranks as \c hard). So a class authored on a prim
    /// overrides only that prim's own implications: to make an implied
    /// capability \c "soft", author \c "soft" on every prim that implies it.
    /// A \c "soft" claim on an ancestor doesn't lower a descendant's
    /// implication. Authored entries that don't correspond to an implied
    /// capability are kept.
    ///
    /// The result doesn't depend on whether \c PopulateCapabilityUsages()
    /// has already been run on some of the walked prims.
    ///
    /// Returns the merged \c VtDictionary.
    USDPROFILES_API
    VtDictionary ComputeCapabilityUsages() const;

    /// Performs ComputeCapabilityUsages() and then writes the merged
    /// dictionary to this prim's \c profiles:capabilityUsages metadata.
    ///
    /// Authored entries that name a capability still implied by the prim's
    /// applied schemas / used file formats survive the round-trip. Authored
    /// entries that no longer correspond to any implied capability also
    /// survive: callers wanting to prune them must do so explicitly via
    /// \c SetCapabilityUsages. For the same reason a stored class is never
    /// lowered: if the prim that made a capability \c "hard" is removed,
    /// the stored \c "hard" stays until it is changed or cleared.
    ///
    /// If this prim is an instance proxy, or a prototype or a prim in one,
    /// it can't be authored, so nothing is written and a warning is posted;
    /// the merged dictionary is still returned. Populate the claims on the
    /// instance prim or one of its ancestors instead. An instance prim itself
    /// can be populated; that doesn't affect instancing.
    ///
    /// Returns the merged \c VtDictionary that was written.
    USDPROFILES_API
    VtDictionary PopulateCapabilityUsages() const;

    /// Returns the \c QueryStatus representing how well this prim satisfies
    /// \p profile, taking into account any exception set stored for that
    /// profile via \c SetProfileCompatibleWithExceptions.
    ///
    /// The prim must declare compatibility with \p profile, or with a
    /// profile that \p profile reaches. A newer profile builds on the
    /// profiles it reaches, so a declaration for \c studio.vfx.26.08 also
    /// counts for a later profile that lists it as a predecessor. If
    /// \p profile itself is declared, its own exception set is used;
    /// otherwise the exception sets of every declared profile it reaches are
    /// combined.
    ///
    /// This is a convenience that calls
    /// \c UsdProfileRegistry::CoversCapabilities() with:
    /// - \p profile as the perspective
    /// - the capability tokens from \c GetCapabilityUsages() as \p required
    /// - the stored exception set (from \c GetProfileExceptions()) as
    ///   \p excepted
    ///
    /// If \p results is non-null it is populated with per-capability detail,
    /// following the same contract as \c CoversCapabilities. It is cleared at
    /// entry, including on early \c NoPath returns.
    ///
    /// Every authored capability usage is treated as required, regardless of
    /// its degradation class. \c "hard", \c "soft", and \c "enhancement" are
    /// policy data for the caller: they are available through
    /// \c GetCapabilityUsage() / \c GetCapabilityUsages(). An accommodative
    /// consumer can inspect them and choose to warn, degrade, or continue when
    /// a soft or enhancement capability is missing; this strict query does not
    /// make that policy choice.
    ///
    /// An exception applies only to a capability that \p profile doesn't
    /// reach; an excepted capability the profile does reach keeps its own
    /// status. By default a stored exception does not excuse a capability: a
    /// prim is not compatible with \p profile while it uses anything the
    /// profile doesn't support. If \p allowExceptions is true, excepted
    /// capabilities are excused, and a prim that is compatible only because
    /// of them returns \c QueryStatus::Excepted.
    ///
    /// Returns \c QueryStatus::NoPath if neither \p profile nor any profile
    /// it reaches is declared compatible on this prim, or if no capability
    /// usages have been recorded.
    /// \sa IsSupportedBy
    USDPROFILES_API
    UsdProfileRegistry::QueryStatus IsCompatibleWith(
        const TfToken &profile,
        std::set<UsdProfileRegistry::CapabilityResult> *results = nullptr,
        bool allowExceptions = false) const;

    /// Returns the \c QueryStatus representing whether \p profile supports
    /// every capability this prim uses, regardless of what the prim declares.
    ///
    /// This is the consumer's question: can a runtime whose profile is
    /// \p profile handle this prim? Unlike \c IsCompatibleWith, it needs no
    /// compatibility declaration and uses no stored exceptions. A runtime
    /// older than the capabilities the prim uses doesn't know them, so it
    /// gets \c NoPath, with those capabilities reported as \c NoPath in
    /// \p results.
    ///
    /// This is a convenience that calls
    /// \c UsdProfileRegistry::CoversCapabilities() with \p profile as the
    /// perspective and the capability tokens from \c GetCapabilityUsages()
    /// as \p required. If \p results is non-null it is populated with
    /// per-capability detail; it is cleared at entry.
    ///
    /// Returns \c QueryStatus::NoPath if no capability usages have been
    /// recorded.
    /// \sa IsCompatibleWith
    USDPROFILES_API
    UsdProfileRegistry::QueryStatus IsSupportedBy(
        const TfToken &profile,
        std::set<UsdProfileRegistry::CapabilityResult> *results = nullptr)
        const;

    /// Returns the \c QueryStatus representing whether this prim provides
    /// every capability that \p capability requires.
    ///
    /// \p capability is the token of a registered capability, such as
    /// \c usd.physics, or of a profile, which is a capability declared with
    /// \c "isProfile": true, such as \c studio.vfx.26.08.
    ///
    /// This is the converse of \c IsCompatibleWith: \c IsCompatibleWith
    /// asks whether a profile supports everything the prim uses, while
    /// \c Satisfies asks whether the prim has every prerequisite of
    /// \p capability. Unlike \c IsCompatibleWith, no compatibility entry
    /// needs to be authored for \p capability.
    ///
    /// This is a convenience that calls
    /// \c UsdProfileRegistry::SatisfiesCapabilities() with the capability
    /// tokens from \c GetCapabilityUsages() as \p provided, so the rules
    /// described there apply: a usage also provides the capabilities it
    /// depends on, so claiming \c usd.physics provides \c usd.geom and
    /// \c usd without claiming them; an unversioned usage means its latest
    /// registered version; and a profile with no requirements is satisfied
    /// by any prim.
    ///
    /// If \p results is non-null it is populated with per-requirement detail;
    /// missing requirements are reported as \c NoPath. It is cleared at entry.
    ///
    /// This compares capability tokens as a set; degradation classes are not
    /// consulted.
    USDPROFILES_API
    UsdProfileRegistry::QueryStatus Satisfies(
        const TfToken &capability,
        std::set<UsdProfileRegistry::CapabilityResult> *results = nullptr)
        const;

    /// @}

private:
    template <typename T>
    bool _GetProfilesInfoByKey(const TfToken &keyPath, T *val) const;
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif
