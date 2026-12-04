//
// Copyright 2020 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/dataSourceRelationship.h"

#include "pxr/usdImaging/usdImaging/dataSourceStageGlobals.h"

#include "pxr/imaging/hd/dataSource.h"

#include "pxr/usd/sdf/path.h"
#include "pxr/usd/usd/relationship.h"

#include "pxr/base/vt/value.h"

#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

UsdImagingDataSourceRelationship::UsdImagingDataSourceRelationship(
        const UsdRelationship &usdRel,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
: _usdRel(usdRel)
, _stageGlobals(stageGlobals)
{}

VtValue
UsdImagingDataSourceRelationship::GetValue(
        HdSampledDataSource::Time shutterOffset)
{
    return VtValue(GetTypedValue(shutterOffset));
}

VtArray<SdfPath>
UsdImagingDataSourceRelationship::GetTypedValue(
        HdSampledDataSource::Time shutterOffset)
{
    SdfPathVector paths;
    _usdRel.GetForwardedTargets(&paths);
    VtArray<SdfPath> vtPaths(paths.begin(), paths.end());
    return vtPaths;
}

bool
UsdImagingDataSourceRelationship::GetContributingSampleTimesForInterval(
        HdSampledDataSource::Time startTime,
        HdSampledDataSource::Time endTime,
        std::vector<HdSampledDataSource::Time> *outSampleTimes)
{
    // Relationships are constant across time in USD.
    return false;
}

UsdImagingDataSourceSingleRelationship::UsdImagingDataSourceSingleRelationship(
    const UsdRelationship& usdRel,
    const UsdImagingDataSourceStageGlobals& stageGlobals)
  : _usdRel(usdRel)
  , _stageGlobals(stageGlobals)
{ }

VtValue
UsdImagingDataSourceSingleRelationship::GetValue(
        HdSampledDataSource::Time shutterOffset)
{
    return VtValue(GetTypedValue(shutterOffset));
}

SdfPath
UsdImagingDataSourceSingleRelationship::GetTypedValue(
        HdSampledDataSource::Time /* shutterOffset */)
{
    SdfPathVector paths;
    _usdRel.GetForwardedTargets(&paths);
    for (const SdfPath& path : paths) {
        if (!path.IsEmpty()) {
            return path;
        }
    }
    return SdfPath::EmptyPath();
}

bool
UsdImagingDataSourceSingleRelationship::GetContributingSampleTimesForInterval(
        HdSampledDataSource::Time /* startTime */,
        HdSampledDataSource::Time /* endTime */,
        std::vector<HdSampledDataSource::Time>* /* outSampleTimes */)
{
    // Relationships are constant across time in USD.
    return false;
}

PXR_NAMESPACE_CLOSE_SCOPE
