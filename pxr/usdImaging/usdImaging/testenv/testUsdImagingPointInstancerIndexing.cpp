//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"

#include "pxr/usdImaging/usdImaging/delegate.h"
#include "pxr/usdImaging/usdImaging/stageSceneIndex.h"

#include "pxr/imaging/hd/instancerTopologySchema.h"
#include "pxr/imaging/hd/renderIndex.h"
#include "pxr/imaging/hd/unitTestNullRenderDelegate.h"

#include "pxr/usd/sdf/listOp.h"
#include "pxr/usd/usd/stage.h"
#include "pxr/usd/usdGeom/cube.h"
#include "pxr/usd/usdGeom/pointInstancer.h"
#include "pxr/usd/usdGeom/tokens.h"

#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/stringUtils.h"

#include <iostream>
#include <limits>
#include <memory>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

const SdfPath instancerPath("/Instancer");
const SdfPath protoPaths[] = {
    SdfPath("/Instancer/Protos/A"), SdfPath("/Instancer/Protos/B")
};
constexpr size_t numProtos = 2;

// Instance indices for each prototype, in the order of protoPaths.
using IndicesByProto = std::vector<VtIntArray>;

// Authored point instancer data and the per-prototype instance indices we
// expect to see. Invalid data (a protoIndex outside [0, numProtos), or ids
// that don't match protoIndices when inactiveIds is in use) is rejected as a
// whole, as UsdGeomPointInstancer does, so no prototype gets any instances.
struct Case {
    const char *name;
    VtIntArray protoIndices;
    VtInt64Array ids;
    std::vector<int64_t> inactiveIds;
    IndicesByProto expected;
};

const int intMin = std::numeric_limits<int>::min();
const int intMax = std::numeric_limits<int>::max();

const IndicesByProto rejected = {VtIntArray(), VtIntArray()};

const std::vector<Case> cases = {
    // Valid data.
    {"valid",
     {0, 1, 0}, {}, {}, {{0, 2}, {1}}},
    {"empty",
     {}, {}, {}, rejected},
    {"unusedTrailingPrototype",
     {0, 0}, {}, {}, {{0, 1}, {}}},
    {"inactiveIds",
     {0, 1, 0}, {}, {1}, {{0, 2}, {}}},
    {"inactiveIdsWithIds",
     {0, 1, 0}, {10, 11, 12}, {11}, {{0, 2}, {}}},

    // Out-of-range protoIndices.
    {"negativeOne",
     {0, -1, 1}, {}, {}, rejected},
    {"negativeTwo",
     {-2}, {}, {}, rejected},
    {"intMin",
     {0, intMin}, {}, {}, rejected},
    {"equalToNumPrototypes",
     {0, int(numProtos)}, {}, {}, rejected},
    {"intMax",
     {1, intMax}, {}, {}, rejected},
    {"negativeWithInactiveIds",
     {0, -1}, {}, {0}, rejected},
    {"tooLargeWithInactiveIds",
     {0, int(numProtos)}, {}, {0}, rejected},

    // ids that don't match protoIndices matter when inactiveIds is in use.
    {"shortIds",
     {0, 1, 0}, {10, 11}, {11}, rejected},
    {"longIds",
     {0, 1}, {10, 11, 12}, {11}, rejected},
};

UsdStageRefPtr
MakeStage(Case const &c)
{
    UsdStageRefPtr stage = UsdStage::CreateInMemory();
    UsdGeomPointInstancer instancer =
        UsdGeomPointInstancer::Define(stage, instancerPath);
    UsdRelationship prototypes = instancer.CreatePrototypesRel();
    for (SdfPath const &path : protoPaths) {
        UsdGeomCube::Define(stage, path);
        prototypes.AddTarget(path);
    }
    instancer.CreateProtoIndicesAttr().Set(c.protoIndices);
    // The legacy delegate doesn't populate instancers without positions.
    instancer.CreatePositionsAttr().Set(VtVec3fArray(c.protoIndices.size()));
    if (!c.ids.empty()) {
        instancer.CreateIdsAttr().Set(c.ids);
    }
    if (!c.inactiveIds.empty()) {
        instancer.GetPrim().SetMetadata(
            UsdGeomTokens->inactiveIds,
            SdfInt64ListOp::CreateExplicit(c.inactiveIds));
    }
    return stage;
}

// The scene index reports the authored prototype paths; the legacy delegate
// reports generated rprim paths like /Instancer/proto1_B_id0.
size_t
ProtoIndex(SdfPath const &path)
{
    for (size_t i = 0; i < numProtos; ++i) {
        if (protoPaths[i] == path ||
            path.GetName().find("_" + protoPaths[i].GetName() + "_id") !=
                std::string::npos) {
            return i;
        }
    }
    TF_FATAL_ERROR("Unexpected prototype %s", path.GetText());
    return 0;
}

void
Check(const char *api, Case const &c, IndicesByProto const &actual)
{
    for (size_t i = 0; i < numProtos; ++i) {
        TF_VERIFY(actual[i] == c.expected[i],
                  "%s, case '%s', prototype %s: expected %s, got %s",
                  api, c.name, protoPaths[i].GetText(),
                  TfStringify(c.expected[i]).c_str(),
                  TfStringify(actual[i]).c_str());
    }
}

void
SceneIndexTest(Case const &c)
{
    UsdImagingStageSceneIndexRefPtr sceneIndex =
        UsdImagingStageSceneIndex::New();
    sceneIndex->SetStage(MakeStage(c));

    HdInstancerTopologySchema topology = HdInstancerTopologySchema::GetFromParent(
        sceneIndex->GetPrim(instancerPath).dataSource);
    if (!TF_VERIFY(topology)) {
        return;
    }
    HdPathArrayDataSourceHandle prototypes = topology.GetPrototypes();
    HdIntArrayVectorSchema indices = topology.GetInstanceIndices();
    if (!TF_VERIFY(prototypes && indices)) {
        return;
    }

    // The prototypes array may omit fully-inactive prototypes, and the indices
    // array may omit trailing prototypes without instances; both stay aligned
    // with the start of the prototypes array.
    const VtArray<SdfPath> paths = prototypes->GetTypedValue(0.0f);
    TF_VERIFY(indices.GetNumElements() <= paths.size());

    IndicesByProto actual(numProtos);
    for (size_t i = 0; i < indices.GetNumElements() && i < paths.size(); ++i) {
        if (HdIntArrayDataSourceHandle ds = indices.GetElement(i)) {
            actual[ProtoIndex(paths[i])] = ds->GetTypedValue(0.0f);
        }
    }
    Check("UsdImagingStageSceneIndex", c, actual);
}

void
LegacyDelegateTest(Case const &c)
{
    UsdStageRefPtr stage = MakeStage(c);
    Hd_UnitTestNullRenderDelegate renderDelegate;
    std::unique_ptr<HdRenderIndex> renderIndex(
        HdRenderIndex::New(&renderDelegate, HdDriverVector()));
    UsdImagingDelegate delegate(renderIndex.get(), SdfPath::AbsoluteRootPath());
    delegate.Populate(stage->GetPseudoRoot());
    delegate.SetTime(UsdTimeCode::Default());

    IndicesByProto actual(numProtos);
    for (SdfPath const &proto : delegate.GetInstancerPrototypes(instancerPath)) {
        actual[ProtoIndex(proto)] =
            delegate.GetInstanceIndices(instancerPath, proto);
    }
    Check("UsdImagingDelegate", c, actual);
}

} // anonymous namespace

int main()
{
    TfErrorMark mark;
    for (Case const &c : cases) {
        std::cout << "Testing " << c.name << std::endl;
        SceneIndexTest(c);
        LegacyDelegateTest(c);
    }
    if (!mark.IsClean()) {
        std::cout << "FAILED" << std::endl;
        return 1;
    }
    std::cout << "OK" << std::endl;
    return 0;
}
