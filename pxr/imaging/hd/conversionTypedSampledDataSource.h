//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_IMAGING_HD_CONVERSION_TYPED_SAMPLED_DATA_SOURCE_H
#define PXR_IMAGING_HD_CONVERSION_TYPED_SAMPLED_DATA_SOURCE_H

#include "pxr/pxr.h"

#include "pxr/imaging/hd/dataSource.h"

#include <vector>

PXR_NAMESPACE_OPEN_SCOPE

///
/// \class HdConversionTypedSampledDataSource
///
/// A data source whose values are the result of applying the function
/// Func to the values of the given input data source. Func must be a
/// function pointer of signature U(const T&) where the input data source
/// is an HdTypedSampledDataSource<T>.
///
/// The input data source must not be null. Use
/// HdConvertTypedSampledDataSource to handle null inputs.
///
template<typename T, typename U, U (*Func)(const T&)>
class HdConversionTypedSampledDataSource : public HdTypedSampledDataSource<U>
{
public:
    HD_DECLARE_DATASOURCE(HdConversionTypedSampledDataSource);

    using InputHandle = typename HdTypedSampledDataSource<T>::Handle;
    using Time = HdSampledDataSource::Time;

    VtValue GetValue(const Time shutterOffset) override
    {
        return VtValue(GetTypedValue(shutterOffset));
    }

    U GetTypedValue(const Time shutterOffset) override
    {
        return Func(_input->GetTypedValue(shutterOffset));
    }

    bool GetContributingSampleTimesForInterval(
        const Time startTime,
        const Time endTime,
        std::vector<Time> * const outSampleTimes) override
    {
        return _input->GetContributingSampleTimesForInterval(
            startTime, endTime, outSampleTimes);
    }

private:
    HdConversionTypedSampledDataSource(InputHandle const &input)
      : _input(input)
    {
    }

    InputHandle const _input;
};

///
/// Returns a data source whose values are the result of applying the
/// function Func to the values of the given data source. Func must be
/// a function pointer of signature U(const T&) where the given data
/// source is an HdTypedSampledDataSource<T> and the result is an
/// HdTypedSampledDataSource<U>.
///
/// Returns nullptr if the given data source is null.
///
/// Example:
///
/// \code
/// static float _ToFloat(const double &v) { return float(v); }
///
/// HdFloatDataSourceHandle const ds =
///     HdConvertTypedSampledDataSource<double, float, &_ToFloat>(
///         doubleDs);
/// \endcode
///
template<typename T, typename U, U (*Func)(const T&)>
typename HdTypedSampledDataSource<U>::Handle
HdConvertTypedSampledDataSource(
    typename HdTypedSampledDataSource<T>::Handle const &ds)
{
    if (!ds) {
        return nullptr;
    }
    return HdConversionTypedSampledDataSource<T, U, Func>::New(ds);
}

PXR_NAMESPACE_CLOSE_SCOPE

#endif
