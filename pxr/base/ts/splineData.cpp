//
// Copyright 2024 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/gf/timeCode.h"
#include "pxr/base/ts/splineData.h"
#include "pxr/base/ts/spline.h"
#include "pxr/base/ts/valueTypeDispatch.h"
#include "pxr/base/tf/diagnostic.h"

PXR_NAMESPACE_OPEN_SCOPE

namespace
{
    template <typename T>
    struct _Creator
    {
        void operator()(Ts_SplineData** dataOut)
        {
            *dataOut = new Ts_TypedSplineData<T>();
        }
    };
}

// static
Ts_SplineData* Ts_SplineData::Create(
    const TfType valueType,
    const Ts_SplineData* const overallParamSource)
{
    // If type wasn't specified, use double.
    const TfType actualType = (valueType ? valueType : Ts_GetType<double>());

    // Create the specific subtype.
    Ts_SplineData *result = nullptr;
    TsDispatchToStorageValueTypeTemplate<_Creator>(
        actualType, &result);

    // Calling code should always have verified supported value type.
    if (!result)
    {
        return nullptr;
    }

    // Fill in default values that aren't built into the member types.  This
    // static method serves as our constructor, so we need these explicitly.
    result->curveType = TsCurveTypeBezier;
    result->valueType = actualType;

    // Write the flag that indicates whether this is real or temporary data.
    result->isTyped = bool(valueType);

    // If we are being created to replace temporary data, copy overall members.
    if (overallParamSource)
    {
        result->curveType = overallParamSource->curveType;
        result->preExtrapolation = overallParamSource->preExtrapolation;
        result->postExtrapolation = overallParamSource->postExtrapolation;
    }

    return result;
}

Ts_SplineData::~Ts_SplineData() = default;

TsTime Ts_SplineData::GetPreExtrapTime() const
{
    if (times.empty()) {
        TF_CODING_ERROR("GetPreExtrapTime called on spline with no knots.");
        return 0.0;
    }

    return times.front();
}

TsTime Ts_SplineData::GetPostExtrapTime() const
{
    if (times.empty()) {
        TF_CODING_ERROR("GetPostExtrapTime called on spline with no knots.");
        return 0.0;
    }

    return times.back();
}

double Ts_SplineData::GetPreExtrapValue() const
{
    if (times.empty()) {
        TF_CODING_ERROR("GetPreExtrapValue called on spline with no knots.");
        return 0.0;
    }

    return GetKnotPreValueAsDouble(0);
}

double Ts_SplineData::GetPostExtrapValue() const
{
    if (times.empty()) {
        TF_CODING_ERROR("GetPostExtrapValue called on spline with no knots.");
        return 0.0;
    }

    return GetKnotValueAsDouble(times.size() - 1);
}
    
Ts_SplineData*
Ts_GetSplineData(TsSpline &spline)
{
    return spline._data.get();
}

const Ts_SplineData*
Ts_GetSplineData(const TsSpline &spline)
{
    return spline._data.get();
}


PXR_NAMESPACE_CLOSE_SCOPE
