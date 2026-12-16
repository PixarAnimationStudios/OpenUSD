//
// Copyright 2022 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_USD_IMAGING_USD_IMAGING_PI_PROTOTYPE_SCENE_INDEX_H
#define PXR_USD_IMAGING_USD_IMAGING_PI_PROTOTYPE_SCENE_INDEX_H

#include "pxr/pxr.h"

#include "pxr/imaging/hd/filteringSceneIndex.h"

#include <optional>
#include <unordered_map>

PXR_NAMESPACE_OPEN_SCOPE

TF_DECLARE_REF_PTRS(UsdImaging_PiPrototypeSceneIndex);

/// \class UsdImaging_PiPrototypeSceneIndex
///
/// A scene index that prepares all prims under a given prototype root
/// to be instanced by the given point instancer. It is supposed to be
/// preceeded by a UsdImagingRerootingSceneIndex and is used by the
/// prototype propagating scene index.
///
/// It forces an empty type on prims that are under an instancer within
/// the prototype. It also forces an empty type on undefined prims (that
/// is, USD "over" or "class" prims) within the prototype and on all
/// their descendants.
///
/// It also adds an instanced by data source to all prims within the
/// prototype whose type has not been forced to empty. It also adds
/// xform:resetXformStack to the prototype root.
///
/// Examples:
///
/// Assume that UsdImaging_PiPrototypeSceneIndexRefPtr is called with
/// the following arguments:
///      inputSceneIndex = UsdImagingRerootingSceneIndex(
///              UsdImagingStageSceneIndex with the below USD stage
///              prototypeRoot, prototypeRoot)
///      instancer = "/MyInstancer",
///      prototypeRoot = "/Prototypes/Prototype"
///
/// on the following stage:
///
/// over "MyPrototypes"
/// {
///    def Xform "MyPrototype"
///    {
///        def Sphere "MySphere"
///        {
///        }
///        def PointInstancer "MyNestedInstancer"
///        {
///            rel prototypes = [
///                </MyPrototypes/MyPrototype/MyNestedInstancer/MyNestedPrototypes/MyNestedPrototype>,
///            ]
///            def Xform "MyNestedPrototypes"
///            {
///                def Xform "MyNestedPrototype"
///                {
///                }
///            }
///        }
///        over "MyOver"
///        {
///            def "MyOtherPrototype"
///            {
///            }
///        }
///    }
/// }
///
/// This scene index will change the prim types and data sources as follows:
///
/// /MyPrototypes:
///     primType: "" # by re-rooting scene index
///     dataSource: nullptr # by re-rooting scene index
/// /MyPrototypes/MyProtoype:
///     primType: unchanged
///     dataSource:
///         setting
///             xform:resetXformStack = true # make all xforms relative
///                                          # to prototype root
///             instancedBy:prototypeRoot = /MyPrototypes/MyPrototype
///             instancedBy:instancedBy = /MyInstancer
/// /MyPrototypes/MyPrototype/MySphere and
/// /MyPrototypes/MyPrototype/MyInstancer
///     primType: unchanged
///     dataSource:
///         setting
///             instancedBy:prototypeRoot = /MyPrototypes/MyPrototype
///             instancedBy:instancedBy = /MyInstancer
/// /MyPrototypes/MyPrototype/MyNestedPrototypes
///     primType: "" # Prims under a point instancer are not drawn unless
///                  # they are targeted by a point instancer's prototypes
///                  # relationship.
///     dataSource: unchanged # So that inherited values such as the
///                           # material binding are seen by a prims inserted
///                           # under this prim later. E.g. from a copy of
///                           # MyNestedPrototype inserted by the propagating
///                           # scene index for MyNestedInstancer.
/// /MyPrototypes/MyPrototype/MyNestedPrototypes/MyNestedPrototype
///     primType: "" # The prims in MyNestedPrototypes will be drawn by
///                  # inserting another copy.
///     dataSource: unchanged
/// /MyPrototypes/MyOver
///     primType: "" # Over and class prims are not drawn.
///     dataSource: unchanged
/// /MyPrototypes/MyOver/MyOtherPrototype
///     primType: "" # Descendants of over and class prims are not drawn
///                  # unless targeted by a point instancer's prototype
///                  # relationship.
///                  # In that case, a copy of MyOtherPrototype would be
///                  # inserted by the propagating scene index.
///     dataSource: unchanged.
///
class UsdImaging_PiPrototypeSceneIndex final
                                : public HdSingleInputFilteringSceneIndexBase
{
public:
    static UsdImaging_PiPrototypeSceneIndexRefPtr New(
        HdSceneIndexBaseRefPtr const &inputSceneIndex,
        const SdfPath &instancer,
        const SdfPath &prototypeRoot);

    HdSceneIndexPrim GetPrim(const SdfPath &primPath) const override;

    SdfPathVector GetChildPrimPaths(const SdfPath &primPath) const override;

protected:
    UsdImaging_PiPrototypeSceneIndex(
        HdSceneIndexBaseRefPtr const &inputSceneIndex,
        const SdfPath &instancer,
        const SdfPath &prototypeRoot);

    void _PrimsAdded(
        const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::AddedPrimEntries &entries) override;

    void _PrimsDirtied(
        const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::DirtiedPrimEntries &entries) override;

    void _PrimsRemoved(
        const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::RemovedPrimEntries &entries) override;

    void _Populate();

    // Whether the prim at the given path is an undefined prim or a
    // descendant of an instancer or undefined prim within the prototype.
    bool _IsUnrenderable(const SdfPath &path) const;

    const SdfPath _instancer;
    const SdfPath _prototypeRoot;

    enum class _PrimTag {
        // Instancers make their strict descendants unrenderable.
        Instancer,
        // Undefined prims (whose specifier is not def) make themselves
        // and their descendants unrenderable.
        Undefined 
    };

    // Instancers and undefined prims within the prototype.
    // Note that this does not include instancers or undefined prims nested
    // under another instancer or undefined prim.
    using _PathToPrimTag =
        std::unordered_map<SdfPath, _PrimTag, SdfPath::Hash>;
    _PathToPrimTag _pathToPrimTagMap;

    static std::optional<_PrimTag> _ComputePrimTag(
        const HdSceneIndexPrim &prim);
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif
