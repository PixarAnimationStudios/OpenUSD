
//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
#ifndef PXR_IMAGING_HDSI_PURPOSE_FILTERING_SCENE_INDEX_H
#define PXR_IMAGING_HDSI_PURPOSE_FILTERING_SCENE_INDEX_H

#include "pxr/pxr.h"

#include "pxr/imaging/hd/filteringSceneIndex.h"
#include "pxr/imaging/hdsi/api.h"

#include "pxr/usd/sdf/path.h"

#include "pxr/base/tf/token.h"
#include "pxr/base/vt/array.h"

#include <optional>
#include <unordered_map>

PXR_NAMESPACE_OPEN_SCOPE

#define HDSI_PURPOSE_FILTERING_SCENE_INDEX_TOKENS \
    (purposes)

TF_DECLARE_PUBLIC_TOKENS(HdsiPurposeFilteringSceneIndexTokens, HDSI_API,
                         HDSI_PURPOSE_FILTERING_SCENE_INDEX_TOKENS);

TF_DECLARE_WEAK_AND_REF_PTRS(HdsiPurposeFilteringSceneIndex);

/// Scene index that provides "prune-on-add" semantics for filtering 
/// prims based on their resolved (flattened) purpose.
/// Pruning decisions are made exactly once, at admission time (when an added
/// notice arrives).
/// The goal of this scene index is to minimize unnecessary work for renderers
/// by pruning prims early based on their purpose. Once a prim is admitted,
/// it will not be retroactively pruned.
/// Renderers are expected to perform render-time purpose filtering to ensure
/// that only prims with an accepted purpose are rendered.
/// 
/// See \ref sec_Admission_Semantics below for what this means for
/// \c SetPurposes() callers.
///
/// Pruned prims are not removed from the scene index; instead, they are given
/// an empty primType. This preserves hierarchy and allows children of pruned
/// prims to still exist, which is important because they may have a different
/// resolved purpose.
///
/// \section sec_Admission_Semantics Admission semantics
///
/// The operating mode of the scene index determines which purposes are
/// considered for pruning when processing added prim notices.
/// See \ref sec_Operating_Modes.
///
/// Once a prim is admitted (forwarded with a non-empty primType) it is
/// \em never retroactively pruned by a subsequent SetPurposes()
/// call. This avoids expensive renderer resyncs when users interactively
/// toggle purpose visibility; this choice in turn means that renderers are
/// responsible for render-time purpose filtering.
///
/// SetPurposes() only \em un-prunes: it re-adds prims that were previously
/// pruned but whose purpose is now accepted. Restricting the purpose set
/// (excluding more purposes) has no effect on prims that were already admitted.
///
/// \section sec_Operating_Modes Operating modes
///
/// This scene index operates in one of two modes:
///
/// **Hint mode** (the initial mode): The \p inputArgs container passed to
/// New() is queried via HdSceneIndexCreateArgsSchema for the
/// \c excludedPurposesHint field. If the field is present, prims whose
/// resolved purpose appears in the hint are pruned at admission time. If the
/// field is absent, no prims are pruned.
///
/// **Explicit mode**: Calling SetPurposes() exits hint mode and switches to
/// an accept-list: added notices for prims whose resolved purpose is in the
/// provided array are unaffected, while those not in the array are pruned.
/// An empty array disables filtering entirely (all purposes are accepted).
/// The \p inputArgs container may also seed this mode directly by supplying
/// the \c purposes key (HdsiPurposeFilteringSceneIndexTokens->purposes), in
/// which case the scene index starts in explicit mode at construction time.
/// 
/// \note
/// This scene index should be placed after an HdFlatteningSceneIndex instance
/// with a HdFlattenedPurposeDataSourceProvider so that purpose has already
/// been resolved through ancestor inheritance before this index queries it.
///
/// \section Historial (Hydra 1) notes
/// Hydra 1 refers to the USD purpose as "render tag".
/// Only HdRprim types have a render tag ( \c HdRprim::GetRenderTag).
/// Purpose filtering happens during the sync phase ( \c HdRprim::Sync ) based
/// on the render tags aggregated from the tasks ( \c HdTask::GetRenderTags ).
///
/// The USD "default" purpose maps to HdRenderTagTokens->geometry.
///
/// \section USD purpose inheritance
/// UsdGeomImageable introduces the \c purpose attribute. The inheritance rules
/// are as follows (from the "Rendering with USD" guide on OpenUSD):
/// 
/// "If a prim does not have an authored purpose but has an ancestor that may 
/// have an authored purpose, the rules about how the ancestor purpose is
/// inherited at render-time are as follows:
///  If a prim is not imageable or does not have an authored opinion about its
///  own purpose, then it will inherit the purpose of the closest imageable
///  ancestor with an authored purpose opinion.
///  If there are no imageable ancestors with an authored purpose opinion then
///  the prim uses its fallback purpose."
///
/// This behavior is provided by the \c HdFlattenedPurposeDataSourceProvider.
///
/// \sa HdRenderTagTokens
/// \sa HdSceneIndexCreateArgsSchema
///
class HdsiPurposeFilteringSceneIndex final
    : public HdSingleInputFilteringSceneIndexBase
{
public:
    /// \p The fields in \p inputArgs that this scene index consumes are:
    /// 1. \c excludedPurposesHint, a \c HdTokenArrayDataSource under
    ///    \c HdSceneIndexCreateArgsSchema::GetSchemaToken()) and
    /// 2. \c purposes, also a \c HdTokenArrayDataSource
    ///
    /// They dictate whether the initial operating mode of the scene index is
    /// in hint mode or explicit mode.
    HDSI_API
    static HdsiPurposeFilteringSceneIndexRefPtr
    New(HdSceneIndexBaseRefPtr const &inputSceneIndex,
        HdContainerDataSourceHandle const &inputArgs);

    /// Switch to explicit (accept-list) mode and update the set of accepted
    /// purposes.  Any currently-pruned prim whose purpose is now accepted is
    /// \em un-pruned: it is re-emitted as a \c _PrimsAdded notice with its
    /// actual primType restored.  An empty array accepts all purposes (no
    /// prims are pruned).  Once called, hint mode is no longer active.
    ///
    /// \note Per the admission semantics described above, this call can only
    /// \em un-prune.
    HDSI_API
    void SetPurposes(VtArray<TfToken> const &purposes);

    HDSI_API
    VtArray<TfToken> const &GetPurposes() const;

public: // HdSceneIndex overrides
    HDSI_API
    HdSceneIndexPrim GetPrim(const SdfPath &primPath) const override;
    HDSI_API
    SdfPathVector GetChildPrimPaths(const SdfPath &primPath) const override;

protected: // HdSingleInputFilteringSceneIndexBase overrides
    HDSI_API
    void _PrimsAdded(
        const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::AddedPrimEntries &entries) override;
    HDSI_API
    void _PrimsRemoved(
        const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::RemovedPrimEntries &entries) override;
    HDSI_API
    void _PrimsDirtied(
        const HdSceneIndexBase &sender,
        const HdSceneIndexObserver::DirtiedPrimEntries &entries) override;

protected:
    HDSI_API
    HdsiPurposeFilteringSceneIndex(
        HdSceneIndexBaseRefPtr const &inputSceneIndex,
        HdContainerDataSourceHandle const &inputArgs);
    HDSI_API
    ~HdsiPurposeFilteringSceneIndex() override;

private:
    bool _IsFilteringActive() const;

    // nullopt = hint mode (purposes not provided at c'tor time and SetPurposes
    // has not been called).
    // [] = explicit empty = no filtering.
    // [...] = explicit accepted-purpose filter.
    std::optional<VtArray<TfToken>> _acceptedPurposes;

    // Purposes that should be pruned while in hint mode (nullopt 
    // _acceptedPurposes).
    VtArray<TfToken> _excludedPurposesHint;

    // Bimap tracking currently-pruned prims.
    //
    // Forward map: purpose -> set of pruned prim paths.  Used by SetPurposes
    // to avoid scene index traversal to un-prune prims whose purpose is newly
    /// accepted.
    using _PurposeToPrunedPaths =
        std::unordered_map<TfToken, SdfPathSet, TfToken::HashFunctor>;
    _PurposeToPrunedPaths _purposeToPrunedPaths;

    // Inverse map: path -> purpose. Used by GetPrim to avoid a data source
    // query for the is-pruned check and by _PrimsDirtied to determine whether
    // a pruned prim should be re-added.
    using _PrunedPathToPurpose =
        std::unordered_map<SdfPath, TfToken, SdfPath::Hash>;
    _PrunedPathToPurpose _prunedPathToPurpose;
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif
