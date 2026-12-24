//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

// Tests the SkelInstancedAnimationSourcesAPI adapter through a stage scene
// index: flattening of the relationship and indices into per-instance
// sources, invalidation of USD edits and time-varying flags.

#include "pxr/usdImaging/usdSkelImaging/instancedAnimationSourcesSchema.h"

#include "pxr/usdImaging/usdImaging/stageSceneIndex.h"

#include "pxr/usd/sdf/layer.h"
#include "pxr/usd/usd/stage.h"
#include "pxr/usd/usdSkel/instancedAnimationSourcesAPI.h"

#include "pxr/base/tf/errorMark.h"

#include <functional>
#include <iostream>
#include <map>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

using Time = HdSampledDataSource::Time;
using _PathArray = VtArray<SdfPath>;
using Schema = UsdSkelImagingInstancedAnimationSourcesSchema;

const SdfPath _a0("/A0");
const SdfPath _a1("/A1");
const SdfPath _pi("/PI");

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

VtArray<GfDuration>
_Durations(const std::vector<double> &values)
{
    return VtArray<GfDuration>(values.begin(), values.end());
}

// A stage with skel animations /A0 and /A1 and the given prims.
UsdStageRefPtr
_StageFromUsda(const std::string &usda)
{
    SdfLayerRefPtr layer = SdfLayer::CreateAnonymous(".usda");
    TF_AXIOM(layer->ImportFromString("#usda 1.0\n"
        "def SkelAnimation \"A0\" {}\n"
        "def SkelAnimation \"A1\" {}\n" + usda));
    return UsdStage::Open(layer);
}

Schema
_GetAnimSources(const HdSceneIndexBaseRefPtr &si, const SdfPath &path)
{
    return Schema::GetFromParent(si->GetPrim(path).dataSource);
}

// The relationship and indices are flattened into one source per instance
// (invalid indices give empty paths). sources needs both, offsets only exist
// when authored. Edits dirty the matching locator.
void
TestFlatteningAndInvalidation()
{
    std::cout << "--- TestFlatteningAndInvalidation" << std::endl;

    UsdStageRefPtr stage = _StageFromUsda(R"(
def PointInstancer "PI" (
    prepend apiSchemas = ["SkelInstancedAnimationSourcesAPI"]
)
{
    rel skel:animationSources = [</A0>, </A1>]
    int[] skel:animationSourceIndices = [0, 1, 5, -1]
    duration[] skel:animationOffsets = [0, 1, 2, 3]
}

def PointInstancer "NoIndices" (
    prepend apiSchemas = ["SkelInstancedAnimationSourcesAPI"]
)
{
    rel skel:animationSources = [</A0>]
}

def PointInstancer "NoAPI"
{
    rel skel:animationSources = [</A0>]
    int[] skel:animationSourceIndices = [0]
}
)");
    const auto si = UsdImagingStageSceneIndex::New();
    si->SetStage(stage);
    si->SetTime(UsdTimeCode(0));

    auto sources = [&si]() {
        HdPathArrayDataSourceHandle const ds =
            _GetAnimSources(si, _pi).GetSources();
        return ds ? ds->GetTypedValue(0.0f) : _PathArray();
    };
    auto offsets = [&si]() {
        HdDurationArrayDataSourceHandle const ds =
            _GetAnimSources(si, _pi).GetOffsets();
        return ds ? ds->GetTypedValue(0.0f) : VtArray<GfDuration>();
    };

    TF_VERIFY(sources() == (_PathArray{ _a0, _a1, SdfPath(), SdfPath() }));
    TF_VERIFY(offsets() == _Durations({ 0, 1, 2, 3 }));
    const auto noIndices = _GetAnimSources(si, SdfPath("/NoIndices"));
    TF_VERIFY(noIndices && !noIndices.GetSources() && !noIndices.GetOffsets());
    TF_VERIFY(!_GetAnimSources(si, SdfPath("/NoAPI")));

    _DirtyListener listener;
    si->AddObserver(HdSceneIndexObserverPtr(&listener));
    const UsdSkelInstancedAnimationSourcesAPI api(stage->GetPrimAtPath(_pi));

    struct _Edit {
        const char *name;
        std::function<void()> edit;
        HdDataSourceLocator expected;
    };
    // Relationship targets are de-duplicated, so reorder them to edit.
    const _Edit edits[] = {
        { "indices",
          [&]() { api.GetSourceIndicesAttr().Set(VtIntArray{ 1, 0 }); },
          Schema::GetSourcesLocator() },
        { "targets",
          [&]() { api.GetSourcesRel().SetTargets({ _a1, _a0 }); },
          Schema::GetSourcesLocator() },
        { "offsets",
          [&]() { api.GetOffsetsAttr().Set(_Durations({ 2, 3 })); },
          Schema::GetOffsetsLocator() },
    };
    for (const _Edit &e : edits) {
        listener.dirtied.clear();
        e.edit();
        si->ApplyPendingUpdates();
        const HdDataSourceLocatorSet &dirtied = listener.dirtied[_pi];
        TF_VERIFY(dirtied.Contains(e.expected), "%s", e.name);
        TF_VERIFY(dirtied.Intersects(Schema::GetSourcesLocator()) !=
                  dirtied.Intersects(Schema::GetOffsetsLocator()),
                  "%s: only one locator expected", e.name);
    }
    TF_VERIFY(sources() == (_PathArray{ _a0, _a1 }));
    TF_VERIFY(offsets() == _Durations({ 2, 3 }));

    si->RemoveObserver(HdSceneIndexObserverPtr(&listener));
}

// Time-sampled indices and offsets are flagged as time varying, read at the
// current frame plus the shutter offset, and report their sample times
// relative to the current frame.
void
TestTimeVarying()
{
    std::cout << "--- TestTimeVarying" << std::endl;

    UsdStageRefPtr stage = _StageFromUsda(R"(
def PointInstancer "PI" (
    prepend apiSchemas = ["SkelInstancedAnimationSourcesAPI"]
)
{
    rel skel:animationSources = [</A0>, </A1>]
    int[] skel:animationSourceIndices.timeSamples = {
        0: [0, 1],
        5: [1, 0],
    }
    duration[] skel:animationOffsets.timeSamples = {
        0: [0, 0],
        5: [1, 2],
    }
}

def PointInstancer "Constant" (
    prepend apiSchemas = ["SkelInstancedAnimationSourcesAPI"]
)
{
    rel skel:animationSources = [</A0>, </A1>]
    int[] skel:animationSourceIndices = [0, 1]
    duration[] skel:animationOffsets = [0, 0]
}
)");
    const SdfPath constant("/Constant");

    const auto si = UsdImagingStageSceneIndex::New();
    si->SetStage(stage);
    si->SetTime(UsdTimeCode(0));
    _DirtyListener listener;
    si->AddObserver(HdSceneIndexObserverPtr(&listener));

    // Pull the data sources so they flag themselves as time varying.
    for (const SdfPath &path : { _pi, constant }) {
        TF_VERIFY(_GetAnimSources(si, path).GetSources());
        TF_VERIFY(_GetAnimSources(si, path).GetOffsets());
    }

    si->SetTime(UsdTimeCode(4));
    TF_VERIFY(listener.dirtied[_pi].Contains(Schema::GetSourcesLocator()));
    TF_VERIFY(listener.dirtied[_pi].Contains(Schema::GetOffsetsLocator()));
    TF_VERIFY(!listener.dirtied[constant].Intersects(
        Schema::GetDefaultLocator()));

    // Indices are held: frame 4 still has the frame 0 values, a shutter
    // offset of 1 reaches the frame 5 sample.
    HdPathArrayDataSourceHandle const sources =
        _GetAnimSources(si, _pi).GetSources();
    TF_AXIOM(sources);
    TF_VERIFY(sources->GetTypedValue(0.0f) == (_PathArray{ _a0, _a1 }));
    TF_VERIFY(sources->GetTypedValue(1.0f) == (_PathArray{ _a1, _a0 }));
    std::vector<Time> times;
    TF_VERIFY(sources->GetContributingSampleTimesForInterval(
        -0.5f, 1.5f, &times));
    TF_VERIFY(times == std::vector<Time>{ 1.0f });
    TF_VERIFY(!sources->GetContributingSampleTimesForInterval(
        -0.5f, 0.5f, &times));
    TF_VERIFY(!_GetAnimSources(si, constant).GetSources()
                   ->GetContributingSampleTimesForInterval(
                       -0.5f, 1.5f, &times));

    // Offsets interpolate between the samples.
    HdDurationArrayDataSourceHandle const offsets =
        _GetAnimSources(si, _pi).GetOffsets();
    TF_AXIOM(offsets);
    TF_VERIFY(offsets->GetTypedValue(0.0f) == _Durations({ 0.8, 1.6 }));
    TF_VERIFY(offsets->GetTypedValue(1.0f) == _Durations({ 1, 2 }));

    si->RemoveObserver(HdSceneIndexObserverPtr(&listener));
}

} // anonymous namespace

int
main()
{
    TfErrorMark mark;

    TestFlatteningAndInvalidation();
    TestTimeVarying();

    if (TF_VERIFY(mark.IsClean())) {
        std::cout << "OK" << std::endl;
        return 0;
    }
    std::cout << "FAILED" << std::endl;
    return 1;
}
