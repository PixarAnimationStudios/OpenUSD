//
// Copyright 2024 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/ts/knotMap.h"
#include "pxr/base/ts/splineData.h"
#include "pxr/base/ts/knotData.h"
#include "pxr/base/ts/valueTypeDispatch.h"

#include <algorithm>

PXR_NAMESPACE_OPEN_SCOPE


TsKnotMap::TsKnotMap() = default;
TsKnotMap::TsKnotMap(std::initializer_list<TsKnot> knots)
{
    for (const TsKnot &knot : knots)
        insert(knot);
}

TsKnotMap::TsKnotMap(const Ts_SplineData* const data)
{
    if (!data) {
        // Empty spline data. Yield an empty knot map.
        return;
    }

    // Reserve storage for Knot objects.
    const size_t numKnots = data->times.size();
    _knots.reserve(numKnots);

    // Decide whether to do customData lookups.
    const bool haveCustom = !data->customData.empty();

    // Populate Knot objects.
    for (size_t i = 0; i < numKnots; i++)
    {
        VtDictionary knotCustom;

        if (haveCustom)
        {
            // If the time is not in data->customData, knotCustom will be
            // unchanged.
            TfMapLookup(data->customData, data->times[i], &knotCustom);
        }

        // This incurs a virtual method call per knot.  Could be improved, but
        // header dependencies make it not trivial.
        TsKnot knot(
            data->CloneKnotAtIndex(i),
            data->GetValueType(),
            std::move(knotCustom));
        _knots.emplace_back(std::move(knot));
    }
}

TsKnotMap::TsKnotMap(const Ts_SplineData* const data,
                     const GfInterval& interval)
{
    if (!data) {
        // Empty spline data. Yield an empty knot map.
        return;
    }

    auto lowerIt = std::lower_bound(data->times.begin(),
                                    data->times.end(),
                                    interval.GetMin());
    if (lowerIt == data->times.end()) {
        // Nothing in the interval. Yield an empty knot map.
        return;
    }

    if (lowerIt != data->times.begin() && *lowerIt != interval.GetMin()) {
        // The min time is between two knots. Back up to include the knot
        // that starts the segment.
        --lowerIt;
    }

    auto upperIt = std::lower_bound(lowerIt,
                                    data->times.end(),
                                    interval.GetMax());
    if (upperIt != data->times.end()) {
        // If max time is exactly a knot time, then upperIt will refer to that
        // knot. We need to advance it to include that knot. If max time is
        // between two knots, then upperIt refers to the knot at the upper end
        // of the segment. We still need to advance upperIt to include that
        // upper knot.
        ++upperIt;
    }

    // Reserve storage for Knot objects.
    ptrdiff_t numKnots = std::distance(lowerIt, upperIt);
    ptrdiff_t offset = std::distance(data->times.begin(), lowerIt);
    _knots.reserve(numKnots);

    // Decide whether to do customData lookups.
    const bool haveCustom = !data->customData.empty();

    // Populate Knot objects.
    for (ptrdiff_t i = 0; i < numKnots; i++)
    {
        VtDictionary knotCustom;

        ptrdiff_t index = i + offset;

        if (haveCustom)
        {
            // If the time is not in data->customData, knotCustom will be
            // unchanged.
            TfMapLookup(data->customData, data->times[index], &knotCustom);
        }

        // This incurs a virtual method call per knot. Could be improved, but
        // header dependencies make it not trivial.
        TsKnot knot(
            data->CloneKnotAtIndex(index),
            data->GetValueType(),
            std::move(knotCustom));
        _knots.emplace_back(std::move(knot));
    }
}

bool TsKnotMap::operator==(const TsKnotMap &other) const
{
    return _knots == other._knots;
}

bool TsKnotMap::operator!=(const TsKnotMap &other) const
{
    return !(*this == other);
}

TsKnotMap::iterator
TsKnotMap::begin()
{
    return _knots.begin();
}

TsKnotMap::const_iterator
TsKnotMap::begin() const
{
    return _knots.begin();
}

TsKnotMap::const_iterator
TsKnotMap::cbegin() const
{
    return _knots.cbegin();
}

TsKnotMap::iterator
TsKnotMap::end()
{
    return _knots.end();
}

TsKnotMap::const_iterator
TsKnotMap::end() const
{
    return _knots.end();
}

TsKnotMap::const_iterator
TsKnotMap::cend() const
{
    return _knots.cend();
}

TsKnotMap::reverse_iterator
TsKnotMap::rbegin()
{
    return _knots.rbegin();
}

TsKnotMap::const_reverse_iterator
TsKnotMap::rbegin() const
{
    return _knots.rbegin();
}

TsKnotMap::const_reverse_iterator
TsKnotMap::crbegin() const
{
    return _knots.crbegin();
}

TsKnotMap::reverse_iterator
TsKnotMap::rend()
{
    return _knots.rend();
}

TsKnotMap::const_reverse_iterator
TsKnotMap::rend() const
{
    return _knots.rend();
}

TsKnotMap::const_reverse_iterator
TsKnotMap::crend() const
{
    return _knots.crend();
}

size_t TsKnotMap::size() const
{
    return _knots.size();
}

bool TsKnotMap::empty() const
{
    return _knots.empty();
}

void TsKnotMap::reserve(const size_t size)
{
    _knots.reserve(size);
}

void TsKnotMap::clear()
{
    _knots.clear();
}

void TsKnotMap::swap(TsKnotMap &other)
{
    _knots.swap(other._knots);
}

std::pair<TsKnotMap::iterator, bool>
TsKnotMap::insert(const TsKnot &knot)
{
    const iterator lbIt = lower_bound(knot.GetTime());
    if (lbIt != _knots.end() && lbIt->GetTime() == knot.GetTime())
    {
        return std::make_pair(lbIt, false);
    }

    const iterator insIt = _knots.insert(lbIt, knot);
    return std::make_pair(insIt, true);
}

size_t TsKnotMap::erase(const TsTime time)
{
    const iterator lbIt = lower_bound(time);
    if (lbIt == _knots.end() || lbIt->GetTime() != time)
    {
        return 0;
    }

    _knots.erase(lbIt);
    return 1;
}

TsKnotMap::iterator
TsKnotMap::erase(iterator i)
{
    return _knots.erase(i);
}

TsKnotMap::iterator
TsKnotMap::erase(iterator first, iterator last)
{
    return _knots.erase(first, last);
}

TsKnotMap::iterator
TsKnotMap::find(const TsTime time)
{
    const iterator lbIt = lower_bound(time);
    if (lbIt != _knots.end() && lbIt->GetTime() == time)
    {
        return lbIt;
    }

    return _knots.end();
}

TsKnotMap::const_iterator
TsKnotMap::find(const TsTime time) const
{
    const const_iterator lbIt = lower_bound(time);
    if (lbIt != _knots.end() && lbIt->GetTime() == time)
    {
        return lbIt;
    }

    return _knots.end();
}

TsKnotMap::iterator
TsKnotMap::lower_bound(const TsTime time)
{
    return std::partition_point(
        _knots.begin(), _knots.end(),
        [=](const TsKnot &knot)
        { return knot.GetTime() < time; });
}

TsKnotMap::const_iterator
TsKnotMap::lower_bound(const TsTime time) const
{
    return std::partition_point(
        _knots.begin(), _knots.end(),
        [=](const TsKnot &knot)
        { return knot.GetTime() < time; });
}

TsKnotMap::iterator
TsKnotMap::upper_bound(const TsTime time)
{
    return std::partition_point(
        _knots.begin(), _knots.end(),
        [=](const TsKnot &knot)
        { return knot.GetTime() <= time; });
}

TsKnotMap::const_iterator
TsKnotMap::upper_bound(const TsTime time) const
{
    return std::partition_point(
        _knots.begin(), _knots.end(),
        [=](const TsKnot &knot)
        { return knot.GetTime() <= time; });
}

TsKnotMap::iterator
TsKnotMap::FindClosest(const TsTime time)
{
    const const_iterator it =
        const_cast<const TsKnotMap*>(this)->FindClosest(time);

    return _knots.begin() + (it - _knots.cbegin());
}

TsKnotMap::const_iterator
TsKnotMap::FindClosest(const TsTime time) const
{
    // Do we have any knots?
    if (_knots.empty())
    {
        return _knots.end();
    }

    // Find first knot at or after time.
    const const_iterator lbIt = lower_bound(time);

    // If time is before first knot, return first knot.
    if (lbIt == _knots.begin())
    {
        return lbIt;
    }

    // If time is after last knot, return last knot.
    if (lbIt == _knots.end())
    {
        return lbIt - 1;
    }

    // Return exact matches.
    if (lbIt->GetTime() == time)
    {
        return lbIt;
    }

    // Between knots.  Compare distances.  Ties go to the later knot.
    const const_iterator prevIt = lbIt - 1;
    const TsTime prevGap = time - prevIt->GetTime();
    const TsTime nextGap = lbIt->GetTime() - time;
    return (nextGap > prevGap ? prevIt : lbIt);
}

TfType TsKnotMap::GetValueType() const
{
    if (_knots.empty())
    {
        return TfType();
    }

    return _knots[0].GetValueType();
}

GfInterval TsKnotMap::GetTimeSpan() const
{
    // No knots -> empty interval.
    if (_knots.empty())
    {
        return GfInterval();
    }

    // From first to last time.  Closed at both ends.  If there's only one knot,
    // both times will be the same, giving a zero-width but non-empty interval.
    return GfInterval(_knots.begin()->GetTime(), _knots.rbegin()->GetTime());
}

bool TsKnotMap::HasCurveSegments() const
{
    for (size_t i = 0, end = _knots.size(); i + 1 < end; i++)
    {
        if (_knots[i].GetNextInterpolation() == TsInterpCurve)
        {
            return true;
        }
    }

    return false;
}

namespace {

    template <typename T>
    bool _CheckValueOffset(const TsKnot& knot,
                           const double valueOffset)
    {
        // This math looks a little convoluted but there are reasons.
        //
        // - We need to store the value into a variable of type T to convert
        //   overflowing values to infinity.
        //
        // - Neither GfTimeCode nor GfDuration support operator+=(double)
        //
        // - std::isfinite also does not work for GfTimeCode or GfDuration
        //
        // Fortunately everything can cast to and from double.
        T value;

        knot.GetValue(&value);
        value = value + valueOffset;
        if (!std::isfinite(double(value)))
        {
            return false;
        }

        if (knot.IsDualValued()) {
            knot.GetPreValue(&value);
            value = value + valueOffset;

            if (!std::isfinite(double(value)))
            {
                return false;
            }
        }

        return true;  // The knot is ok
    }

    template <typename T>
    struct _RepeatInfinityChecker
    {
        void operator()(
            const TsKnotMap::KnotVec& repeatedKnots,
            const TsTime timeOffset,
            const double valueOffset,
            const unsigned int preCount,
            const unsigned int postCount,
            bool* foundInfinity)
        {
            TsTime minTimeOffset = -timeOffset * preCount;
            TsTime maxTimeOffset = timeOffset * (postCount + 1);

            TsTime repeatStartTime = repeatedKnots.front().GetTime();
            if (!std::isfinite(repeatStartTime + minTimeOffset) ||
                !std::isfinite(repeatStartTime + maxTimeOffset))
            {
                *foundInfinity = true;
                return;
            }

            double minValueOffset = -valueOffset * preCount;
            double maxValueOffset = valueOffset * postCount;

            for (const TsKnot& knot : repeatedKnots) {
                if (!_CheckValueOffset<T>(knot, minValueOffset) ||
                    !_CheckValueOffset<T>(knot, maxValueOffset))
                {
                    *foundInfinity = true;
                    return;
                }
            }

            // One last check. The first knot will be duplicated at the very
            // last end of the last iteration (i.e., the beginning of the next
            // iteration).
            maxValueOffset = valueOffset * (postCount + 1);
            const TsKnot& lastKnot = repeatedKnots.front();
            if (!_CheckValueOffset<T>(lastKnot, maxValueOffset))
            {
                * foundInfinity = true;
                return;
            }

            *foundInfinity = false;
            return;
        }
    };

    template <typename T>
    void _OffsetKnot(TsKnot& knot,
                     TsTime timeOffset,
                     double valueOffset)
    {
        knot.SetTime(knot.GetTime() + timeOffset);

        T value;
        knot.GetValue(&value);
        knot.SetValue(T(value + valueOffset));

        if (knot.IsDualValued()) {
            knot.GetPreValue(&value);
            knot.SetPreValue(T(value + valueOffset));
        }
    }

    template <typename T>
    struct _RepeatInserter
    {
        void operator()(
            TsKnotMap& knotMap,
            const TsKnotMap::KnotVec& repeatedKnots,
            const TsTime timeOffset,
            const double valueOffset,
            const unsigned int preCount,
            const unsigned int postCount)
        {
            for (int n = -int(preCount); n <= int(postCount); ++n) {
                // Skip the repeated region itself.
                if (n == 0) continue;

                const TsTime repeatTimeOffset = timeOffset * n;
                const double repeatValueOffset = valueOffset * n;
                for (TsKnot knot : repeatedKnots) {
                    _OffsetKnot<T>(knot, repeatTimeOffset, repeatValueOffset);
                    knotMap.insert(knot);
                }
            }

            // Insert a copy of the first knot at the very end
            const TsTime repeatTimeOffset = timeOffset * (postCount + 1);
            const double repeatValueOffset = valueOffset * (postCount + 1);
            TsKnot knot = repeatedKnots.front();
            _OffsetKnot<T>(knot, repeatTimeOffset, repeatValueOffset);
            knotMap.insert(knot);
        }
    };
}

bool TsKnotMap::RepeatInterval(TsTime repeatStart,
                               TsTime repeatEnd,
                               unsigned int preCount,
                               unsigned int postCount,
                               double valueOffset)
{
    // Validate the inputs
    const TsTime timeOffset = repeatEnd - repeatStart;
    if (timeOffset <= 0) {
        TF_RUNTIME_ERROR("repeatEnd must be greater than repeatStart.");
        return false;
    }

    if (!std::isfinite(repeatStart) ||
        !std::isfinite(repeatEnd) ||
        !std::isfinite(valueOffset))
    {
        TF_RUNTIME_ERROR("repeatStart, repeatEnd, and valueOffset must all be"
                         " finite.");
        return false;
    }

    const iterator iterRepeatStart = find(repeatStart);
    if (iterRepeatStart == end()) {
        TF_RUNTIME_ERROR("repeatStart must be the time of a knot in the"
                         " knot map.");
        return false;
    }

    // The inputs appear to be valid
    if (preCount == 0 && postCount == 0) {
        // We successfully did nothing.
        return true;
    }

    const iterator iterRepeatEnd = lower_bound(repeatEnd);

    // Modifying the _knots array may invalidate these iterators, so
    // make a copy of the knots to be repeated.
    KnotVec repeatedKnots{iterRepeatStart, iterRepeatEnd};

    // Before we make any changes, verify that we're not going to generate any
    // infinities.
    bool foundInfinity = false;
    TsDispatchToValueTypeTemplate<_RepeatInfinityChecker>(
        GetValueType(),
        repeatedKnots,
        timeOffset,
        valueOffset,
        preCount,
        postCount,
        &foundInfinity);

    if (foundInfinity) {
        TF_RUNTIME_ERROR("Repeated knots would have infinite times or values.");
        return false;
    }

    TsTime overwriteStart = repeatStart - timeOffset * preCount;
    TsTime overwriteEnd = repeatStart + timeOffset * (postCount + 1);

    // Erase everything in [repeatEnd, overwriteEnd]: the post-repeats, plus
    // any existing knot at the time where the final start-knot copy goes
    // (the knot at repeatEnd when postCount is 0). This invalidates
    // iterRepeatEnd.
    iterator iterOverwriteEnd = upper_bound(overwriteEnd);
    erase(iterRepeatEnd, iterOverwriteEnd);

    // Maybe erase the pre-repeats
    if (preCount > 0) {
        iterator iterOverwriteStart = lower_bound(overwriteStart);
        erase(iterOverwriteStart, iterRepeatStart);
    }

    // Dispatch based on value type
    TsDispatchToValueTypeTemplate<_RepeatInserter>(
        GetValueType(),
        *this,
        repeatedKnots,
        timeOffset,
        valueOffset,
        preCount,
        postCount);

    return true;
}

std::ostream& operator<<(std::ostream& out, const TsKnotMap& knotMap)
{
    
    if (knotMap.empty()) {
        out << "KnotMap {}";
    } else {
        out << "KnotMap (valueType="
            << knotMap.GetValueType().GetTypeName()
            << ") {\n";

        for (auto it = knotMap.cbegin(); it != knotMap.cend(); ++it) {
            out << *it << "\n";
        }
        out << "}";
    }

    return out;
}


PXR_NAMESPACE_CLOSE_SCOPE
