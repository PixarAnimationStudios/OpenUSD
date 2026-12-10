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
#include "pxr/imaging/hd/meshSchema.h"
#include "pxr/imaging/hd/meshTopology.h"
#include "pxr/imaging/hd/meshUtil.h"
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

constexpr size_t _grainSize = 32;

template <typename Fn>
void _WorkParallelForNWithThreshold(
    const size_t n,
    Fn &&fn)
{
    if (n < _grainSize) {
        WorkSerialForN(n, std::forward<Fn>(fn));
    } else {
        WorkParallelForN(n, std::forward<Fn>(fn), _grainSize);
    }
}

template <typename Visitor>
void
_TraverseDescendants(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &path,
    Visitor &&visitor)
{
    std::vector<SdfPath> pendingPaths = { path };

    while (!pendingPaths.empty()) {

        const size_t n = pendingPaths.size();

        std::vector<std::vector<SdfPath>> newNestedPendingPaths;
        newNestedPendingPaths.resize(n);
        std::atomic<int> numNewPendingPaths = 0;

        _WorkParallelForNWithThreshold(
            n,
            [&](const size_t begin, const size_t end) {
                for (size_t i = begin; i < end; i++) {
                    const SdfPath &pendingPath = pendingPaths[i];
                    if (visitor(pendingPath)) {
                        std::vector<SdfPath> &newPendingPaths =
                            newNestedPendingPaths[i];
                        newPendingPaths =
                            sceneIndex->GetChildPrimPaths(pendingPath);
                        numNewPendingPaths += newPendingPaths.size();
                    }
                }
            });

        pendingPaths.clear();
        pendingPaths.reserve(numNewPendingPaths);

        for (const std::vector<SdfPath> &newPendingPaths :
                 newNestedPendingPaths) {
            pendingPaths.insert(
                pendingPaths.end(),
                newPendingPaths.begin(), newPendingPaths.end());
        }
    }
}

//
// Identify instances by the index into the arrays that are assigned to, for
// example, UsdGeom's PointInstancer.protoIndices, PointInstancer.positions,
// ... or instance-rate primvars of either UsdGeom's PointInstancer or the
// Hydra instancer.
//
struct _InstanceIndicesWithinInstancer
{
    VtIntArray indices;
};

//
// Identify instances by the index into the result of
// HdInstancerTopologySchema::ComputeInstanceIndicesForProto.
//
struct _InstanceIndicesWithinPrototype
{
    VtIntArray indices;
    // Total number of visible instances of the prototype.
    int numInstances;
};

//
// Information about a instancer and prototype pair necessary to convert
// between the above instance indices.
//
struct _InstancerPrototypeInfo
{
    SdfPath prototype;
    _InstanceIndicesWithinInstancer instanceIndicesForPrototype;
};

//
// If we have nested instancers, we obtain an instance index for each level
// (using the _InstanceIndicesWithinPrototype semantics).
// For HdSelection::AddInstance, we encode this sequence of nested instance
// indices in a single integer.
//
// For example, assume we selected
//     the instances with indices 5 and 6 of 10 in the outermost instancer
//     the instance with index 3 of 12 in the next instancer
//     the instances with indices 7 and 8 of 15 in the innermost instancer.
// So in total, we have 2 * 1 * 2 = 4 nested instances selected. The
// corresponding encoded nested instance indices are:
//
//  [ (5 * 12 + 3) * 15 + 7,
//    (5 * 12 + 3) * 15 + 8,
//    (6 * 12 + 3) * 15 + 7,
//    (6 * 12 + 3) * 15 + 8 ].
//
class _EncodedNestedInstanceIndices
{
public:
    // Given selected instance indices (and the number of instances) for the
    // next inner level of instancing, compute the new encoded nested
    // instance indices.
    //
    _EncodedNestedInstanceIndices
    AppendInnerInstanceIndices(
        const _InstanceIndicesWithinPrototype &instanceIndices) const
    {
        TRACE_FUNCTION();

        const VtIntArray &indices = instanceIndices.indices;
        const int numInstances = instanceIndices.numInstances;

        _EncodedNestedInstanceIndices result;
        if (_indices) {
            const size_t n = _indices->size();
            const size_t m = indices.size();

            result._indices = VtIntArray(n * m);

            VtIntArray &resultIndices = *result._indices;

            for (size_t i = 0; i < n; i++) {
                const int b = numInstances * (*_indices)[i];
                for (size_t j = 0; j < m; j++) {
                    resultIndices[i * m + j] = b + indices[j];
                }
            }
        } else {
            result._indices = indices;
        }
        return result;
    }

    // The encoded nested instance indices.
    //
    // std::nullopt for a prim that has no instancers.
    //
    const std::optional<VtIntArray> &GetIndices() const {
        return _indices;
    }

private:
    std::optional<VtIntArray> _indices;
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
    const _EncodedNestedInstanceIndices &encodedNestedInstanceIndices,
    const HdSelection::HighlightMode mode,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{

    TRACE_FUNCTION();

    if (encodedNestedInstanceIndices.GetIndices()) {
        // HdSelection::AddInstance expects encoded nested instance indices.
        // See explanation for _EncodedNestedInstanceIndices.
        //
        // For HdSelection::AddInstance, nothing is everything.
        // That is, passing an empty array selects all instances.
        // This is not what we intend here. An empty array can result from
        // the user selecting an instance proxy path to an invisible
        // instance.
        if (!encodedNestedInstanceIndices.GetIndices()->empty()) {
            std::unique_lock lock(resultMutex);

            result->AddInstance(
                mode,
                primPath,
                *encodedNestedInstanceIndices.GetIndices());
        }
    } else {
        std::unique_lock lock(resultMutex);

        result->AddRprim(
            mode,
            primPath);
    }
}

template<typename T>
T
_GetWithDefault(typename HdTypedSampledDataSource<T>::Handle const &ds)
{
    if (!ds) {
        return T();
    }
    return ds->GetTypedValue(0.0f);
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
_InstancerPrototypeInfo
_GetInstancerPrototypeInfo(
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
        { instancerTopologySchema.ComputeInstanceIndicesForProto(prototype) } };
}

//
// Same as above but using the instancer and prototype index from the
// HdInstanceIndicesSchema.
//
static
_InstancerPrototypeInfo
_GetInstancerPrototypeInfo(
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

    return _GetInstancerPrototypeInfo(
        sceneIndex,
        instancerPath,
        prototypeIndexDs->GetTypedValue(0.0f));
}

// This function converts from instance indices within instancer to
// instance indices within prototype.
// It also gives the number of instance indices within prototype, that is
// the number of visible instances of the given prototype.
//
static
_InstanceIndicesWithinPrototype
_ConvertInstanceIndices(
    const _InstancerPrototypeInfo &instancerPrototypeInfo,
    const _InstanceIndicesWithinInstancer &instanceIndices)
{
    TRACE_FUNCTION();

    const _InstanceIndicesWithinInstancer &instanceIndicesForPrototype =
        instancerPrototypeInfo.instanceIndicesForPrototype;
    const VtIntArray &all = instanceIndicesForPrototype.indices;
    const size_t n = all.size();

    _InstanceIndicesWithinPrototype result{ {}, static_cast<int>(n) };

    if (instanceIndices.indices.empty()) {
        return result;
    }

    VtIntArray sorted(instanceIndices.indices);
    std::sort(sorted.begin(), sorted.end());

    for (size_t i = 0; i < n; i++) {
        if (std::binary_search(sorted.cbegin(), sorted.cend(), all[i])) {
            result.indices.push_back(i);
        }
    }

    return result;
}

static
_EncodedNestedInstanceIndices
_GetEncodedSelectedNestedInstanceIndices(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const HdInstanceIndicesVectorSchema &selectedNestedInstanceIndices)
{
    TRACE_FUNCTION();

    _EncodedNestedInstanceIndices encodedNestedInstanceIndices;

    const size_t depth = selectedNestedInstanceIndices.GetNumElements();

    // Going from outermost to innermost instancer.

    // Continuing with the example from _EncodedNestedInstanceIndices,
    // the numbers after the
    // first iteration:
    // [5, 6],
    // second iteration:
    // [5 * 12 + 3, 6 * 12 + 3]
    // third iteration:
    // the final result given in that example.

    for (size_t d = 0; d < depth; d++) {
        const HdInstanceIndicesSchema selectedInstanceIndicesSchema =
            selectedNestedInstanceIndices.GetElement(d);

        encodedNestedInstanceIndices =
            encodedNestedInstanceIndices
                .AppendInnerInstanceIndices(
                    _ConvertInstanceIndices(
                        _GetInstancerPrototypeInfo(
                            sceneIndex,
                            selectedInstanceIndicesSchema),
                        _InstanceIndicesWithinInstancer{
                            _GetWithDefault<VtIntArray>(
                                selectedInstanceIndicesSchema.GetInstanceIndices())}));
    }

    return encodedNestedInstanceIndices;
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
    TRACE_FUNCTION();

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
    const _EncodedNestedInstanceIndices &encodedNestedInstanceIndices,
    const HdSelection::HighlightMode mode,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex);

// Add all instances of all prototypes of the given instancer to result.
//
// If the instancer has instance locations (e.g., an instancer realizing
// native instances), nothing is added: the instances are selected through
// the prims at the instance locations.
//
// See _EncodedNestedInstanceIndices for encodedNestedInstanceIndices.
//
static
void
_ProcessInstancer(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    HdContainerDataSourceHandle const &instancerSource,
    const _EncodedNestedInstanceIndices &encodedNestedInstanceIndices,
    const HdSelection::HighlightMode mode,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{
    TRACE_FUNCTION();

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
                encodedNestedInstanceIndices
                    .AppendInnerInstanceIndices(
                        { _Range(numInstances), numInstances }),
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
// See _EncodedNestedInstanceIndices for encodedNestedInstanceIndices.
//
static
void
_ExpandAndAddToSelection(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &primPath,
    const _EncodedNestedInstanceIndices &encodedNestedInstanceIndices,
    const HdSelection::HighlightMode mode,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{
    TRACE_FUNCTION();

    using InstancerAndPrototypeIndex = std::pair<SdfPath, int>;

    std::mutex localMutex;

    // Instance indices within instancer of the instances we encountered
    // during traversal
    // aggregated by instancer and prototype index.
    std::map<InstancerAndPrototypeIndex, _InstanceIndicesWithinInstancer>
        instancerAndPrototypeIndexToInstanceIndicesWithinInstancer;

    // Parallel version of:
    // HdSceneIndexPrimView view(sceneIndex, primPath);
    // for (auto it = view.begin(); it != view.end(); ++it) {
    //      const SdfPath &descendantPath = *it;
    //
    // with "it.SkipDescendants;" replaced by "return false;".
    //
    _TraverseDescendants(
        sceneIndex,
        primPath,
        [&](const SdfPath &descendantPath) {

            const HdSceneIndexPrim prim = sceneIndex->GetPrim(descendantPath);

            // Check whether we hit the root of a prototype of an instancer
            // (e.g., a prototype of a point instancer which is not necessarily
            // a namespace descendant of the point instancer).
            //
            // Note that we do not check primPath itself: if we got here
            // through an instancer or an instance, encodedNestedInstanceIndices
            // already contains the instance indices within prototype for this
            // instancer.
            // Similarly, if the selection was authored on the prototype root,
            // its nestedInstanceIndices include the instance indices within
            // instancer.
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
                            encodedNestedInstanceIndices
                                .AppendInnerInstanceIndices(
                                    { _Range(*numInstances),
                                      *numInstances }),
                            mode,
                            result,
                            resultMutex);
                    }
                    return false;
                }
            }

            if (prim.primType == HdPrimTypeTokens->instancer) {
                _ProcessInstancer(
                    sceneIndex,
                    prim.dataSource,
                    encodedNestedInstanceIndices,
                    mode,
                    result,
                    resultMutex);
                // Note that the prototypes of the instancer are typically
                // namespace descendants of the instancer. We skip them since
                // they need to be selected with the appropriate instance
                // indices within prototype.
                return false;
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
                    const int instanceIndexWithinInstancer =
                        instanceIndexDs->GetTypedValue(0.0f);

                    std::unique_lock lock(localMutex);

                    instancerAndPrototypeIndexToInstanceIndicesWithinInstancer[
                        { instancer, prototypeIndex }].indices.push_back(
                            instanceIndexWithinInstancer);
                }
            }

            if (HdPrimTypeIsGprim(prim.primType)) {
                _AddPrimToSelection(
                    descendantPath,
                    encodedNestedInstanceIndices,
                    mode,
                    result,
                    resultMutex);
            }
            return true;
        });

    for (const auto &[instancerAndPrototypeIndex,
                      instanceIndicesWithinInstancer] :
             instancerAndPrototypeIndexToInstanceIndicesWithinInstancer) {
        const auto &[instancer, prototypeIndex] = instancerAndPrototypeIndex;

        const _InstancerPrototypeInfo instancerPrototypeInfo =
            _GetInstancerPrototypeInfo(
                sceneIndex, instancer, prototypeIndex);
        if (instancerPrototypeInfo.prototype.IsEmpty()) {
            continue;
        }

        _ExpandAndAddToSelection(
            sceneIndex,
            instancerPrototypeInfo.prototype,
            encodedNestedInstanceIndices
                .AppendInnerInstanceIndices(
                    _ConvertInstanceIndices(
                        instancerPrototypeInfo,
                        instanceIndicesWithinInstancer)),
            mode,
            result,
            resultMutex);
    }
}

// Convert the flat list of (vertex0, vertex1) pairs given by a geom subset
// of type typeEdgeSet to the edge ids expected by HdSelection::AddEdges.
//
// Returns an empty array if the prim is not a mesh.
static
VtIntArray
_ComputeEdgeIds(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &primPath,
    const VtIntArray &edgeVertexIndices)
{
    TRACE_FUNCTION();

    const HdSceneIndexPrim prim = sceneIndex->GetPrim(primPath);
    if (prim.primType != HdPrimTypeTokens->mesh) {
        return {};
    }
    const HdMeshSchema meshSchema =
        HdMeshSchema::GetFromParent(prim.dataSource);
    if (!meshSchema) {
        return {};
    }

    const HdMeshTopology topology(meshSchema);
    HdMeshEdgeIndexTable edgeIndexTable(&topology);

    VtIntArray result;
    std::vector<int> edgeIds;
    // An odd trailing index is ignored.
    const size_t n = edgeVertexIndices.size() / 2;
    for (size_t i = 0; i < n; i++) {
        const GfVec2i edgeVertices(
            edgeVertexIndices[2 * i], edgeVertexIndices[2 * i + 1]);
        edgeIds.clear();
        edgeIndexTable.GetEdgeIndices(edgeVertices, &edgeIds);
        result.insert(result.end(), edgeIds.begin(), edgeIds.end());
    }

    return result;
}

// Add the faces, edges or points given by the geom subset of the prim
// at path to result.
//
// Note that HdSelection does not support selecting subprims per instance.
// Thus, the subset is added to all instances of the prim.
static
void
_AddGeomSubsetToSelection(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &primPath,
    const HdSelectionSchema &selectionSchema,
    const HdGeomSubsetSchema &geomSubsetSchema,
    const _EncodedNestedInstanceIndices &encodedNestedInstanceIndices,
    const HdSelection::HighlightMode mode,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{
    TRACE_FUNCTION();

    // An empty array can result from the user selecting an instance proxy
    // path to an invisible instance. See _AddPrimToSelection.
    if (encodedNestedInstanceIndices.GetIndices() &&
        encodedNestedInstanceIndices.GetIndices()->empty()) {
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
    } else if (type == HdGeomSubsetSchemaTokens->typeEdgeSet) {
        // Computing the edge ids outside the lock.
        const VtIntArray edgeIds =
            _ComputeEdgeIds(sceneIndex, primPath, indices);
        // Like HdSelection, we skip empty arrays.
        if (!edgeIds.empty()) {
            std::unique_lock lock(resultMutex);
            result->AddEdges(mode, primPath, edgeIds);
        }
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

// Convert the style token from HdSelectionSchema to HdSelection's
// highlight mode.
static
HdSelection::HighlightMode
_GetHighlightMode(const HdSelectionSchema &selectionSchema)
{
    TRACE_FUNCTION();

    if (HdTokenDataSourceHandle const ds = selectionSchema.GetStyle()) {
        const TfToken style = ds->GetTypedValue(0.0f);
        if (style == HdSelectionSchemaTokens->locate) {
            return HdSelection::HighlightModeLocate;
        }
    }
    return HdSelection::HighlightModeSelect;
}

static
bool
_IncludeNamespaceDescendants(
    const HdSelectionSchema &selectionSchema)
{
    TRACE_FUNCTION();

    HdBoolDataSourceHandle const ds =
        selectionSchema.GetIncludeNamespaceDescendants();

    return ds && ds->GetTypedValue(0.0f);
}

// Given one of the data source under the selections locator
// for the prim at path in the scene index, process it and add
// to result.
static
void
_AddSelectionSchemaToSelection(
    HdSceneIndexBaseRefPtr const &sceneIndex,
    const SdfPath &primPath,
    const HdSelectionSchema &selectionSchema,
    HdSelectionSharedPtr const &result,
    std::mutex &resultMutex)
{
    TRACE_FUNCTION();

    const HdSelection::HighlightMode mode = _GetHighlightMode(selectionSchema);

    // Retrieve instancing information.
    const _EncodedNestedInstanceIndices encodedNestedInstanceIndices =
        _GetEncodedSelectedNestedInstanceIndices(
            sceneIndex,
            selectionSchema.GetNestedInstanceIndices());

    // If a geom subset is given, only the subset of this prim is selected.
    // includeNamespaceDescendants is ignored in this case since the
    // indices of the subset are specific to this prim.
    if (const HdGeomSubsetSchema geomSubsetSchema =
            selectionSchema.GetGeomSubset()) {
        _AddGeomSubsetToSelection(
            sceneIndex,
            primPath,
            selectionSchema,
            geomSubsetSchema,
            encodedNestedInstanceIndices,
            mode,
            result,
            resultMutex);
        return;
    }

    if (_IncludeNamespaceDescendants(selectionSchema)) {
        _ExpandAndAddToSelection(
            sceneIndex,
            primPath,
            encodedNestedInstanceIndices,
            mode,
            result,
            resultMutex);
    } else {
        _AddPrimToSelection(
            primPath,
            encodedNestedInstanceIndices,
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
    const size_t n = selectionsSchema.GetNumElements();

    if (n == 0) {
        return false;
    }

    {
        TRACE_FUNCTION_SCOPE("Resolving selection schema");

        for (size_t i = 0; i < n; ++i) {
            const HdSelectionSchema selectionSchema =
                selectionsSchema.GetElement(i);
            _AddSelectionSchemaToSelection(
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

    const bool hasPrimsWithSelectionsSchema =
        !_primsWithSelectionsSchema.empty();

    for (const DirtiedPrimEntry &entry : entries) {
        if (entry.dirtyLocators.Contains(
                HdSelectionsSchema::GetDefaultLocator())) {
            ++_version;
            _dirtiedPrims.insert(entry.primPath);
            continue;
        }
        // The edge ids computed for a geom subset of type typeEdgeSet
        // depend on the mesh topology.
        //
        // Note that we do not track which prims have such a geom subset
        // and recompute the selection for any prim with a selection.
        if (hasPrimsWithSelectionsSchema &&
            entry.dirtyLocators.Intersects(
                HdMeshSchema::GetTopologyLocator()) &&
            _primsWithSelectionsSchema.count(entry.primPath)) {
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
    TRACE_FUNCTION();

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
