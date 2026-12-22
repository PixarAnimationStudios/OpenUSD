//
// Copyright 2021 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/imaging/hd/dataSource.h"
#include "pxr/imaging/hd/timeSampleArray.h"

#include "pxr/usd/sdf/assetPath.h"
#include "pxr/usd/sdf/path.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/trace/trace.h"

#include <iostream>

PXR_NAMESPACE_OPEN_SCOPE

HdDataSourceBase::~HdDataSourceBase() = default;

// ---------------------------------------------------------------------------

HdDataSourceBaseHandle
HdContainerDataSource::Get(
    const HdContainerDataSourceHandle &container,
    const HdDataSourceLocator &locator)
{
    if (!container) {
        return nullptr;
    }

    const size_t count = locator.GetElementCount();
    if (count == 0) {
        return container;
    }

    HdDataSourceBaseHandle child;
    HdContainerDataSourceHandle tmp = container;

    for (size_t i = 0; i < count; ++i) {
        child = tmp->Get(locator.GetElement(i));
        if (!child) {
            break;
        }

        if (i < count - 1) {
            tmp = HdContainerDataSource::Cast(child);
            if (!tmp) {
                return nullptr;
            }
        }
    }

    return child;
}

VtValue 
HdSampledDataSource::_GetDefaultValue() 
{ 
    return VtValue(); 
}

// ----------------------------------------------------------------------------

// Wrapper around std::set_union to compute the set-wise union of two
// sorted vectors of sample times.
static std::vector<HdSampledDataSource::Time>
_Union(const std::vector<HdSampledDataSource::Time> &a,
       const std::vector<HdSampledDataSource::Time> &b)
{
    std::vector<HdSampledDataSource::Time> result;
    std::set_union(a.begin(), a.end(),
                   b.begin(), b.end(),
                   std::back_inserter(result));
    return result;
}

// Computes union of contributing sample times from several data sources.
bool
HdGetMergedContributingSampleTimesForInterval(
    const size_t count,
    const HdSampledDataSourceHandle * const inputDataSources,
    const HdSampledDataSource::Time startTime,
    const HdSampledDataSource::Time endTime,
    std::vector<HdSampledDataSource::Time> * const outSampleTimes)
{
    TRACE_FUNCTION();

    bool result = false;

    std::vector<HdSampledDataSource::Time> sampleTimes;

    for (size_t i = 0; i < count; i++) {
        if (!inputDataSources[i]) {
            continue;
        }
        std::vector<HdSampledDataSource::Time> times;
        if (!inputDataSources[i]->GetContributingSampleTimesForInterval(
                startTime, endTime, outSampleTimes ? &times : nullptr)) {
            continue;
        }
        result = true;
        if (!outSampleTimes) {
            continue;
        }
        if (sampleTimes.empty()) {
            sampleTimes = std::move(times);
        } else {
            sampleTimes = _Union(sampleTimes, times);
        }
    }

    if (!result) {
        return false;
    }

    return
        HdGetContributingSampleTimesForInterval(
            sampleTimes.size(), sampleTimes.data(),
            startTime, endTime,
            outSampleTimes);
}

void
HdDebugPrintDataSource(
    std::ostream &s,
    HdDataSourceBaseHandle dataSource,
    int level,
    const HdDebugPrintDataSourceOptions &options)
{
    if (HdContainerDataSourceHandle handle =
            HdContainerDataSource::Cast(dataSource)) {
        if (options.maxDepth == 0) {
            s << std::string(level, '\t') << "...\n";
            return;
        }
        HdDebugPrintDataSourceOptions childOpts = options;
        if (childOpts.maxDepth > 0) {
            --childOpts.maxDepth;
        }
        TfTokenVector nameVec(handle->GetNames());
        std::set<TfToken> names(nameVec.begin(), nameVec.end());
        for (TfToken const &name : names) {
            // null children from a container should be treated as not present
            if (HdDataSourceBaseHandle childhandle = handle->Get(name)) {
                s << std::string(level, '\t') << "[" << name << "]\n";
                HdDebugPrintDataSource(s, childhandle, level+1, childOpts);
            }
        }
    } else if (HdVectorDataSourceHandle handle =
                HdVectorDataSource::Cast(dataSource)) {
        if (options.maxDepth == 0) {
            s << std::string(level, '\t') << "...\n";
            return;
        }
        HdDebugPrintDataSourceOptions childOpts = options;
        if (childOpts.maxDepth > 0) {
            --childOpts.maxDepth;
        }
        size_t nElements = handle->GetNumElements();
        for (size_t i = 0; i < nElements; ++i) {
            s << std::string(level, '\t') << "[" << i << "]\n";
            HdDebugPrintDataSource(s, handle->GetElement(i), level+1, childOpts);
        }
    } else if (HdSampledDataSourceHandle handle =
                HdSampledDataSource::Cast(dataSource)) {
        VtValue value = handle->GetValue(0.0f);
        if (options.suppressArrayValues
                && value.IsArrayValued()
                && value.GetArraySize() > 10
                && !value.IsHolding<VtArray<SdfPath>>()) {
            s << std::string(level, '\t')
              << value.GetArraySize() << " values\n";
        } else {
            if (options.sanitizeAssetPaths && value.IsHolding<SdfAssetPath>()) {
                const SdfAssetPath &assetPath =
                    value.UncheckedGet<SdfAssetPath>();
                if (TfStringStartsWith(assetPath.GetResolvedPath(),
                                       "openvdb-stream://")) {
                    static const SdfAssetPath sanitized(
                        "openvdb-stream://<MEMORY_ADDRESS>",
                        "openvdb-stream://<MEMORY_ADDRESS>");
                    value = VtValue(sanitized);
                } else {
                    // Strip machine-specific resolved paths.
                    value = VtValue(SdfAssetPath(assetPath.GetAssetPath(),
                                                 assetPath.GetAssetPath()));
                }
            }
            s << std::string(level, '\t') << value << "\n";
        }
    } else if (dataSource) {
        s << std::string(level, '\t') << "UNKNOWN\n";
    } else {
        s << std::string(level, '\t') << "NULL\n";
    }
}

void
HdDebugPrintDataSource(
    std::ostream &s,
    HdDataSourceBaseHandle dataSource,
    int level)
{
    HdDebugPrintDataSource(s, dataSource, level, {});
}

void
HdDebugPrintDataSource(HdDataSourceBaseHandle dataSource, int level)
{
    HdDebugPrintDataSource(std::cout, dataSource, level, {});
}

PXR_NAMESPACE_CLOSE_SCOPE
