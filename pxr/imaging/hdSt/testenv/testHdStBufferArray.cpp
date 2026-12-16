//
// Copyright 2023 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/imaging/hdSt/unitTestHelper.h"

#include "pxr/imaging/hd/drawingCoord.h"
#include "pxr/imaging/hdSt/bufferArrayRange.h"
#include "pxr/imaging/hdSt/bufferResource.h"
#include "pxr/imaging/hdSt/resourceRegistry.h"
#include "pxr/imaging/hgi/capabilities.h"
#include "pxr/imaging/hgi/hgi.h"
#include "pxr/imaging/hd/renderIndex.h"
#include "pxr/imaging/hd/perfLog.h"
#include "pxr/imaging/hd/tokens.h"
#include "pxr/imaging/hd/vtBufferSource.h"

#include "pxr/imaging/garch/glDebugWindow.h"

#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/iterator.h"
#include "pxr/base/gf/vec3f.h"

#include <algorithm>
#include <iostream>

PXR_NAMESPACE_USING_DIRECTIVE

#define VERIFY_NULL(dict, token)                        \
    TF_VERIFY(dict.count(token.GetString()) == 0);

#define VERIFY_SIZE(dict, token, size)                          \
    TF_VERIFY(dict[token.GetString()] == VtValue(size_t(size)));


static void
PrintPerfCounter(HdPerfLog &perfLog, TfToken const &token)
{
    std::cout << token << " = " << perfLog.GetCounter(token) << "\n";
}

static void
Dump(std::string const &message, VtDictionary dict, HdPerfLog &perfLog)
{
    // These vary between platforms and runs, we don't want them in the diff.
    static const std::unordered_set<std::string> skippedKeys = {
        HdTokens->drawingShader,
        HdTokens->computeShader,
        HdPerfTokens->gpuMemoryUsed,
        HdPerfTokens->uboSize,
        HdPerfTokens->ssboSize,
    };

    // Get the keys in sorted order. This ensures consistent reporting
    // regardless of the sort order of dict.
    std::set<std::string> keys;
    for (const auto& [key, _] : dict) {
        if (!skippedKeys.count(key)) {
            keys.insert(key);
        }
    }

    std::cout << message;
    for (const auto& key: keys) {
        std::cout << key << ", ";
        const VtValue& value = dict[key];
        if (value.IsHolding<size_t>()) {
            std::cout << value.Get<size_t>();
        }
        std::cout << "\n";
    }
    PrintPerfCounter(perfLog, HdPerfTokens->garbageCollected);
    PrintPerfCounter(perfLog, HdPerfTokens->instMeshTopology);
    PrintPerfCounter(perfLog, HdPerfTokens->instBasisCurvesTopology);
    PrintPerfCounter(perfLog, HdPerfTokens->instVertexAdjacency);
    PrintPerfCounter(perfLog, HdPerfTokens->instMeshTopologyRange);
    PrintPerfCounter(perfLog, HdPerfTokens->instBasisCurvesTopologyRange);
}

static void
BasicTest(HdSt_TestDriver & driver)
{
    HdPerfLog& perfLog = HdPerfLog::GetInstance();
    perfLog.Enable();
    perfLog.ResetCounters();

    HdUnitTestDelegate &delegate = driver.GetDelegate();
    HdStResourceRegistrySharedPtr const& resourceRegistry = 
        std::static_pointer_cast<HdStResourceRegistry>(
        delegate.GetRenderIndex().GetResourceRegistry());

    // begin with 0
    VtDictionary dict = resourceRegistry->GetResourceAllocation();
    Dump("----- begin -----\n", dict, perfLog);

    GfMatrix4f identity;
    identity.SetIdentity();

    delegate.AddCube(SdfPath("/cube0"), identity);
    delegate.AddCube(SdfPath("/cube1"), identity);
    delegate.AddGrid(SdfPath("/plane0"), 1, 1, identity);
    delegate.AddGrid(SdfPath("/plane1"), 10, 10, identity);
    delegate.AddGrid(SdfPath("/plane2"), 10, 10, identity);
    delegate.AddGrid(SdfPath("/plane3"), 20, 20, identity);
    delegate.AddCurves(SdfPath("/curves1"), HdTokens->linear, TfToken(), identity);
    delegate.AddCurves(SdfPath("/curves2"), HdTokens->linear, TfToken(), identity);
    driver.Draw();

    // all allocated
    dict = resourceRegistry->GetResourceAllocation();
    Dump("----- allocated -----\n", dict, perfLog);

    // delete a geom
    delegate.Remove(SdfPath("/cube0"));

    // should be same, because we didn't call garbage collection explicitly.
    dict = resourceRegistry->GetResourceAllocation();
    Dump("----- delete a prim -----\n", dict, perfLog);

    // draw triggers garbage collection
    driver.Draw();

    dict = resourceRegistry->GetResourceAllocation();
    Dump("----- garbage collected -----\n", dict, perfLog);

    // delete more
    delegate.Remove(SdfPath("/cube1"));
    delegate.Remove(SdfPath("/plane1"));
    delegate.Remove(SdfPath("/curves1"));

    driver.Draw();

    dict = resourceRegistry->GetResourceAllocation();
    Dump("----- delete more prims -----\n", dict, perfLog);

    // clear all
    delegate.Clear();

    // explicit compaction
    resourceRegistry->GarbageCollect();

    dict = resourceRegistry->GetResourceAllocation();
    Dump("----- clear all -----\n", dict, perfLog);
}

static void
ResizeTest(HdSt_TestDriver & driver)
{
    HdPerfLog& perfLog = HdPerfLog::GetInstance();
    perfLog.Enable();
    perfLog.ResetCounters();

    HdUnitTestDelegate &delegate = driver.GetDelegate();
    HdStResourceRegistrySharedPtr const& registry = 
        std::static_pointer_cast<HdStResourceRegistry>(
        delegate.GetRenderIndex().GetResourceRegistry());

    // layout
    HdBufferSpecVector bufferSpecs;
    bufferSpecs.emplace_back(HdTokens->points,
                             HdTupleType {HdTypeFloatVec3, 1});

    // write
    HdBufferArrayRangeSharedPtr range =
        registry->AllocateNonUniformBufferArrayRange(
            HdTokens->primvar,
            bufferSpecs,
            HdBufferArrayUsageHintBitsVertex);
    // 3 points
    VtArray<GfVec3f> points(3);
    for (int i = 0; i < 3; ++i) points[i] = GfVec3f(i);
    registry->AddSources(range,
                         { std::make_shared<HdVtBufferSource>(
                               HdTokens->points, VtValue(points)) });
    registry->Commit();

    VtDictionary dict = registry->GetResourceAllocation();
    Dump("----- 3 points -----\n", dict, perfLog);

    // resize
    points = VtArray<GfVec3f>(5);
    for (int i = 0; i < 5; ++i) points[i] = GfVec3f(i);
    registry->AddSources(range,
                         { std::make_shared<HdVtBufferSource>(
                               HdTokens->points, VtValue(points)) });
    registry->Commit();

    dict = registry->GetResourceAllocation();
    Dump("----- 5 points -----\n", dict, perfLog);

    // shrink
    points = VtArray<GfVec3f>(4);
    for (int i = 0; i < 4; ++i) points[i] = GfVec3f(i);
    registry->AddSources(range,
                         { std::make_shared<HdVtBufferSource>(
                               HdTokens->points, VtValue(points)) });
    registry->Commit();

    dict = registry->GetResourceAllocation();
    Dump("----- 4 points before GC -----\n", dict, perfLog);

    // GC
    registry->GarbageCollect();

    dict = registry->GetResourceAllocation();
    Dump("----- 4 points after GC -----\n", dict, perfLog);

    // shrink to 0
    points = VtArray<GfVec3f>(0);
    registry->AddSources(range,
                         { std::make_shared<HdVtBufferSource>(
                               HdTokens->points, VtValue(points)) });
    registry->Commit();

    dict = registry->GetResourceAllocation();
    Dump("----- 0 points after GC -----\n", dict, perfLog);
}

static void
MergeTest(HdSt_TestDriver & driver)
{
    HdPerfLog& perfLog = HdPerfLog::GetInstance();
    perfLog.Enable();
    perfLog.ResetCounters();

    HdUnitTestDelegate &delegate = driver.GetDelegate();
    HdStResourceRegistrySharedPtr const& registry = 
        std::static_pointer_cast<HdStResourceRegistry>(
        delegate.GetRenderIndex().GetResourceRegistry());

    // 3 points + normals
    VtArray<GfVec3f> points(3), normals(3);
    for (int i = 0; i < 3; ++i) {
        points[i] = GfVec3f(i);
        normals[i] = GfVec3f(-i);
    }

    TF_VERIFY(perfLog.GetCounter(HdPerfTokens->bufferArrayRangeMigrated) == 0);

    // send points -----------------------------------------------------------
    HdBufferSourceSharedPtrVector sources = {
        std::make_shared<HdVtBufferSource>(
            HdTokens->points, VtValue(points)) };

    // allocate range
    HdBufferSpecVector bufferSpecs;
    HdBufferSpec::GetBufferSpecs(sources, &bufferSpecs);
    HdBufferArrayRangeSharedPtr range =
        registry->AllocateNonUniformBufferArrayRange(
            HdTokens->primvar, bufferSpecs, HdBufferArrayUsageHintBitsVertex);

    registry->AddSources(range, std::move(sources));
    registry->Commit();

    TF_VERIFY(perfLog.GetCounter(HdPerfTokens->bufferArrayRangeMigrated) == 0);
    TF_VERIFY(points == range->ReadData(HdTokens->points));

    // send points + normals -------------------------------------------------
    sources = {
        std::make_shared<HdVtBufferSource>(
            HdTokens->points, VtValue(points)),
        std::make_shared<HdVtBufferSource>(
            HdTokens->normals, VtValue(normals)) };
    bufferSpecs.clear();
    HdBufferSpec::GetBufferSpecs(sources, &bufferSpecs);

    // migrate
    range = registry->UpdateNonUniformBufferArrayRange(
        HdTokens->primvar, range, bufferSpecs,
        /*removedSpecs*/HdBufferSpecVector(), HdBufferArrayUsageHintBitsVertex);

    registry->AddSources(range, std::move(sources));
    registry->Commit();

    TF_VERIFY(perfLog.GetCounter(HdPerfTokens->bufferArrayRangeMigrated) == 1);
    TF_VERIFY(points == range->ReadData(HdTokens->points));
    TF_VERIFY(normals == range->ReadData(HdTokens->normals));

    // send normals ---------------------------------------------------------
    sources = {
        std::make_shared<HdVtBufferSource>(
            HdTokens->normals, VtValue(normals)) };
    bufferSpecs.clear();
    HdBufferSpec::GetBufferSpecs(sources, &bufferSpecs);

    // migrate
    range = registry->UpdateNonUniformBufferArrayRange(
        HdTokens->primvar, range, bufferSpecs,
        /*removedSpecs*/HdBufferSpecVector(), HdBufferArrayUsageHintBitsVertex);

    registry->AddSources(range, std::move(sources));
    registry->Commit();

    TF_VERIFY(perfLog.GetCounter(HdPerfTokens->bufferArrayRangeMigrated) == 1);
    TF_VERIFY(points == range->ReadData(HdTokens->points));
    TF_VERIFY(normals == range->ReadData(HdTokens->normals));
}

static void
BarShareTest(HdSt_TestDriver & driver)
{
    HdPerfLog& perfLog = HdPerfLog::GetInstance();
    perfLog.Enable();
    perfLog.ResetCounters();

    HdBufferArrayRangeContainer barContainer(HdDrawingCoord::DefaultNumSlots);
    HdDrawingCoord drawingCoord;
    drawingCoord.SetInstancePrimvarBaseIndex(HdDrawingCoord::CustomSlotsBegin);

    TF_VERIFY(perfLog.GetCounter(HdPerfTokens->bufferArrayRangeContainerResized) == 0);

    barContainer.Set(drawingCoord.GetConstantPrimvarIndex(), HdBufferArrayRangeSharedPtr());
    barContainer.Set(drawingCoord.GetVertexPrimvarIndex(), HdBufferArrayRangeSharedPtr());
    barContainer.Set(drawingCoord.GetTopologyIndex(), HdBufferArrayRangeSharedPtr());

    // Constant, VertexPrimvar, Topology is allocated by default.
    TF_VERIFY(perfLog.GetCounter(HdPerfTokens->bufferArrayRangeContainerResized) == 0);

    // when ElementPrimvar is requested, the container should be resized.
    barContainer.Set(drawingCoord.GetElementPrimvarIndex(), HdBufferArrayRangeSharedPtr());
    TF_VERIFY(perfLog.GetCounter(HdPerfTokens->bufferArrayRangeContainerResized) == 1);

    // same for instance index
    barContainer.Set(drawingCoord.GetInstanceIndexIndex(), HdBufferArrayRangeSharedPtr());
    TF_VERIFY(perfLog.GetCounter(HdPerfTokens->bufferArrayRangeContainerResized) == 2);

    // IntancePrimvar always comes at the very end. The container will be resized.
    barContainer.Set(drawingCoord.GetInstancePrimvarIndex(/*depth=*/0),
                     HdBufferArrayRangeSharedPtr());
    TF_VERIFY(perfLog.GetCounter(HdPerfTokens->bufferArrayRangeContainerResized) == 3);
}

// Ranges allocated with the align ranges usage must start at an offset that is
// a multiple of the device's offset alignment, for both interleaved and
// non-interleaved (striped) buffer arrays, even when they are aggregated.
static void
RangeAlignmentTest(HdSt_TestDriver & driver)
{
    HdUnitTestDelegate &delegate = driver.GetDelegate();
    HdStResourceRegistrySharedPtr const& registry =
        std::static_pointer_cast<HdStResourceRegistry>(
        delegate.GetRenderIndex().GetResourceRegistry());

    const size_t alignment = registry->GetHgi()->GetCapabilities()->
        GetShaderStorageBufferOffsetAlignment();

    const HdBufferArrayUsageHint usage =
        HdBufferArrayUsageHintBitsStorage |
        HdBufferArrayUsageHintBitsAlignRanges;

    // Ranges of different sizes (sizes that don't line up with the alignment
    // of the element size).
    const int sizes[] = { 3, 5, 1, 7, 4 };
    std::vector<HdBufferArrayRangeSharedPtr> interleaved, striped;
    std::vector<VtVec3fArray> expectedPoints;
    for (int size : sizes) {
        VtVec3fArray points(size);
        VtFloatArray weights(size);
        for (int i = 0; i < size; ++i) {
            points[i] = GfVec3f(size, i, size * 10 + i);
            weights[i] = float(size) + 0.25f * i;
        }
        expectedPoints.push_back(points);

        for (bool isInterleaved : { true, false }) {
            HdBufferSourceSharedPtrVector sources = {
                std::make_shared<HdVtBufferSource>(
                    HdTokens->points, VtValue(points)),
                std::make_shared<HdVtBufferSource>(
                    TfToken("weights"), VtValue(weights)) };
            HdBufferSpecVector specs;
            HdBufferSpec::GetBufferSpecs(sources, &specs);
            HdBufferArrayRangeSharedPtr range = isInterleaved
                ? registry->AllocateShaderStorageBufferArrayRange(
                      HdTokens->primvar, specs, usage)
                : registry->AllocateNonUniformBufferArrayRange(
                      HdTokens->primvar, specs, usage);
            registry->AddSources(range, std::move(sources));
            (isInterleaved ? interleaved : striped).push_back(range);
        }
    }
    registry->Commit();

    // The ranges must have been aggregated, or the test doesn't test much.
    auto firstBuffer = [](HdBufferArrayRangeSharedPtr const &r) {
        return std::static_pointer_cast<HdStBufferArrayRange>(r)->
            GetResources().front().second->GetHandle();
    };
    TF_VERIFY(firstBuffer(interleaved.front()) ==
              firstBuffer(interleaved.back()));
    TF_VERIFY(firstBuffer(striped.front()) == firstBuffer(striped.back()));

    for (size_t i = 0; i < interleaved.size(); ++i) {
        for (HdBufferArrayRangeSharedPtr const & range :
                 { interleaved[i], striped[i] }) {
            // Data is intact (the alignment padding doesn't shift data).
            TF_VERIFY(expectedPoints[i] == range->ReadData(HdTokens->points));

            // Every buffer of the range starts at an aligned offset.
            HdStBufferArrayRangeSharedPtr stRange =
                std::static_pointer_cast<HdStBufferArrayRange>(range);
            for (auto const & res : stRange->GetResources()) {
                const size_t rangeStart = stRange->GetByteOffset(res.first);
                TF_VERIFY(alignment == 0 || rangeStart % alignment == 0,
                          "range %zu of '%s' starts at byte %zu, which isn't "
                          "a multiple of %zu", i, res.first.GetText(),
                          rangeStart, alignment);
            }
        }
    }
}

int main()
{
    GarchGLDebugWindow window("Hd Test", 512, 512);
    window.Init();

    TfErrorMark mark;

    HdSt_TestDriver driver;
    driver.SetupAovs(256, 256);

    BasicTest(driver);

    ResizeTest(driver);

    MergeTest(driver);

    BarShareTest(driver);

    RangeAlignmentTest(driver);

    if (mark.IsClean()) {
        std::cout << "OK" << std::endl;
        return EXIT_SUCCESS;
    } else {
        std::cout << "FAILED" << std::endl;
        return EXIT_FAILURE;
    }
}
