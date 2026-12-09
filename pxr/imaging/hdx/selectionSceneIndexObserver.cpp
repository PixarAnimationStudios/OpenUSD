//
// Copyright 2022 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/hdx/selectionSceneIndexObserver.h"

#include "pxr/imaging/hd/dataSourceTypeDefs.h"
#include "pxr/imaging/hd/geomSubsetSchema.h"
#include "pxr/imaging/hd/instanceSchema.h"
#include "pxr/imaging/hd/instancedBySchema.h"
#include "pxr/imaging/hd/instanceIndicesSchema.h"
#include "pxr/imaging/hd/instancerTopologySchema.h"
#include "pxr/imaging/hd/sceneIndex.h"
#include "pxr/imaging/hd/sceneIndexPrimView.h"
#include "pxr/imaging/hd/selectionSchema.h"
#include "pxr/imaging/hd/selectionsSchema.h"
#include "pxr/imaging/hd/tokens.h"
#include "pxr/base/work/loops.h"

#include "pxr/base/trace/trace.h"

#include <algorithm>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>

PXR_NAMESPACE_OPEN_SCOPE

namespace
{

//
// If we have nested instancers we obtain an instance id for
// each level. For HdSelection::AddInstance, we encode this sequence
// of nested instance ids in a single integer.
//
// For example, assume we selected
//     the instances with ids 5 and 6 of 10 in the outermost instancer
//     the instance with id 3 of 12 in the next instancer
//     the instances with ids 7 and 8 of 15 in the innermost instancer.
// So in total, we have 2 * 1 * 2 = 4 nested instances selected. The
// corresponding encoded nested instance ids are:
//
//  [ (5 * 12 + 3) * 15 + 7,
//    (5 * 12 + 3) * 15 + 8,
//    (6 * 12 + 3) * 15 + 7,
//    (6 * 12 + 3) * 15 + 8 ].
//
class _EncodedNestedInstanceIds
{
public:
    // Given selected instance ids for the next inner level
    // of instancing and the number of instances at that level,
    // compute the new encoded nested instance ids.
    //
    _EncodedNestedInstanceIds
    AppendInnerInstanceIds(
        const VtIntArray &instanceIds,
        const int numInstances) const
    {
        _EncodedNestedInstanceIds result;
        if (_ids) {
            const size_t n = _ids->size();
            const size_t m = instanceIds.size();

            result._ids = VtIntArray(n * m);

            VtIntArray &resultIds = *result._ids;

            for (size_t i = 0; i < n; i++) {
                const int b = numInstances * (*_ids)[i];
                for (size_t j = 0; j < m; j++) {
                    resultIds[i * m + j] = b + instanceIds[j];
                }
            }
        } else {
            result._ids = instanceIds;
        }
        return result;
    }

    // The encoded nested instance ids.
    //
    // std::nullopt for a prim that has no instancers.
    //
    const std::optional<VtIntArray> &GetIds() const {
        return _ids;
    }

private:
    std::optional<VtIntArray> _ids;
};

// [0, 1, ..., n - 1]
//
VtIntArray
_Range(const int n)
{
    VtIntArray result(n);
    std::iota(result.begin(), result.end(), 0);
    return result;
}

void
_AddPrimToSelection(
    const SdfPath &primPath,
    const _EncodedNestedInstanceIds &encodedNestedInstanceIds,
    const HdSelection::HighlightMode mode,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{
    if (encodedNestedInstanceIds.GetIds()) {
        // HdSelection::AddInstance expects nested instance ids.
        // See explanation for _EncodedNestedInstanceIds.
        //
        // For HdSelection::AddInstance, nothing is everything.
        // That is, passing an empty array selects all instances.
        // This is not what we intend here. An empty array can result from
        // the user selecting an instance proxy path to an invisible
        // instance.
        if (!encodedNestedInstanceIds.GetIds()->empty()) {
            std::unique_lock lock(resultMutex);

            result->AddInstance(
                mode,
                primPath,
                *encodedNestedInstanceIds.GetIds());
        }
    } else {
        std::unique_lock lock(resultMutex);

        result->AddRprim(
            mode,
            primPath);
    }
}
    
}

static bool
_AddToSelection(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &primPath,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex);

HdxSelectionSceneIndexObserver::HdxSelectionSceneIndexObserver()
 : _version(0)
 , _selection(std::make_shared<HdSelection>())
{
}

static
void
_PopulateFromSceneIndex(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &path,
    HdSelectionSharedPtr const &result,
    SdfPathSet * const primsWithSelectionsSchema,
    std::mutex &resultMutex)
{
    TRACE_FUNCTION();

    if (_AddToSelection(sceneIndex, path, result, resultMutex)) {
        std::unique_lock lock(resultMutex);
        primsWithSelectionsSchema->insert(path);
    }
    const SdfPathVector childPaths = sceneIndex->GetChildPrimPaths(path);
    if (!childPaths.empty()) {
        WorkParallelForEach(
            childPaths.begin(), childPaths.end(),
            [&](SdfPath const& childPath) {
                _PopulateFromSceneIndex(
                    sceneIndex, childPath, result, primsWithSelectionsSchema,
                    resultMutex);
            });
    }
}

void
HdxSelectionSceneIndexObserver::SetSceneIndex(
    HdSceneIndexBaseRefPtr const &sceneIndex)
{
    TRACE_FUNCTION();

    if (sceneIndex == _sceneIndex) {
        return;
    }

    HdSceneIndexObserverPtr self(this);

    if (_sceneIndex) {
        _sceneIndex->RemoveObserver(self);
    }

    _sceneIndex = sceneIndex;
    _selection = std::make_shared<HdSelection>();
    _primsWithSelectionsSchema.clear();
    _dirtiedPrims.clear();

    if (_sceneIndex) {
        sceneIndex->AddObserver(self);
        std::mutex resultMutex;
        _PopulateFromSceneIndex(
            sceneIndex, SdfPath::AbsoluteRootPath(), _selection,
            &_primsWithSelectionsSchema, resultMutex);
    }
    
    _version++;
}

int
HdxSelectionSceneIndexObserver::GetVersion() const
{
    return _version;
}

HdSelectionSharedPtr
HdxSelectionSceneIndexObserver::GetSelection()
{
    if (!_dirtiedPrims.empty()) {
        _selection = _ComputeSelection();
    }

    return _selection;
}

//
// Returns the path of the prototype with the given index and the result
// of HdInstancerTopologySchema::ComputeInstanceIndicesForProto for it.
// The path is empty if there is no such prototype.
//
static
std::pair<SdfPath, VtIntArray>
_GetPrototypeAndInstanceIndices(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &instancerPath,
    const int prototypeIndex)
{
    TRACE_FUNCTION();

    const HdInstancerTopologySchema instancerTopologySchema =
        HdInstancerTopologySchema::GetFromParent(
            sceneIndex->GetPrim(instancerPath).dataSource);

    HdPathArrayDataSourceHandle const prototypesDs =
        instancerTopologySchema.GetPrototypes();
    if (!prototypesDs) {
        return {};
    }

    const VtArray<SdfPath> prototypes = prototypesDs->GetTypedValue(0.0f);
    if (prototypeIndex < 0 ||
        static_cast<size_t>(prototypeIndex) >= prototypes.size()) {
        return {};
    }

    const SdfPath &prototype = prototypes[prototypeIndex];

    return {
        prototype,
        instancerTopologySchema.ComputeInstanceIndicesForProto(prototype) };
}

//
// Calls HdInstancerTopologySchema::ComputeInstanceIndicesForProto
// using the instancer and prototype from the HdInstanceIndicesSchema.
//
static
VtIntArray
_GetInstanceIndicesForPrototype(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const HdInstanceIndicesSchema &instanceIndicesSchema)
{
    TRACE_FUNCTION();

    HdPathDataSourceHandle const instancerPathDs =
        instanceIndicesSchema.GetInstancer();
    if (!instancerPathDs) {
        return { };
    }
    const SdfPath instancerPath = instancerPathDs->GetTypedValue(0.0f);
    if (instancerPath.IsEmpty()) {
        return { };
    }

    HdIntDataSourceHandle const prototypeIndexDs =
        instanceIndicesSchema.GetPrototypeIndex();
    if (!prototypeIndexDs) {
        return { };
    }

    return _GetPrototypeAndInstanceIndices(
        sceneIndex,
        instancerPath,
        prototypeIndexDs->GetTypedValue(0.0f)).second;
}

//
// Instance indices from instance indices schema. 
//
static
VtIntArray
_GetSelectedInstanceIndices(
    const HdInstanceIndicesSchema &selectedInstanceIndicesSchema)
{
    HdIntArrayDataSourceHandle const dataSource =
        selectedInstanceIndicesSchema.GetInstanceIndices();
    if (!dataSource) {
        return {};
    }
    return dataSource->GetTypedValue(0.0f);
}

//
// Note: There are two ways to identify an instance by an integer.
//
// We say instance index if the index is into the arrays that
// are assigned to, for example, UsdGeom's PointInstancer.protoIndices,
// PointInstancer.positions, ... or instance-rate primvars of either
// UsdGeom's PointInstancer or the Hydra instancer.
//
// The HdInstancerTopologySchema::ComputeInstanceIndicesForProto
// returns the indices of the visible instances of a given prototype
// as a VtArray<int>.
//
// If we identify an instance as an index into the result of
// HdInstancerTopologySchema::ComputeInstanceIndicesForProto, we
// call it an instance id.
//
// This function converts from instance indices to instance ids.
// It also gives the number of instance ids, that is the number of
// visible instances of the given prototype.
//
static
std::pair<VtIntArray, int>
_GetSelectedInstanceIdsAndNumForPrototype(
    const VtIntArray &instanceIndicesForPrototype,
    const VtIntArray &selectedInstanceIndices)
{
    TRACE_FUNCTION();

    VtIntArray sorted(selectedInstanceIndices);
    std::sort(sorted.begin(), sorted.end());

    VtIntArray selectedInstanceIds;

    const size_t n = instanceIndicesForPrototype.size();
    for (size_t i = 0; i < n; i++) {
        if (std::binary_search(sorted.cbegin(), sorted.cend(),
                               instanceIndicesForPrototype[i])) {
            selectedInstanceIds.push_back(i);
        }
    }

    return { selectedInstanceIds, n };
}

//
// Convert data in schema to instance ids.
//
static
std::pair<VtIntArray, int>
_GetSelectedInstanceIdsAndNumForPrototype(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const HdInstanceIndicesSchema &selectedInstanceIndicesSchema)
{
    TRACE_FUNCTION();

    return
        _GetSelectedInstanceIdsAndNumForPrototype(
            _GetInstanceIndicesForPrototype(
                sceneIndex,
                selectedInstanceIndicesSchema),
            _GetSelectedInstanceIndices(
                selectedInstanceIndicesSchema));
}    

static
_EncodedNestedInstanceIds
_GetEncodedSelectedNestedInstanceIds(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const HdInstanceIndicesVectorSchema &selectedNestedInstanceIndices)
{
    TRACE_FUNCTION();

    _EncodedNestedInstanceIds encodedNestedInstanceIds;

    const size_t depth = selectedNestedInstanceIndices.GetNumElements();

    // Going from outermost to innermost instancer.

    // Continuing with the example from _EncodedNestedInstanceIds,
    // the numbers after the
    // first iteration:
    // [5, 6],
    // second iteration:
    // [5 * 12 + 3, 6 * 12 + 3]
    // third iteration:
    // the final result given in that example.

    for (size_t d = 0; d < depth; d++) {
 
        auto [ selectedInstanceIdsForPrototype, num ] =
            _GetSelectedInstanceIdsAndNumForPrototype(
                sceneIndex,
                selectedNestedInstanceIndices.GetElement(d));

        encodedNestedInstanceIds =
            encodedNestedInstanceIds.AppendInnerInstanceIds(
                selectedInstanceIdsForPrototype, num);
    }

    return encodedNestedInstanceIds;
}

// If the prim at path is the root of a prototype of an instancer
// (that is the prim's instancedBy:prototypeRoots contains the prim
// itself), return the number of instances of the prototype.
//
// Returns 0 if the instancer has instance locations (the instances are
// selected through the prims at the instance locations instead).
//
// Returns std::nullopt if the prim is not a prototype root.
//
static
std::optional<int>
_GetNumInstancesIfPrototypeRoot(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &primPath,
    HdContainerDataSourceHandle const &primSource)
{
    const HdInstancedBySchema instancedBySchema =
        HdInstancedBySchema::GetFromParent(primSource);
    HdPathArrayDataSourceHandle const instancersDs =
        instancedBySchema.GetPaths();
    HdPathArrayDataSourceHandle const prototypeRootsDs =
        instancedBySchema.GetPrototypeRoots();
    if (!instancersDs || !prototypeRootsDs) {
        return std::nullopt;
    }

    const VtArray<SdfPath> prototypeRoots =
        prototypeRootsDs->GetTypedValue(0.0f);
    if (prototypeRoots.empty()) {
        return std::nullopt;
    }
    if (prototypeRoots[0] != primPath) {
        return std::nullopt;
    }

    const VtArray<SdfPath> instancers = instancersDs->GetTypedValue(0.0f);
    if (instancers.empty()) {
        return std::nullopt;
    }
    // TODO: In the future, we need to support multiple instancers
    // in the instanced by schema.
    const SdfPath &instancer = instancers[0];

    const HdInstancerTopologySchema instancerTopologySchema =
        HdInstancerTopologySchema::GetFromParent(
            sceneIndex->GetPrim(instancer).dataSource);

    if (instancerTopologySchema.GetInstanceLocations()) {
        return 0;
    }

    return
        instancerTopologySchema.ComputeInstanceIndicesForProto(primPath).size();
}

static
void
_ExpandAndAddToSelection(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &primPath,
    const _EncodedNestedInstanceIds &encodedNestedInstanceIds,
    const HdSelection::HighlightMode mode,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex);

// Add all instances of all prototypes of the given instancer to result.
//
// If the instancer has instance locations (e.g., an instancer realizing
// native instances), nothing is added: the instances are selected through
// the prims at the instance locations.
//
// See EncodedNestedInstanceIds for encodedNestedInstanceIds.
//
static
void
_ProcessInstancer(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    HdContainerDataSourceHandle const &instancerSource,
    const _EncodedNestedInstanceIds &encodedNestedInstanceIds,
    const HdSelection::HighlightMode mode,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{
    const HdInstancerTopologySchema schema =
        HdInstancerTopologySchema::GetFromParent(instancerSource);
    if (schema.GetInstanceLocations()) {
        return;
    }

    HdPathArrayDataSourceHandle const prototypesDs = schema.GetPrototypes();
    if (!prototypesDs) {
        return;
    }

    const VtArray<SdfPath> prototypes = prototypesDs->GetTypedValue(0.0f);
    for (const SdfPath &prototype : prototypes) {
        const int numInstances =
            schema.ComputeInstanceIndicesForProto(prototype).size();
        if (numInstances > 0) {
            _ExpandAndAddToSelection(
                sceneIndex,
                prototype,
                encodedNestedInstanceIds.AppendInnerInstanceIds(
                    _Range(numInstances),
                    numInstances),
                mode,
                result,
                resultMutex);
        }
    }
}

// Add prim at path and its namespace descendants to result.
//
// If a descendant is an instancer without instance locations (e.g., a
// point instancer), all instances of all its prototypes are added.
// If a descendant is an instance (e.g., a native instance), the
// respective instance of the prototype is added.
// If a descendant is a prototype root of an instancer without instance
// locations, all instances of the prototype are added. Other prototype
// roots are skipped.
//
// See EncodedNestedInstanceIds for encodedNestedInstanceIds.
//
static
void
_ExpandAndAddToSelection(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &primPath,
    const _EncodedNestedInstanceIds &encodedNestedInstanceIds,
    const HdSelection::HighlightMode mode,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{
    TRACE_FUNCTION();

    using InstancerAndPrototypeIndex = std::pair<SdfPath, int>;

    // Instance indices of the instances we encountered during traversal
    // aggregated by instancer and prototype index.
    std::map<InstancerAndPrototypeIndex, VtIntArray>
        instancerAndPrototypeIndexToInstanceIndices;

    HdSceneIndexPrimView view(sceneIndex, primPath);
    for (auto it = view.begin(); it != view.end(); ++it) {
        const SdfPath &descendantPath = *it;
        const HdSceneIndexPrim prim = sceneIndex->GetPrim(descendantPath);

        // Check whether we hit the root of a prototype of an instancer
        // (e.g., a prototype of a point instancer which is not necessarily
        // a namespace descendant of the point instancer).
        //
        // Note that we do not check primPath itself: if we got here
        // through an instancer or an instance, encodedNestedInstanceIds
        // already contains the instance ids for this instancer.
        // Similarly, if the selection was authored on the prototype root,
        // its nestedInstanceIndices include the instance indices.
        //
        // Note that this check needs to happen before the instance check
        // below since a prototype root can also be an instance (e.g., a
        // point instancer prototype that is a native instance).
        //
        // Prototype roots of instancers with instance locations (or
        // prototypes without any instances) are skipped: the former are
        // selected through the prims at the instance locations (see
        // HdSelectionSchema::GetIncludeNamespaceDescendants).
        if (descendantPath != primPath) {
            if (const std::optional<int> numInstances =
                    _GetNumInstancesIfPrototypeRoot(
                        sceneIndex, descendantPath, prim.dataSource)) {
                if (*numInstances > 0) {
                    _ExpandAndAddToSelection(
                        sceneIndex,
                        descendantPath,
                        encodedNestedInstanceIds.AppendInnerInstanceIds(
                            _Range(*numInstances),
                            *numInstances),
                        mode,
                        result,
                        resultMutex);
                }
                it.SkipDescendants();
                continue;
            }
        }

        if (prim.primType == HdPrimTypeTokens->instancer) {
            _ProcessInstancer(
                sceneIndex,
                prim.dataSource,
                encodedNestedInstanceIds,
                mode,
                result,
                resultMutex);
            // Note that the prototypes of the instancer are typically
            // namespace descendants of the instancer. We skip them since
            // they need to be selected with the appropriate instance ids.
            it.SkipDescendants();
            continue;
        }
        if (const HdInstanceSchema schema =
                HdInstanceSchema::GetFromParent(prim.dataSource)) {
            const HdPathDataSourceHandle instancerDs =
                schema.GetInstancer();
            const HdIntDataSourceHandle prototypeIndexDs =
                schema.GetPrototypeIndex();
            const HdIntDataSourceHandle instanceIndexDs =
                schema.GetInstanceIndex();
            if (instancerDs && prototypeIndexDs && instanceIndexDs) {
                const SdfPath instancer = instancerDs->GetTypedValue(0.0f);
                const int prototypeIndex =
                    prototypeIndexDs->GetTypedValue(0.0f);
                const int instanceIndex = instanceIndexDs->GetTypedValue(0.0f);

                instancerAndPrototypeIndexToInstanceIndices[
                    { instancer, prototypeIndex }].push_back(instanceIndex);
            }
        }

        if (HdPrimTypeIsGprim(prim.primType)) {
            _AddPrimToSelection(
                descendantPath,
                encodedNestedInstanceIds,
                mode,
                result,
                resultMutex);
        }
    }

    for (const auto &[instancerAndPrototypeIndex, instanceIndices] :
             instancerAndPrototypeIndexToInstanceIndices) {
        const auto &[instancer, prototypeIndex] = instancerAndPrototypeIndex;

        const auto [prototype, instanceIndicesForPrototype] =
            _GetPrototypeAndInstanceIndices(
                sceneIndex, instancer, prototypeIndex);
        if (prototype.IsEmpty()) {
            continue;
        }

        const auto [selectedInstanceIds, num] =
            _GetSelectedInstanceIdsAndNumForPrototype(
                instanceIndicesForPrototype, instanceIndices);

        _ExpandAndAddToSelection(
            sceneIndex,
            prototype,
            encodedNestedInstanceIds.AppendInnerInstanceIds(
                selectedInstanceIds, num),
            mode,
            result,
            resultMutex);
    }
}

// Convert the style token from HdSelectionSchema to HdSelection's
// highlight mode.
static
HdSelection::HighlightMode
_GetHighlightMode(const HdSelectionSchema &selectionSchema)
{
    if (HdTokenDataSourceHandle const ds = selectionSchema.GetStyle()) {
        const TfToken style = ds->GetTypedValue(0.0f);
        if (style == HdSelectionSchemaTokens->locate) {
            return HdSelection::HighlightModeLocate;
        }
    }
    return HdSelection::HighlightModeSelect;
}

// Add the faces, curves or points given by the geom subset of the prim
// at path to result.
//
// Note that HdSelection does not support selecting subprims per instance.
// Thus, the subset is added to all instances of the prim.
static
void
_AddGeomSubsetToSelection(
    const SdfPath &primPath,
    const HdSelectionSchema &selectionSchema,
    const HdGeomSubsetSchema &geomSubsetSchema,
    const _EncodedNestedInstanceIds &encodedNestedInstanceIds,
    const HdSelection::HighlightMode mode,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{
    // An empty array can result from the user selecting an instance proxy
    // path to an invisible instance. See _AddPrimToSelection.
    if (encodedNestedInstanceIds.GetIds() &&
        encodedNestedInstanceIds.GetIds()->empty()) {
        return;
    }

    HdTokenDataSourceHandle const typeDs = geomSubsetSchema.GetType();
    if (!typeDs) {
        return;
    }
    HdIntArrayDataSourceHandle const indicesDs = geomSubsetSchema.GetIndices();
    if (!indicesDs) {
        return;
    }

    const TfToken type = typeDs->GetTypedValue(0.0f);
    const VtIntArray indices = indicesDs->GetTypedValue(0.0f);

    if (type == HdGeomSubsetSchemaTokens->typeFaceSet) {
        std::unique_lock lock(resultMutex);
        result->AddElements(mode, primPath, indices);
    } else if (type == HdGeomSubsetSchemaTokens->typeCurveSet) {
        std::unique_lock lock(resultMutex);
        result->AddEdges(mode, primPath, indices);
    } else if (type == HdGeomSubsetSchemaTokens->typePointSet) {
        std::unique_lock lock(resultMutex);
        if (HdVec4fDataSourceHandle const pointColorDs =
               selectionSchema.GetPointColor()) {
            result->AddPoints(
                mode, primPath, indices, pointColorDs->GetTypedValue(0.0f));
        } else {
            result->AddPoints(mode, primPath, indices);
        }
    }
}

// Given one of the data source under the selections locator
// for the prim at path in the scene index, process it and add
// to result.
static
void
_AddToSelection(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &primPath,
    const HdSelectionSchema &selectionSchema,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{
    TRACE_FUNCTION();

    const HdSelection::HighlightMode mode = _GetHighlightMode(selectionSchema);

    // Retrieve instancing information.
    const _EncodedNestedInstanceIds encodedNestedInstanceIds =
        _GetEncodedSelectedNestedInstanceIds(
            sceneIndex,
            selectionSchema.GetNestedInstanceIndices());

    // If a geom subset is given, only the subset of this prim is selected.
    // includeNamespaceDescendants is ignored in this case since the
    // indices of the subset are specific to this prim.
    if (const HdGeomSubsetSchema geomSubsetSchema =
            selectionSchema.GetGeomSubset()) {
        _AddGeomSubsetToSelection(
            primPath,
            selectionSchema,
            geomSubsetSchema,
            encodedNestedInstanceIds,
            mode,
            result,
            resultMutex);
        return;
    }

    HdBoolDataSourceHandle const includeNamespaceDescendantsDs =
        selectionSchema.GetIncludeNamespaceDescendants();
    if (includeNamespaceDescendantsDs &&
        includeNamespaceDescendantsDs->GetTypedValue(0.0f)) {
        _ExpandAndAddToSelection(
            sceneIndex,
            primPath,
            encodedNestedInstanceIds,
            mode,
            result,
            resultMutex);
    } else {
        _AddPrimToSelection(
            primPath,
            encodedNestedInstanceIds,
            mode,
            result,
            resultMutex);
    }
}

// Query prim at path in scene index for selections data source
// and add to result.
//
// Returns true if the prim has a selections data source.
static
bool
_AddToSelection(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &primPath,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{
    TRACE_FUNCTION();

    const HdSelectionsSchema selectionsSchema =
        HdSelectionsSchema::GetFromParent(
            sceneIndex->GetPrim(primPath).dataSource);
    if (!selectionsSchema) {
        return false;
    }

    {
        TRACE_FUNCTION_SCOPE("Resolving selection schema");

        const size_t n = selectionsSchema.GetNumElements();
        for (size_t i = 0; i < n; ++i) {
            const HdSelectionSchema selectionSchema =
                selectionsSchema.GetElement(i);
            _AddToSelection(
                sceneIndex,
                primPath,
                selectionSchema,
                result,
                resultMutex);
        }
    }

    return true;
}

HdSelectionSharedPtr
HdxSelectionSceneIndexObserver::_ComputeSelection()
{
    TRACE_FUNCTION();

    HdSelectionSharedPtr const result = std::make_shared<HdSelection>();

    if (!_sceneIndex) {
        return result;
    }

    // Note that we cannot use _selection->GetAllSelectedPrimPaths() here:
    // if a prim's selection has includeNamespaceDescendants, the paths in
    // _selection are the paths of the descendants rather than the path of
    // the prim with the selections data source.
    _dirtiedPrims.insert(
        _primsWithSelectionsSchema.begin(), _primsWithSelectionsSchema.end());
    _primsWithSelectionsSchema.clear();

    if (!_dirtiedPrims.empty()) {
        TRACE_FUNCTION_SCOPE("Query prims for selection");
        
        std::mutex resultMutex;

        // On comparison with using WorkParallelForN with both a path set and
        // path vector, WorkParallelForEach seems to perform best even though
        // each worker thread processes just one element at a time, rather than
        // a range.
        //
        WorkParallelForEach(
            _dirtiedPrims.begin(), _dirtiedPrims.end(),
            [&](SdfPath const& path) {
                if (_AddToSelection(_sceneIndex, path, result, resultMutex)) {
                    std::unique_lock lock(resultMutex);
                    _primsWithSelectionsSchema.insert(path);
                }
            });

        _dirtiedPrims.clear();
    }

    return result;
}

void
HdxSelectionSceneIndexObserver::PrimsAdded(
    const HdSceneIndexBase &sender,
    const AddedPrimEntries &entries)
{
    TRACE_FUNCTION();

    if (entries.empty()) {
        return;
    }

    ++_version;

    for (const AddedPrimEntry &entry : entries) {
        _dirtiedPrims.insert(entry.primPath);
    }
}

void
HdxSelectionSceneIndexObserver::PrimsDirtied(
    const HdSceneIndexBase &sender,
    const DirtiedPrimEntries &entries)
{
    TRACE_FUNCTION();

    for (const DirtiedPrimEntry &entry : entries) {
        if (entry.dirtyLocators.Contains(
                HdSelectionsSchema::GetDefaultLocator())) {
            ++_version;
            _dirtiedPrims.insert(entry.primPath);
        }
    }
}

void
HdxSelectionSceneIndexObserver::PrimsRemoved(
    const HdSceneIndexBase &sender,
    const RemovedPrimEntries &entries)
{
    if (entries.empty()) {
        return;
    }

    ++_version;

    // A removed prim might be a namespace descendant of a prim whose
    // selection has includeNamespaceDescendants. Mark the selection as dirty
    // so that it gets recomputed (_ComputeSelection re-queries all prims
    // in _primsWithSelectionsSchema).
    if (!_primsWithSelectionsSchema.empty()) {
        for (const RemovedPrimEntry &entry : entries) {
            _dirtiedPrims.insert(entry.primPath);
        }
    }
}

void
HdxSelectionSceneIndexObserver::PrimsRenamed(
        const HdSceneIndexBase &sender,
        const RenamedPrimEntries &entries)
{
    ConvertPrimsRenamedToRemovedAndAdded(sender, entries, this);
}

PXR_NAMESPACE_CLOSE_SCOPE
