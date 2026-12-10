//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

// Tests the per-instance animation sources and offsets of
// SkelInstancedAnimationSourcesAPI as they flow through usdSkelImaging:
//
// - Retained scene index cases for the xform resolver and the resolved
//   skeleton.
// - Full UsdImagingCreateSceneIndices pipeline cases (native instance
//   relocation, point instancer prototype permutation).
//
// The API adapter is tested in
// testUsdSkelImagingInstancedAnimationSourcesAdapter.
//
// The skeleton has a single joint with identity bind and rest transforms, so
// the skinning transform of instance i is a translation by the x of its
// animation evaluated at (shutterOffset - offset_i). Each animation's x is
// base + t, which tells both the animation and the time it was evaluated at.
//
// HD_ENABLE_DEFERRED_SKINNING is read once per process, so this test is
// registered twice (0 and 1).

#include "pxr/usdImaging/usdSkelImaging/animationSchema.h"
#include "pxr/usdImaging/usdSkelImaging/bindingSchema.h"
#include "pxr/usdImaging/usdSkelImaging/instancedAnimationSourcesSchema.h"
#include "pxr/usdImaging/usdSkelImaging/resolvedSkeletonSchema.h"
#include "pxr/usdImaging/usdSkelImaging/skeletonResolvingSceneIndex.h"
#include "pxr/usdImaging/usdSkelImaging/skeletonSchema.h"
#include "pxr/usdImaging/usdSkelImaging/tokens.h"

#include "pxr/usdImaging/usdImaging/sceneIndices.h"
#include "pxr/usdImaging/usdImaging/stageSceneIndex.h"

#include "pxr/imaging/hd/instancedBySchema.h"
#include "pxr/imaging/hd/instancerTopologySchema.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/retainedSceneIndex.h"
#include "pxr/imaging/hd/sceneIndexPrimView.h"
#include "pxr/imaging/hd/skinningSettings.h"
#include "pxr/imaging/hd/timeSampleArray.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/usd/usd/stage.h"

#include "pxr/base/gf/matrix4d.h"
#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/stringUtils.h"

#include <cmath>
#include <iostream>
#include <map>
#include <set>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

using Time = HdSampledDataSource::Time;
using _PathArray = VtArray<SdfPath>;
using _Floats = std::vector<float>;

void
_Begin(const char *name)
{
    std::cout << "--- " << name << std::endl;
}

std::string
_Join(const _Floats &values)
{
    std::vector<std::string> items;
    for (const float v : values) {
        items.push_back(TfStringify(v));
    }
    return TfStringJoin(items, ", ");
}

// Verifies that two float arrays are equal up to rounding, printing both if
// not.
bool
_VerifyNear(const _Floats &actual, const _Floats &expected, const char *what)
{
    bool same = actual.size() == expected.size();
    for (size_t i = 0; same && i < actual.size(); ++i) {
        same = std::fabs(actual[i] - expected[i]) < 1e-4f;
    }
    return TF_VERIFY(same, "%s: got [%s], expected [%s]", what,
                     _Join(actual).c_str(), _Join(expected).c_str());
}

// ----------------------------------------------------------------------------
// Data sources

void _FillLinear(const float v, VtVec3fArray * const out)
{
    *out = { GfVec3f(v, 0.0f, 0.0f) };
}

void _FillLinear(const float v, VtFloatArray * const out)
{
    *out = { v };
}

// Value is base + t, with samples at -2, -1, 0, 1, 2. Counts the sample time
// queries so tests can check that they are deduplicated.
template <typename T>
class _LinearDataSource : public HdTypedSampledDataSource<T>
{
public:
    HD_DECLARE_DATASOURCE(_LinearDataSource<T>);

    VtValue GetValue(const Time shutterOffset) override
    {
        return VtValue(GetTypedValue(shutterOffset));
    }

    T GetTypedValue(const Time shutterOffset) override
    {
        T result;
        _FillLinear(_base + shutterOffset, &result);
        return result;
    }

    bool GetContributingSampleTimesForInterval(
        const Time startTime, const Time endTime,
        std::vector<Time> * const outSampleTimes) override
    {
        ++numQueries;
        static const Time samples[] = { -2.0f, -1.0f, 0.0f, 1.0f, 2.0f };
        return HdGetContributingSampleTimesForInterval(
            std::size(samples), samples, startTime, endTime, outSampleTimes);
    }

    int numQueries = 0;

private:
    explicit _LinearDataSource(const float base) : _base(base) {}

    const float _base;
};

using _LinearTranslations = _LinearDataSource<VtVec3fArray>;
using _LinearWeights = _LinearDataSource<VtFloatArray>;

// A container whose contents can be swapped, so that tests can change an
// instancer and send PrimsDirtied rather than re-adding it.
class _SwitchContainer : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_SwitchContainer);

    TfTokenVector GetNames() override { return _inner->GetNames(); }
    HdDataSourceBaseHandle Get(const TfToken &name) override
    {
        return _inner->Get(name);
    }

    void Set(const HdContainerDataSourceHandle &inner) { _inner = inner; }

private:
    explicit _SwitchContainer(const HdContainerDataSourceHandle &inner)
      : _inner(inner) {}

    HdContainerDataSourceHandle _inner;
};

template <typename T>
typename HdRetainedTypedSampledDataSource<T>::Handle
_Retained(const T &value)
{
    return HdRetainedTypedSampledDataSource<T>::New(value);
}

// ----------------------------------------------------------------------------
// Retained scene building

using _Entries = HdRetainedSceneIndex::AddedPrimEntries;

const TfToken _jointToken("j");
const SdfPath _instancerPath("/Instancer");
const SdfPath _proto("/Proto");
const SdfPath _skel("/Proto/Skel");

struct _Anim
{
    SdfPath path;
    _LinearTranslations::Handle translations;
    _LinearWeights::Handle weights;
};

// Animations at /A0, /A1, ... whose joint x and blend shape weight are
// 10 + t, 20 + t, ... With linear == false they are constant (10, 20, ...).
std::vector<_Anim>
_MakeAnims(const size_t n, _Entries * const entries, const bool linear = true)
{
    std::vector<_Anim> anims;
    for (size_t i = 0; i < n; ++i) {
        const float base = 10.0f * (i + 1);
        const _Anim anim{ SdfPath(TfStringPrintf("/A%zu", i)),
                          _LinearTranslations::New(base),
                          _LinearWeights::New(base) };
        HdVec3fArrayDataSourceHandle translations = anim.translations;
        HdFloatArrayDataSourceHandle weights = anim.weights;
        if (!linear) {
            translations = _Retained(VtVec3fArray{ GfVec3f(base, 0, 0) });
            weights = _Retained(VtFloatArray{ base });
        }
        entries->push_back(
            { anim.path, UsdSkelImagingPrimTypeTokens->skelAnimation,
              HdRetainedContainerDataSource::New(
                  UsdSkelImagingAnimationSchema::GetSchemaToken(),
                  UsdSkelImagingAnimationSchema::Builder()
                      .SetJoints(_Retained(VtTokenArray{ _jointToken }))
                      .SetTranslations(translations)
                      .SetRotations(_Retained(VtQuatfArray{ GfQuatf(1) }))
                      .SetScales(_Retained(VtVec3hArray{ GfVec3h(1) }))
                      .SetBlendShapes(
                          _Retained(VtTokenArray{ TfToken("s") }))
                      .SetBlendShapeWeights(weights)
                      .Build()) });
        anims.push_back(anim);
    }
    return anims;
}

void
_AppendPrototypeRoot(const SdfPath &path, _Entries * const entries)
{
    entries->push_back(
        { path, TfToken(),
          HdRetainedContainerDataSource::New(
              UsdSkelImagingBindingSchema::GetSchemaToken(),
              UsdSkelImagingBindingSchema::Builder()
                  .SetHasSkelRoot(_Retained(true))
                  .Build()) });
}

HdContainerDataSourceHandle
_InstancedBy(const SdfPath &instancer, const SdfPath &prototypeRoot)
{
    return HdInstancedBySchema::Builder()
        .SetPaths(_Retained(_PathArray{ instancer }))
        .SetPrototypeRoots(_Retained(_PathArray{ prototypeRoot }))
        .Build();
}

// A one-joint skeleton instanced by instancer, with its own
// skelBinding:animationSource ownAnim (may be empty).
void
_AppendSkeleton(
    const SdfPath &path,
    const SdfPath &instancer,
    const SdfPath &prototypeRoot,
    const SdfPath &ownAnim,
    _Entries * const entries)
{
    const GfMatrix4d identity(1.0);
    entries->push_back(
        { path, UsdSkelImagingPrimTypeTokens->skeleton,
          HdRetainedContainerDataSource::New(
              UsdSkelImagingSkeletonSchema::GetSchemaToken(),
              UsdSkelImagingSkeletonSchema::Builder()
                  .SetJoints(_Retained(VtTokenArray{ _jointToken }))
                  .SetBindTransforms(_Retained(VtMatrix4dArray{ identity }))
                  .SetRestTransforms(_Retained(VtMatrix4dArray{ identity }))
                  .Build(),
              HdInstancedBySchema::GetSchemaToken(),
              _InstancedBy(instancer, prototypeRoot),
              UsdSkelImagingBindingSchema::GetSchemaToken(),
              UsdSkelImagingBindingSchema::Builder()
                  .SetAnimationSource(
                      ownAnim.IsEmpty() ? nullptr : _Retained(ownAnim))
                  .Build()) });
}

HdContainerDataSourceHandle
_Topology(
    const _PathArray &prototypes,
    const std::vector<VtIntArray> &instanceIndices)
{
    std::vector<HdDataSourceBaseHandle> ds;
    for (const VtIntArray &indices : instanceIndices) {
        ds.push_back(_Retained(indices));
    }
    return HdInstancerTopologySchema::Builder()
        .SetPrototypes(_Retained(prototypes))
        .SetInstanceIndices(
            HdRetainedSmallVectorDataSource::New(ds.size(), ds.data()))
        .Build();
}

VtArray<GfDuration>
_Durations(const std::vector<double> &values)
{
    return VtArray<GfDuration>(values.begin(), values.end());
}

// skelInstancedAnimationSources with the anims picked by which (-1 for an
// empty path). Offsets are left out if empty.
HdContainerDataSourceHandle
_AnimSources(
    const std::vector<_Anim> &anims,
    const std::vector<int> &which,
    const std::vector<double> &offsets = {})
{
    UsdSkelImagingInstancedAnimationSourcesSchema::Builder builder;
    if (!which.empty()) {
        _PathArray sources;
        for (const int i : which) {
            sources.push_back(i < 0 ? SdfPath() : anims[i].path);
        }
        builder.SetSources(_Retained(sources));
    }
    if (!offsets.empty()) {
        builder.SetOffsets(_Retained(_Durations(offsets)));
    }
    return builder.Build();
}

// An instancer with optional topology, animation sources and instancedBy.
HdContainerDataSourceHandle
_Instancer(
    const HdContainerDataSourceHandle &topology,
    const HdContainerDataSourceHandle &animSources,
    const HdContainerDataSourceHandle &instancedBy = nullptr)
{
    return HdRetainedContainerDataSource::New(
        HdInstancerTopologySchema::GetSchemaToken(), topology,
        UsdSkelImagingInstancedAnimationSourcesSchema::GetSchemaToken(),
        animSources,
        HdInstancedBySchema::GetSchemaToken(), instancedBy);
}

// /Instancer instancing /Proto/Skel, plus anims.
HdSceneIndexBaseRefPtr
_SimpleScene(
    const _Entries &anims,
    const HdContainerDataSourceHandle &instancer,
    HdRetainedSceneIndexRefPtr * const input = nullptr)
{
    _Entries entries = anims;
    _AppendPrototypeRoot(_proto, &entries);
    entries.push_back(
        { _instancerPath, HdPrimTypeTokens->instancer, instancer });
    _AppendSkeleton(_skel, _instancerPath, _proto, SdfPath("/A2"), &entries);
    HdRetainedSceneIndexRefPtr const retained = HdRetainedSceneIndex::New();
    retained->AddPrims(entries);
    if (input) {
        *input = retained;
    }
    return UsdSkelImagingSkeletonResolvingSceneIndex::New(retained);
}

// ----------------------------------------------------------------------------
// Reading results

UsdSkelImagingResolvedSkeletonSchema
_GetResolved(const HdSceneIndexBaseRefPtr &si, const SdfPath &path)
{
    return UsdSkelImagingResolvedSkeletonSchema::GetFromParent(
        si->GetPrim(path).dataSource);
}

// The x translation of each skinning transform (one per instance since the
// skeleton has one joint).
_Floats
_SkinningX(const UsdSkelImagingResolvedSkeletonSchema &resolved,
           const Time shutterOffset = 0.0f)
{
    _Floats result;
    if (TF_VERIFY(resolved.GetSkinningTransforms())) {
        for (const GfMatrix4f &m :
                 resolved.GetSkinningTransforms()->GetTypedValue(
                     shutterOffset)) {
            result.push_back(m.ExtractTranslation()[0]);
        }
    }
    return result;
}

_Floats
_Weights(const UsdSkelImagingResolvedSkeletonSchema &resolved,
         const Time shutterOffset = 0.0f)
{
    _Floats result;
    if (TF_VERIFY(resolved.GetBlendShapeWeights())) {
        for (const float w : resolved.GetBlendShapeWeights()->GetTypedValue(
                 shutterOffset)) {
            result.push_back(w);
        }
    }
    return result;
}

class _DirtyListener : public HdSceneIndexObserver
{
public:
    void PrimsAdded(
        const HdSceneIndexBase &, const AddedPrimEntries &) override {}
    void PrimsRemoved(
        const HdSceneIndexBase &, const RemovedPrimEntries &) override {}
    void PrimsRenamed(
        const HdSceneIndexBase &, const RenamedPrimEntries &) override {}
    void PrimsDirtied(
        const HdSceneIndexBase &, const DirtiedPrimEntries &entries) override
    {
        for (const DirtiedPrimEntry &entry : entries) {
            dirtied[entry.primPath].insert(entry.dirtyLocators);
        }
    }

    std::map<SdfPath, HdDataSourceLocatorSet> dirtied;
};

// ----------------------------------------------------------------------------
// Retained scene index tests

// With several prototypes, each skeleton only resolves the animations of its
// own prototype's instances. Negative and out-of-range instance ids keep their
// slot (rest pose, no blend shapes), so later instances keep the right
// animation and offset (#5).
void
TestResolution()
{
    _Begin("TestResolution");

    const SdfPath protoB("/ProtoB");
    const SdfPath skelB("/ProtoB/Skel");

    _Entries entries;
    const std::vector<_Anim> anims = _MakeAnims(4, &entries);
    _AppendPrototypeRoot(_proto, &entries);
    _AppendPrototypeRoot(protoB, &entries);
    entries.push_back(
        { _instancerPath, HdPrimTypeTokens->instancer,
          _Instancer(
              _Topology({ _proto, protoB }, { { 0, 2 }, { 3, -1, 7, 1 } }),
              _AnimSources(anims, { 0, 1, 2, 3 }, { 0, 0.5, 0, 0 })) });
    _AppendSkeleton(_skel, _instancerPath, _proto, SdfPath(), &entries);
    _AppendSkeleton(skelB, _instancerPath, protoB, SdfPath(), &entries);
    const auto input = HdRetainedSceneIndex::New();
    input->AddPrims(entries);
    const auto si = UsdSkelImagingSkeletonResolvingSceneIndex::New(input);

    _VerifyNear(_SkinningX(_GetResolved(si, _skel)), { 10, 30 }, "skel A");

    // Order follows the topology. The last instance keeps both its animation
    // (A1) and its offset (0.5).
    const auto resolvedB = _GetResolved(si, skelB);
    _VerifyNear(_SkinningX(resolvedB), { 40, 0, 0, 19.5f }, "skel B");
    _VerifyNear(_Weights(resolvedB), { 40, 19.5f }, "skel B weights");
    TF_VERIFY(resolvedB.GetBlendShapeRanges()->GetTypedValue(0.0f) ==
              (VtVec2iArray{ GfVec2i(0, 1), GfVec2i(1, 0), GfVec2i(1, 0),
                             GfVec2i(1, 1) }));
}

// Offsets shift the time each instance's animation is evaluated at, for both
// skinning transforms and blend shape weights. Without offsets (as for native
// instances) nothing is shifted and sample time queries still work (#6).
void
TestOffsets()
{
    _Begin("TestOffsets");

    for (const bool withOffsets : { true, false }) {
        std::cout << "  withOffsets = " << withOffsets << std::endl;

        _Entries anims;
        const std::vector<_Anim> a = _MakeAnims(3, &anims);
        const auto si = _SimpleScene(
            anims,
            _Instancer(
                _Topology({ _proto }, { { 0, 1, 2 } }),
                _AnimSources(a, { 0, 1, 0 },
                             withOffsets ? std::vector<double>{ 0, 0.5, 2 }
                                         : std::vector<double>{})));
        const auto resolved = _GetResolved(si, _skel);

        const _Floats at0 = withOffsets
            ? _Floats{ 10, 19.5f, 8 } : _Floats{ 10, 20, 10 };
        const _Floats at1 = withOffsets
            ? _Floats{ 11, 20.5f, 9 } : _Floats{ 11, 21, 11 };
        _VerifyNear(_SkinningX(resolved), at0, "skinning at 0");
        _VerifyNear(_SkinningX(resolved, 1.0f), at1, "skinning at 1");
        _VerifyNear(_Weights(resolved), at0, "weights at 0");
        _VerifyNear(_Weights(resolved, 1.0f), at1, "weights at 1");

        std::vector<Time> times;
        TF_VERIFY(resolved.GetSkinningTransforms()
                      ->GetContributingSampleTimesForInterval(
                          -0.25f, 0.25f, &times));
    }
}

// The nearest instancer with the schema and a topology wins, even if it only
// has offsets. An instancer with the schema but no topology does not count.
void
TestNearestInstancerWins()
{
    _Begin("TestNearestInstancerWins");

    const SdfPath outer("/Outer");
    const SdfPath protoOuter("/ProtoOuter");
    const SdfPath inner("/ProtoOuter/Inner");
    const SdfPath protoInner("/ProtoOuter/Inner/ProtoInner");
    const SdfPath skel("/ProtoOuter/Inner/ProtoInner/Skel");

    struct _Case {
        const char *name;
        bool innerHasTopology;
        bool innerHasSources;
        _Floats expected;
    };
    const _Case cases[] = {
        // Inner sources: A1.
        { "inner wins", true, true, { 20 } },
        // Inner offsets only: it stops the walk, so the skeleton falls back
        // to its own animation (A2), not the outer's two A0.
        { "inner offsets only", true, false, { 30 } },
        // Inner without topology: the outer instancer is used.
        { "inner without topology", false, true, { 10, 10 } },
    };

    for (const _Case &c : cases) {
        std::cout << "  " << c.name << std::endl;

        _Entries entries;
        const std::vector<_Anim> anims = _MakeAnims(3, &entries);
        _AppendPrototypeRoot(protoOuter, &entries);
        _AppendPrototypeRoot(protoInner, &entries);
        entries.push_back(
            { outer, HdPrimTypeTokens->instancer,
              _Instancer(_Topology({ protoOuter }, { { 0, 1 } }),
                         _AnimSources(anims, { 0, 0 })) });
        entries.push_back(
            { inner, HdPrimTypeTokens->instancer,
              _Instancer(
                  c.innerHasTopology
                      ? _Topology({ protoInner }, { { 0 } }) : nullptr,
                  _AnimSources(anims,
                               c.innerHasSources ? std::vector<int>{ 1 }
                                                 : std::vector<int>{},
                               { 0 }),
                  _InstancedBy(outer, protoOuter)) });
        _AppendSkeleton(skel, inner, protoInner, anims[2].path, &entries);
        const auto input = HdRetainedSceneIndex::New();
        input->AddPrims(entries);
        const auto si = UsdSkelImagingSkeletonResolvingSceneIndex::New(input);

        _VerifyNear(_SkinningX(_GetResolved(si, skel)), c.expected, c.name);
    }
}

// Dirtying the instancer's sources or offsets rebuilds the resolved skeleton,
// including when the instancer had no sources before (#4, #4b).
void
TestInstancerDirtying()
{
    _Begin("TestInstancerDirtying");

    _Entries animEntries;
    const std::vector<_Anim> anims = _MakeAnims(3, &animEntries);
    const HdContainerDataSourceHandle topology =
        _Topology({ _proto }, { { 0, 1 } });
    auto const instancer = _SwitchContainer::New(_Instancer(topology, nullptr));
    HdRetainedSceneIndexRefPtr input;
    const auto si = _SimpleScene(animEntries, instancer, &input);
    _DirtyListener listener;
    si->AddObserver(HdSceneIndexObserverPtr(&listener));

    // No instance sources yet: the skeleton's own animation (A2).
    _VerifyNear(_SkinningX(_GetResolved(si, _skel)), { 30 }, "initial");

    const HdDataSourceLocator &skinning =
        UsdSkelImagingResolvedSkeletonSchema::GetSkinningTransformsLocator();
    using Schema = UsdSkelImagingInstancedAnimationSourcesSchema;

    struct _Step {
        const char *name;
        HdContainerDataSourceHandle animSources;
        HdDataSourceLocator locator;
        _Floats expected;
    };
    const _Step steps[] = {
        { "unrelated dirty", nullptr,
          HdDataSourceLocator(TfToken("primvars")), { 30 } },
        { "gain sources", _AnimSources(anims, { 0, 1 }),
          Schema::GetSourcesLocator(), { 10, 20 } },
        { "gain offsets", _AnimSources(anims, { 0, 1 }, { 1, 2 }),
          Schema::GetOffsetsLocator(), { 9, 18 } },
        { "remove schema", nullptr, Schema::GetDefaultLocator(), { 30 } },
    };
    for (const _Step &step : steps) {
        std::cout << "  " << step.name << std::endl;
        listener.dirtied.clear();
        instancer->Set(_Instancer(topology, step.animSources));
        input->DirtyPrims({ { _instancerPath, step.locator } });

        const bool expectDirty =
            step.locator.HasPrefix(Schema::GetDefaultLocator());
        TF_VERIFY(listener.dirtied[_skel].Contains(skinning) == expectDirty,
                  "%s", step.name);
        _VerifyNear(_SkinningX(_GetResolved(si, _skel)), step.expected,
                    step.name);
    }

    si->RemoveObserver(HdSceneIndexObserverPtr(&listener));
}

// Contributing sample times account for the per-instance offsets, query each
// distinct (source, offset) once, and stop at the first varying animation when
// only asked whether the value varies (#9).
void
TestSampleTimes()
{
    _Begin("TestSampleTimes");

    for (const bool linear : { true, false }) {
        std::cout << "  linear = " << linear << std::endl;

        _Entries animEntries;
        const std::vector<_Anim> anims =
            _MakeAnims(2, &animEntries, linear);
        const auto si = _SimpleScene(
            animEntries,
            _Instancer(_Topology({ _proto }, { { 0, 1, 2, 3 } }),
                       _AnimSources(anims, { 0, 0, 0, 1 },
                                    { 0, 0, 0, 0.5 })));
        const auto resolved = _GetResolved(si, _skel);

        const HdSampledDataSourceHandle sources[] = {
            resolved.GetSkinningTransforms(),
            resolved.GetBlendShapeWeights() };
        const std::pair<int *, int *> counters[] = {
            { &anims[0].translations->numQueries,
              &anims[1].translations->numQueries },
            { &anims[0].weights->numQueries,
              &anims[1].weights->numQueries } };

        for (size_t s = 0; s < std::size(sources); ++s) {
            int * const a0 = counters[s].first;
            int * const a1 = counters[s].second;
            *a0 = *a1 = 0;

            std::vector<Time> times;
            const bool varying =
                sources[s]->GetContributingSampleTimesForInterval(
                    -0.25f, 0.25f, &times);
            if (!linear) {
                TF_VERIFY(!varying, "source %zu", s);
                continue;
            }
            TF_VERIFY(varying, "source %zu", s);
            // A0 samples {-1, 0, 1} and A1 samples shifted by 0.5
            // {-0.5, 0.5}, trimmed to the interval keeping the bracketing
            // samples, plus the interval bounds and 0.
            _VerifyNear(_Floats(times.begin(), times.end()),
                        { -0.5f, -0.25f, 0.0f, 0.25f, 0.5f }, "times");
            // A0 is shared by 3 instances with the same offset.
            TF_VERIFY(*a0 == 1 && *a1 == 1, "source %zu: %d %d", s, *a0, *a1);

            // Only asked whether the value varies: A0 is enough.
            *a1 = 0;
            TF_VERIFY(sources[s]->GetContributingSampleTimesForInterval(
                -0.25f, 0.25f, nullptr), "source %zu", s);
            TF_VERIFY(*a1 == 0, "source %zu", s);
        }
    }
}

// ----------------------------------------------------------------------------
// Full pipeline tests

UsdSkelImagingInstancedAnimationSourcesSchema
_GetAnimSources(const HdSceneIndexBaseRefPtr &si, const SdfPath &path)
{
    return UsdSkelImagingInstancedAnimationSourcesSchema::GetFromParent(
        si->GetPrim(path).dataSource);
}

// scene.usda at frame 5: A0 has x = 15 and A1 has x = 105. The point
// instancer's instances are (A0, 0), (A1, 0), (A0, 0), (A1, 5) and the native
// instances A0, A1, A0.
const SdfPath _piPath("/PI");
const SdfPath _piProto("/PI/Protos/Rig");

HdSceneIndexBaseRefPtr
_LoadPipeline(UsdStageRefPtr * const stage)
{
    *stage = UsdStage::Open("scene.usda");
    TF_AXIOM(*stage);
    UsdImagingCreateSceneIndicesInfo info;
    info.stage = *stage;
    const UsdImagingSceneIndices sceneIndices =
        UsdImagingCreateSceneIndices(info);
    sceneIndices.stageSceneIndex->SetTime(UsdTimeCode(5.0));
    return sceneIndices.finalSceneIndex;
}

bool
_IsNativeInstancePath(const SdfPath &path)
{
    return TfStringContains(path.GetString(), "UsdNiPropagatedPrototypes");
}

// Skinning x of all resolved skeletons, by path.
std::map<SdfPath, _Floats>
_GetSkeletons(const HdSceneIndexBaseRefPtr &si)
{
    std::map<SdfPath, _Floats> result;
    for (const SdfPath &path : HdSceneIndexPrimView(si)) {
        const auto resolved = _GetResolved(si, path);
        if (resolved && resolved.GetSkinningTransforms()) {
            result[path] = _SkinningX(resolved);
            std::cout << "  " << path << ": " << _Join(result[path])
                      << std::endl;
        }
    }
    return result;
}

std::multiset<int>
_Rounded(const _Floats &values)
{
    std::multiset<int> result;
    for (const float v : values) {
        result.insert(static_cast<int>(std::lround(v)));
    }
    return result;
}

// Deferred skinning: native instancers get the instances' animation sources
// relocated into skelInstancedAnimationSources (without offsets), the user
// point instancer keeps its own, and nothing is permuted.
void
TestPipelineDeferred()
{
    _Begin("TestPipelineDeferred");

    UsdStageRefPtr stage;
    const HdSceneIndexBaseRefPtr si = _LoadPipeline(&stage);

    int numNiInstancers = 0;
    for (const SdfPath &path : HdSceneIndexPrimView(si)) {
        if (!_IsNativeInstancePath(path) ||
            si->GetPrim(path).primType != HdPrimTypeTokens->instancer) {
            continue;
        }
        ++numNiInstancers;
        const auto schema = _GetAnimSources(si, path);
        TF_VERIFY(schema.GetSources() && !schema.GetOffsets());
        if (schema.GetSources()) {
            const _PathArray s = schema.GetSources()->GetTypedValue(0);
            TF_VERIFY(std::multiset<SdfPath>(s.begin(), s.end()) ==
                      (std::multiset<SdfPath>{ SdfPath("/Anim/A0"),
                                               SdfPath("/Anim/A0"),
                                               SdfPath("/Anim/A1") }));
        }
    }
    TF_VERIFY(numNiInstancers == 1, "%d", numNiInstancers);
    TF_VERIFY(_GetAnimSources(si, _piPath).GetOffsets());

    int numNi = 0;
    int numPi = 0;
    for (const auto &[path, x] : _GetSkeletons(si)) {
        if (_IsNativeInstancePath(path)) {
            ++numNi;
            TF_VERIFY(_Rounded(x) == (std::multiset<int>{ 15, 15, 105 }));
        } else if (path.HasPrefix(_piProto)) {
            ++numPi;
            TF_VERIFY(!TfStringContains(path.GetString(), "_Override"));
            // Instance 3 is evaluated at frame 5 - 5 = 0.
            _VerifyNear(x, { 15, 105, 15, 100 }, path.GetText());
        }
    }
    TF_VERIFY(numNi == 1 && numPi == 1, "%d %d", numNi, numPi);
}

// Non-deferred skinning: through the skel scene index plugin, the point
// instancer's prototype is permuted into one copy per distinct (source,
// offset). Native instances are not relocated.
void
TestPipelineNonDeferred()
{
    _Begin("TestPipelineNonDeferred");

    UsdStageRefPtr stage;
    const HdSceneIndexBaseRefPtr si = _LoadPipeline(&stage);

    HdPathArrayDataSourceHandle const prototypesDs =
        HdInstancerTopologySchema::GetFromParent(
            si->GetPrim(_piPath).dataSource).GetPrototypes();
    TF_AXIOM(prototypesDs);
    const _PathArray prototypes = prototypesDs->GetTypedValue(0);
    TF_VERIFY(prototypes.size() == 3);
    for (const SdfPath &p : prototypes) {
        TF_VERIFY(p.GetParentPath() == _piProto &&
                  TfStringContains(p.GetName(), "_Override"), "%s",
                  p.GetText());
    }

    // Each copy resolves its instances' animation and offset, and all
    // instances of a copy share the same pose.
    std::multiset<int> piPoses;
    std::set<int> niPoses;
    for (const auto &[path, x] : _GetSkeletons(si)) {
        if (path.HasPrefix(_piProto) && TF_VERIFY(!x.empty())) {
            piPoses.insert(static_cast<int>(std::lround(x[0])));
            TF_VERIFY(_Rounded(x).count(std::lround(x[0])) == x.size());
        } else if (_IsNativeInstancePath(path)) {
            for (const int v : _Rounded(x)) {
                niPoses.insert(v);
            }
        }
    }
    TF_VERIFY(piPoses == (std::multiset<int>{ 15, 100, 105 }));
    TF_VERIFY(niPoses == (std::set<int>{ 15, 105 }));
}

} // anonymous namespace

int
main()
{
    TfErrorMark mark;

    const bool deferred = HdSkinningSettings::IsSkinningDeferred();
    std::cout << "Deferred skinning: " << deferred << std::endl;

    TestResolution();
    TestOffsets();
    TestNearestInstancerWins();
    TestInstancerDirtying();
    TestSampleTimes();
    if (deferred) {
        TestPipelineDeferred();
    } else {
        TestPipelineNonDeferred();
    }

    if (TF_VERIFY(mark.IsClean())) {
        std::cout << "OK" << std::endl;
        return 0;
    }
    std::cout << "FAILED" << std::endl;
    return 1;
}
