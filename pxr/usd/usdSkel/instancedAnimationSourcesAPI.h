//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef USDSKEL_GENERATED_INSTANCEDANIMATIONSOURCESAPI_H
#define USDSKEL_GENERATED_INSTANCEDANIMATIONSOURCESAPI_H

/// \file usdSkel/instancedAnimationSourcesAPI.h

#include "pxr/pxr.h"
#include "pxr/usd/usdSkel/api.h"
#include "pxr/usd/usd/apiSchemaBase.h"
#include "pxr/usd/usd/prim.h"
#include "pxr/usd/usd/stage.h"
#include "pxr/usd/usdSkel/tokens.h"

#include "pxr/base/vt/value.h"

#include "pxr/base/gf/vec3d.h"
#include "pxr/base/gf/vec3f.h"
#include "pxr/base/gf/matrix4d.h"

#include "pxr/base/tf/token.h"
#include "pxr/base/tf/type.h"

PXR_NAMESPACE_OPEN_SCOPE

class SdfAssetPath;

// -------------------------------------------------------------------------- //
// SKELINSTANCEDANIMATIONSOURCESAPI                                           //
// -------------------------------------------------------------------------- //

/// \class UsdSkelInstancedAnimationSourcesAPI
///
/// Provides an API for applying per-instance animation overrides 
/// to a UsdGeomPointInstancer whose prototypes are SkelRoot-endowed, by 
/// associating a collection of animation sources and time offsets. 
/// Instances specify their assigned animation via 
/// \em skel:animationSourceIndices, which indexes into the targets defined by 
/// \em skel:animationSources.
/// 
/// When both \em skel:animationSources and \em skel:animationSourceIndices
/// are authored, they replace any animation binding (UsdSkelBindingAPI's
/// \em skel:animationSource) on the prototypes themselves, so those bindings
/// are ignored for the instances of this instancer. An instance whose index
/// does not refer to a target of \em skel:animationSources is posed with the
/// Skeleton's rest transforms, as for an agent with no animation bound.
/// 
/// It is the author's responsibility to ensure that each SkelAnimation is
/// compatible with the Skeleton of the prototypes that the instances target.
/// An animation is applied to an instance exactly as a
/// \em skel:animationSource binding applies to an individual, non-instanced
/// SkelRoot agent, including how joints are matched and how missing or
/// mismatched data is handled. See
/// \ref UsdSkel_SkelAnimation "Skel Animation" and
/// \ref UsdSkel_SkelAnimation_Binding "Binding to Skeletons".
///
class USDSKEL_API_TYPE UsdSkelInstancedAnimationSourcesAPI
    : public UsdAPISchemaBase
{
public:
    /// Compile time constant representing what kind of schema this class is.
    ///
    /// \sa UsdSchemaKind
    static const UsdSchemaKind schemaKind = UsdSchemaKind::SingleApplyAPI;

    /// Construct a UsdSkelInstancedAnimationSourcesAPI on UsdPrim \p prim .
    /// Equivalent to UsdSkelInstancedAnimationSourcesAPI::Get(prim.GetStage(), prim.GetPath())
    /// for a \em valid \p prim, but will not immediately throw an error for
    /// an invalid \p prim
    explicit UsdSkelInstancedAnimationSourcesAPI(const UsdPrim& prim=UsdPrim())
        : UsdAPISchemaBase(prim)
    {
    }

    /// Construct a UsdSkelInstancedAnimationSourcesAPI on the prim held by \p schemaObj .
    /// Should be preferred over UsdSkelInstancedAnimationSourcesAPI(schemaObj.GetPrim()),
    /// as it preserves SchemaBase state.
    explicit UsdSkelInstancedAnimationSourcesAPI(const UsdSchemaBase& schemaObj)
        : UsdAPISchemaBase(schemaObj)
    {
    }

    /// Destructor.
    USDSKEL_API
    virtual ~UsdSkelInstancedAnimationSourcesAPI();

    /// Return a vector of names of all pre-declared attributes for this schema
    /// class and all its ancestor classes.  Does not include attributes that
    /// may be authored by custom/extended methods of the schemas involved.
    USDSKEL_API
    static const TfTokenVector &
    GetSchemaAttributeNames(bool includeInherited=true);

    /// Return a UsdSkelInstancedAnimationSourcesAPI holding the prim adhering to this
    /// schema at \p path on \p stage.  If no prim exists at \p path on
    /// \p stage, or if the prim at that path does not adhere to this schema,
    /// return an invalid schema object.  This is shorthand for the following:
    ///
    /// \code
    /// UsdSkelInstancedAnimationSourcesAPI(stage->GetPrimAtPath(path));
    /// \endcode
    ///
    USDSKEL_API
    static UsdSkelInstancedAnimationSourcesAPI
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
    USDSKEL_API
    static bool 
    CanApply(const UsdPrim &prim, std::string *whyNot=nullptr);

    /// Applies this <b>single-apply</b> API schema to the given \p prim.
    /// This information is stored by adding "SkelInstancedAnimationSourcesAPI" to the 
    /// token-valued, listOp metadata \em apiSchemas on the prim.
    /// 
    /// \return A valid UsdSkelInstancedAnimationSourcesAPI object is returned upon success. 
    /// An invalid (or empty) UsdSkelInstancedAnimationSourcesAPI object is returned upon 
    /// failure. See \ref UsdPrim::ApplyAPI() for conditions 
    /// resulting in failure. 
    /// 
    /// \sa UsdPrim::GetAppliedSchemas()
    /// \sa UsdPrim::HasAPI()
    /// \sa UsdPrim::CanApplyAPI()
    /// \sa UsdPrim::ApplyAPI()
    /// \sa UsdPrim::RemoveAPI()
    ///
    USDSKEL_API
    static UsdSkelInstancedAnimationSourcesAPI 
    Apply(const UsdPrim &prim);

protected:
    /// Returns the kind of schema this class belongs to.
    ///
    /// \sa UsdSchemaKind
    USDSKEL_API
    UsdSchemaKind _GetSchemaKind() const override;

private:
    // needs to invoke _GetStaticTfType.
    friend class UsdSchemaRegistry;
    USDSKEL_API
    static const TfType &_GetStaticTfType();

    static bool _IsTypedSchema();

    // override SchemaBase virtuals.
    USDSKEL_API
    const TfType &_GetTfType() const override;

public:
    // --------------------------------------------------------------------- //
    // SOURCEINDICES 
    // --------------------------------------------------------------------- //
    /// An array of per-instance indices into the 
    /// \em skel:animationSources relationship. This determines which animation 
    /// source is applied to each instance. While this attribute can be animated 
    /// (similar to the underlying protoIndices on the instancer), doing so may 
    /// negatively impact streaming performance. The length must match that of
    /// the instancer's protoIndices (one entry per instance).
    ///
    /// | ||
    /// | -- | -- |
    /// | Declaration | `int[] skel:animationSourceIndices` |
    /// | C++ Type | VtArray<int> |
    /// | \ref Usd_Datatypes "Usd Type" | SdfValueTypeNames->IntArray |
    USDSKEL_API
    UsdAttribute GetSourceIndicesAttr() const;

    /// See GetSourceIndicesAttr(), and also 
    /// \ref Usd_Create_Or_Get_Property for when to use Get vs Create.
    /// If specified, author \p defaultValue as the attribute's default,
    /// sparsely (when it makes sense to do so) if \p writeSparsely is \c true -
    /// the default for \p writeSparsely is \c false.
    USDSKEL_API
    UsdAttribute CreateSourceIndicesAttr(VtValue const &defaultValue = VtValue(), bool writeSparsely=false) const;

public:
    // --------------------------------------------------------------------- //
    // OFFSETS 
    // --------------------------------------------------------------------- //
    /// An array of per-instance time offsets applied to the assigned 
    /// animation sources. Functionally equivalent to applying a layer or 
    /// reference offset to the animation source target, allowing individual 
    /// instances to stagger or shift their playback timing even when sharing 
    /// the same animation source. The length must match that of the
    /// instancer's protoIndices (one entry per instance).
    ///
    /// | ||
    /// | -- | -- |
    /// | Declaration | `duration[] skel:animationOffsets` |
    /// | C++ Type | VtArray<GfDuration> |
    /// | \ref Usd_Datatypes "Usd Type" | SdfValueTypeNames->DurationArray |
    USDSKEL_API
    UsdAttribute GetOffsetsAttr() const;

    /// See GetOffsetsAttr(), and also 
    /// \ref Usd_Create_Or_Get_Property for when to use Get vs Create.
    /// If specified, author \p defaultValue as the attribute's default,
    /// sparsely (when it makes sense to do so) if \p writeSparsely is \c true -
    /// the default for \p writeSparsely is \c false.
    USDSKEL_API
    UsdAttribute CreateOffsetsAttr(VtValue const &defaultValue = VtValue(), bool writeSparsely=false) const;

public:
    // --------------------------------------------------------------------- //
    // SOURCES 
    // --------------------------------------------------------------------- //
    /// Targets the SkelAnimation prims used for animation overrides. 
    /// The index of an animation source within this relationship dictates the 
    /// value an instance must specify in the \em skel:animationSourceIndices 
    /// attribute to apply that specific animation.
    ///
    USDSKEL_API
    UsdRelationship GetSourcesRel() const;

    /// See GetSourcesRel(), and also 
    /// \ref Usd_Create_Or_Get_Property for when to use Get vs Create
    USDSKEL_API
    UsdRelationship CreateSourcesRel() const;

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
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif
