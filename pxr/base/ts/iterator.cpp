//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/ts/iterator.h"

#include <iostream>

PXR_NAMESPACE_OPEN_SCOPE

namespace {

constexpr double inf = std::numeric_limits<double>::infinity();

// Constants for constructing GfInterval objects
constexpr bool OPEN = false;
constexpr bool CLOSED = true;

bool _SegmentAtEnd(
    const GfInterval& interval,
    const Ts_Segment& segment,
    const bool reversed)
{
    if (reversed) {
        const double t0 = segment.p0[0];
        // When reversed, don't go back in time if we have the earliest
        // post-value needed by the interval.
        if (!interval.Contains(t0) || t0 == interval.GetMin()) {
            return true;
        }
    } else {
        const double t1 = segment.p1[0];
        if (!interval.Contains(t1)) {
            return true;
        }
    }
    return false;
}

bool _SegmentOverlapsInterval(
    const GfInterval& interval,
    const Ts_Segment& segment)
{
    const GfInterval segInterval(segment.p0[0], segment.p1[0], CLOSED, OPEN);
    return !((segInterval & interval).IsEmpty());
}

}  // end anonymous namespace


////////////////////////////////////////////////////////////////
// Ts_SegmentKnotIterator

Ts_SegmentKnotIterator::Ts_SegmentKnotIterator(
    const TsSpline& spline,
    const GfInterval& interval,
    bool reversed /*= false*/)
: Ts_SegmentKnotIterator(Ts_GetSplineData(spline),
                         interval,
                         reversed)
{ }

Ts_SegmentKnotIterator::Ts_SegmentKnotIterator(
    const Ts_SplineData* data,
    const GfInterval& interval,
    bool reversed /*= false*/)
: _data(data)
, _interval(interval)
, _reversed(reversed)
, _atEnd(false)
{
    if (!_data) {
        _atEnd = true;
        return;
    }

    // Save some typing
    const auto& times = _data->times;

    if (times.size() < 2) {
        // There are no segments between knots
        _atEnd = true;
        return;
    }

    _interval &= GfInterval(times.front(), times.back(), CLOSED, OPEN);
    if (_interval.IsEmpty()) {
        _atEnd = true;
        return;
    }

    // XXX: There are slight variations on this if/else block in the knot and
    // segment iterators. It might be nice to unify them one day.
    if (_reversed) {
        // Find the start of the segment we're interested in.
        _timesIt = std::lower_bound(times.begin(), times.end(),
                                    _interval.GetMax());
        if (_timesIt != times.end() &&
            _interval.IsMaxClosed() &&
            *_timesIt == _interval.GetMax())
        {
            // do nothing, this knot is the beginning of the segment
        } else if (_timesIt != times.begin()) {
            --_timesIt;
        }
    } else {
        // Find the start of the segment we're interested in.
        _timesIt = std::upper_bound(times.begin(), times.end(),
                                    _interval.GetMin());
        if (_timesIt != times.begin()) {
            --_timesIt;
        }
    }

    _UpdateSegment();
}

void
Ts_SegmentKnotIterator::_UpdateSegment()
{
    const auto& times = _data->times;

    ptrdiff_t prevIndex = std::distance(times.begin(), _timesIt);

    // Note that nextIndex is safe to use. _atEnd is set to true when _timesIt
    // points to the last knot and _UpdateSegment would have exited early and
    // never reached this point. So we know that there's at least one more knot
    // that nextIndex can safely access.
    ptrdiff_t nextIndex = prevIndex + 1;

    const Ts_TypedKnotData<double> prevKnot =
        _data->GetKnotDataAsDouble(prevIndex);
    const Ts_TypedKnotData<double> nextKnot =
        _data->GetKnotDataAsDouble(nextIndex);

    _segment.p0.Set(prevKnot.time, prevKnot.value);
    _segment.p1.Set(nextKnot.time, nextKnot.GetPreValue());
    _segment.t0 = _segment.p0 +
                  GfVec2d(prevKnot.postTanWidth,
                          prevKnot.postTanWidth * prevKnot.postTanSlope);
    _segment.t1 = _segment.p1 +
                  GfVec2d(-nextKnot.preTanWidth,
                          nextKnot.GetPreTanHeight());
    _segment.SetInterp(prevKnot.nextInterp, _data->curveType);
}

Ts_Segment
Ts_SegmentKnotIterator::operator *() const
{
    return _segment;
}

Ts_SegmentKnotIterator&
Ts_SegmentKnotIterator::operator ++()
{
    if (_SegmentAtEnd(_interval, _segment, _reversed)) {
        _atEnd = true;
        return *this;
    }

    StepForward();
    return *this;
}

bool
Ts_SegmentKnotIterator::StepForward()
{
    // We can't move if we don't have an initialization anchor time.
    if (_interval.IsEmpty()) {
        _atEnd = true;
        return false;
    }

    const auto& times = _data->times;

    if (_reversed) {
        if (_timesIt == times.begin() ||
            std::distance(_timesIt, times.end()) <= 1)
        {
            _atEnd = true;
            return false;
        }
        --_timesIt;
    } else {
        if (std::distance(_timesIt, times.end()) <= 2) {
            _atEnd = true;
            return false;
        }
        ++_timesIt;
    }

    _UpdateSegment();
    _atEnd = !_SegmentOverlapsInterval(_interval, _segment);
    return true;
}

bool
Ts_SegmentKnotIterator::StepBackward()
{
    _reversed = !_reversed;
    const bool success = StepForward();
    _reversed = !_reversed;
    return success;
}

////////////////////////////////////////////////////////////////
// Ts_SegmentIterator

Ts_SegmentIterator::Ts_SegmentIterator(
    const TsSpline& spline,
    const GfInterval& interval)
: Ts_SegmentIterator(Ts_GetSplineData(spline),
                     interval)
{ }

Ts_SegmentIterator::Ts_SegmentIterator(
    const Ts_SplineData* data,
    const GfInterval& interval)
: _data(data)
, _interval(interval)
, _atEnd(false)
{
    if (_interval.IsEmpty() ||
        !_data ||
        _data->times.empty()) {
        // We're done.
        _atEnd = true;
        return;
    }

    const auto& times = _data->times;

    _firstKnotTime = times.front();
    _lastKnotTime = times.back();

    _firstKnotPreValue = _data->GetKnotPreValueAsDouble(0);
    _firstKnotValue = _data->GetKnotValueAsDouble(0);
    _lastKnotPreValue = _data->GetKnotPreValueAsDouble(times.size() - 1);
    _lastKnotValue = _data->GetKnotValueAsDouble(times.size() - 1);

    _preExtrapLooped = _InitExtrapLooping(true);
    _postExtrapLooped = _InitExtrapLooping(false);
    if ((_preExtrapLooped && !_interval.IsMinFinite()) ||
        (_postExtrapLooped && !_interval.IsMaxFinite()))
    {
        TF_CODING_ERROR("Cannot iterate an infinitely looping spline across"
                        " an infinite time interval.");
        _atEnd = true;
        return;
    }

    // Compute the starting iteration.
    _curIteration = 0;
    if (_preExtrapLooped && _interval.GetMin() < _firstKnotTime) {
        const double knotSpan = _lastPreExtrapKnotTime - _firstKnotTime;
        const double offset = _interval.GetMin() - _firstKnotTime;
        _curIteration = int32_t(std::floor(offset / knotSpan));
    } else if (_postExtrapLooped && _interval.GetMin() >= _lastKnotTime) {
        const double knotSpan = _lastKnotTime - _firstPostExtrapKnotTime;
        const double offset = _interval.GetMin() - _lastKnotTime;
        _curIteration = 1 + int32_t(std::floor(offset / knotSpan));
    }

    _minIteration = _maxIteration = 0;
    if (_preExtrapLooped) {
        _minIteration = std::numeric_limits<int32_t>::min();
    }
    if (_postExtrapLooped) {
        _maxIteration = std::numeric_limits<int32_t>::max();
    }

    if (_interval.GetMin() < _firstKnotTime) {
        _splineRegion = (_preExtrapLooped
                         ? TsSourcePreExtrapLoop
                         : TsSourcePreExtrap);
    } else if (_interval.GetMin() < _lastKnotTime) {
        _splineRegion = TsSourceKnotInterp;
    } else {
        _splineRegion = (_postExtrapLooped
                         ? TsSourcePostExtrapLoop
                         : TsSourcePostExtrap);
    }

    _atEnd = false;
    _UpdateKnotIterator();
    _UpdateSegment();
}

bool
Ts_SegmentIterator::_InitExtrapLooping(bool isPre)
{
    // Extrapolation looping behaves as if it were held when there is only
    // one knot in the spline.
    if (_firstKnotTime >= _lastKnotTime) {
        return false;
    }

    const auto &times = _data->times;
    const TsExtrapolation& extrap = isPre ? _data->preExtrapolation
                                          : _data->postExtrapolation;
    if (!extrap.IsLooping()) {
        return false;
    }
    
    // When loopBoundaryTime isn't specified, looping extrap loops over the
    // whole knot region.
    if (!extrap.loopBoundaryTime.has_value()) {
        if (isPre) {
            _lastPreExtrapKnotTime = _lastKnotTime;
            _lastPreExtrapKnotPreValue = _lastKnotPreValue;
        } else {
            _firstPostExtrapKnotTime = _firstKnotTime;
            _firstPostExtrapKnotValue = _firstKnotValue;
        }
        return true;
    }

    const TsTime boundary = extrap.loopBoundaryTime.value();

    // Extrapolation has "held" behavior when loopBoundaryTime is
    // specified and the resulting looped region has size zero.
    if ((isPre && boundary == _firstKnotTime) ||
        (!isPre && boundary == _lastKnotTime))
    {
        return false;
    }

    const auto it = std::lower_bound(times.begin(), times.end(), boundary);
    if (it == times.end() || *it != boundary) {
        // Boundary time doesn't match a knot time, the extrap region
        // will be value block.
        return false;
    }

    // loopBoundaryTime specifies a valid subregion. Set values accordingly.
    const size_t index = std::distance(times.begin(), it);
    if (isPre) {
        _lastPreExtrapKnotTime = boundary;
        _lastPreExtrapKnotPreValue = _data->GetKnotPreValueAsDouble(index);
    } else {
        _firstPostExtrapKnotTime = boundary;
        _firstPostExtrapKnotValue = _data->GetKnotValueAsDouble(index);
    }
    return true;
}

Ts_Segment
Ts_SegmentIterator::operator *() const
{
    return _segment;
}

Ts_SegmentIterator&
Ts_SegmentIterator::operator ++()
{
    if (_SegmentAtEnd(_interval, _segment, /* reversed */ false)) {
        _atEnd = true;
        return *this;
    }

    StepForward();
    return *this;
}

bool
Ts_SegmentIterator::StepForward()
{
    // We can't move if we don't have an initialization anchor time.
    if (_interval.IsEmpty()) {
        return false;
    }

    // If we're advancing out of post-extrapolation, we're done.
    if (_splineRegion == TsSourcePostExtrap) {
        _atEnd = true;
        return false;
    }

    bool initializedKnotIt = false;
    if (_splineRegion == TsSourcePreExtrap) {
        // Advancing out of pre-extrapolation. Assume we're advancing
        // to knot interpolation until proven otherwise.
        _splineRegion = TsSourceKnotInterp;
        _curIteration = 0;
        _initializedKnotItBackward = false;
        initializedKnotIt = true;
        // It's possible that there's only one knot and we're going to
        // advance straight to post-extrap. Update the iterator here, if it
        // starts AtEnd() then there are no knot segments.
        _UpdateKnotIterator();
    } else {
        const bool success =
            _initializedKnotItBackward ? _knotIt.StepBackward()
                                        : _knotIt.StepForward();
        if (!success ||
            !_SegmentOverlapsInterval(_fullKnotRegion, *_knotIt))
        {
            // We don't need to consult _initializedKnotItBackward
            // since this is the top-level iterator, and stepping
            // forward here always means stepping forward in time.
            ++_curIteration;
            _initializedKnotItBackward = false;
            initializedKnotIt = true;
            _UpdateKnotIterator();
        }
    }

    if ((_curIteration > _maxIteration ||
        (initializedKnotIt && _knotIt.AtEnd())) && !_postExtrapLooped)
    {
        _splineRegion = TsSourcePostExtrap;
    }

    _UpdateSegment();
    _atEnd = !_SegmentOverlapsInterval(_interval, _segment);
    return true;
}

bool
Ts_SegmentIterator::StepBackward()
{
    // We can't move if we don't have an initialization anchor time.
    if (_interval.IsEmpty()) {
        return false;
    }

    // If we're advancing out of pre-extrapolation, we're done.
    if (_splineRegion == TsSourcePreExtrap) {
        _atEnd = true;
        return false;
    }

    bool initializedKnotIt = false;
    if (_splineRegion == TsSourcePostExtrap) {
        _splineRegion = TsSourceKnotInterp;
        _curIteration = 0;
        _initializedKnotItBackward = true;
        initializedKnotIt = true;
        _UpdateKnotIterator();
    } else {
        const bool success =
            _initializedKnotItBackward ? _knotIt.StepForward()
                                        : _knotIt.StepBackward();
        if (!success ||
            !_SegmentOverlapsInterval(_fullKnotRegion, *_knotIt))
        {
            // Stepping backward here always means stepping backward
            // in time.
            --_curIteration;
            _initializedKnotItBackward = true;
            initializedKnotIt = true;
            _UpdateKnotIterator();
        }
    }

    if ((_curIteration < _minIteration ||
        (initializedKnotIt && _knotIt.AtEnd())) && !_preExtrapLooped)
    {
        _splineRegion = TsSourcePreExtrap;
    }

    _UpdateSegment();
    _atEnd = !_SegmentOverlapsInterval(_interval, _segment);
    return true;
}

/// Update the knot iterator appropriately.
void
Ts_SegmentIterator::_UpdateKnotIterator()
{
    if (_splineRegion == TsSourcePreExtrap ||
        _splineRegion == TsSourcePostExtrap)
    {
        // This region does not use _knotIt.
        return;
    }

    if (_curIteration > _maxIteration || _curIteration < _minIteration) {
        // Off the end. Reset _knotIt so it will be AtEnd().
        _knotIt = Ts_SegmentKnotIterator();
        return;
    }

    // Figure out the offset to shift the time interval for our
    // current iteration.
    double firstKnotTime = _firstKnotTime;
    double lastKnotTime = _lastKnotTime;
    if (_curIteration < 0) {
        lastKnotTime = _lastPreExtrapKnotTime;
    } else if (_curIteration > 0) {
        firstKnotTime = _firstPostExtrapKnotTime;
    }
    const double knotTimeSpan = lastKnotTime - firstKnotTime;
    const double timeDelta = _curIteration * knotTimeSpan;

    _fullKnotRegion = GfInterval(firstKnotTime, lastKnotTime, CLOSED, OPEN);

    // If we're reversing, we want to shift and flop the interval. Try to do this
    // with a minimal amount of operations to minimize round off error
    // accumulation.
    if (_curIteration < 0) {
        _oscillating = (_data->preExtrapolation.mode == TsExtrapLoopOscillate);
        _valueShift = (_data->preExtrapolation.mode == TsExtrapLoopRepeat
                       ? _curIteration *
                            (_lastPreExtrapKnotPreValue - _firstKnotPreValue)
                       : 0.0);
    } else if (_curIteration > 0) {
        _oscillating = (_data->postExtrapolation.mode == TsExtrapLoopOscillate);
        _valueShift = (_data->postExtrapolation.mode == TsExtrapLoopRepeat
                       ? _curIteration *
                            (_lastKnotValue - _firstPostExtrapKnotValue)
                       : 0.0);
    } else {
        _oscillating = false;
        _valueShift = 0.0;
    }

    const bool oscillateReversing = _oscillating && (_curIteration % 2 != 0);
    _reversing = _initializedKnotItBackward ^ oscillateReversing;
    if (oscillateReversing) {
        // We're reversed, flop things around.
        //
        // The math for the interval is the same as it would be for a simple
        // time value. Let T represent the input time interval.
        //
        // Shift the interval by timeDelta to map times in the current iteration
        // to [firstKnotTime .. lastKnotTime)
        //
        //    shifted_T = T - timeDelta;
        //
        // Shift it further by firstKnotTime to map it to [0 .. knotTimeSpan)
        //
        //    zeroed_T = shiftedT - firstKnotTime;
        //
        // Invert it to get (-knotTimeSpan .. 0]
        //
        //    inverted_T = -zeroedT;
        //
        // Now add knotTimeSpan to shift it to (0 .. knotTimeSpan] again but now
        // it is inverted. Further shift it by firstKnotTime to get the range
        // (firstKnotTime .. lastKnotTime] but now it's inverted.
        //
        // That last shift, (knotTimeSpan + firstKnotTime), simplifies to just
        // lastKnotTime, giving us:
        //
        //    unzeroed_T = invertedT + lastKnotTime;
        //
        // Finally, fix up the open/closed state of the interval to get:
        //
        //    new_T = [unzeroed_T.min .. unzeroedT.max);
        //
        // Putting this all together, we get
        //
        //    new_T = -(T - shift1) + shift2
        // where
        //    shift1 = timeDelta + firstKnotTime
        //    shift2 = lastKnotTime
        //
        // This gives us an interval that includes the knots we should iterate
        // over to generate our segments. Each segment will need to be mapped
        // back through this transformation to get the result segment.
        //
        _shift1 = timeDelta + firstKnotTime;
        _shift2 = lastKnotTime;
        _valueShift = 0.0;  // Oscillating loops never have a value offset
    } else {
        // For the non-reversed case, we can just subtract timeDelta.
        _shift1 = timeDelta;
        _shift2 = 0;
    }

    // Use the loop subregion as the knot iterator interval, with the end
    // open [closed, open) to avoid double-counting at loop boundaries.
    GfInterval knotIterInterval(firstKnotTime, lastKnotTime, CLOSED, OPEN);

    // Rewrite the "min" side of the interval with the min translated to
    // the valid basis of the segment knot iterator if the current knot
    // time span contains _interval.GetMin(). This ensures that the iterator
    // starts at the expected segment. All other sections use the full knot
    // interval, and _atEnd is calculated in _UpdateSegment. Note that we
    // don't need to rewrite the "min" side if the knot iterator is constructed
    // because of StepBackward().
    if (_interval.GetMin() >= (timeDelta + firstKnotTime) &&
        _interval.GetMin() < (timeDelta + firstKnotTime + knotTimeSpan) &&
        !_initializedKnotItBackward)
    {
        if (oscillateReversing) {
            const double t1 = -(_interval.GetMin() - _shift1) + _shift2;
            knotIterInterval.SetMax(t1, OPEN);
        } else {
            knotIterInterval.SetMin(_interval.GetMin() - _shift1);
        }
    }

    _knotIt = Ts_SegmentKnotIterator(_data, knotIterInterval, _reversing);
}

/// Update the segment after the iterators change.
void
Ts_SegmentIterator::_UpdateSegment()
{
    if (_splineRegion == TsSourcePreExtrap) {
        _UpdatePreExtrapSegment();
    } else if (_splineRegion == TsSourcePostExtrap) {
        _UpdatePostExtrapSegment();
    } else {
        _segment = *_knotIt;
        if (_oscillating && (_curIteration % 2 != 0)) {
            // Don't bother shifting the value, reversed loops never have a
            // value offset.
            _segment = -(_segment - _shift2) + _shift1;
        } else {
            // Shift both time and value.
            _segment += GfVec2d(_shift1, _valueShift);
        }
    }
}

void
Ts_SegmentIterator::_UpdatePreExtrapSegment()
{
    // We can only get here for non-looping extrapolation. All non-looping
    // extrapolation is a straight ray to infinity, we just need to determine
    // the slope and the end point.
    const TsExtrapolation& extrap = _data->preExtrapolation;
    TsExtrapMode mode = extrap.mode;

    // We have a case of extrapolation looping that's resolved to an extrap
    // region of held or value block. Set the mode accordingly.
    if (extrap.IsLooping()) {
        if (_firstKnotTime == _lastKnotTime) {
            mode = TsExtrapHeld;
        } else {
            if (TF_VERIFY(extrap.loopBoundaryTime.has_value(),
                          "_UpdatePreExtrapSegment should trigger with "
                          "looping extrap only when loopBoundaryTime has "
                          "a value."))
            {   
                mode = extrap.loopBoundaryTime.value() == _firstKnotTime
                    ? TsExtrapHeld
                    : TsExtrapValueBlock;
            } else {
                mode = TsExtrapValueBlock;
            }
        }
    }

    // The end point is easy.
    GfVec2d endPt(_firstKnotTime, _firstKnotPreValue);

    // The slope depends on the pre-extrapolation mode.
    double slope = 0.0;  // Covers value-block and held extrapolation
    Ts_SegmentInterp interp = (mode == TsExtrapValueBlock
                               ? Ts_SegmentInterp::ValueBlock
                               : Ts_SegmentInterp::PreExtrap);

    if (mode == TsExtrapSloped) {
        slope = _data->preExtrapolation.slope;
    }

    // Short circuit the simple cases here. If this is not linear, or if it
    // is but there's a discontinuity, then we're done.
    if (mode != TsExtrapLinear ||
        _firstKnotPreValue != _firstKnotValue)
    {
        _segment = Ts_Segment{{-inf, slope},
                              {0.0, 0.0},
                              {0.0, 0.0},
                              endPt,
                              interp};
        return;
    }

    // Assuming there's no discontinuity, linear extrapolation uses the same
    // slope as the spline at the first knot. Determining that derivative can be
    // tricky, but we've got a Ts_SegmentKnotIterator that can give us the first
    // knot segment.
    Ts_SegmentKnotIterator tmpKnotIt(_data,
                                     GfInterval(_firstKnotTime, _lastKnotTime),
                                     /*reverse = */false);
    Ts_Segment firstSeg;
    if (tmpKnotIt.AtEnd()) {
        // There was no first knot segment. Slope is 0.0;
        slope = 0.0;
    } else {
        firstSeg= *tmpKnotIt;
        slope = firstSeg._ComputeDerivative(/*u = */0.0);
    }

    _segment = Ts_Segment{{-inf, slope},
                          {0.0, 0.0},
                          {0.0, 0.0},
                          endPt,
                          Ts_SegmentInterp::PreExtrap};
}

void
Ts_SegmentIterator::_UpdatePostExtrapSegment()
{
    // We can only get here for non-looping extrapolation. All non-looping
    // extrapolation is a straight ray to infinity, we just need to determine
    // the slope and the end point.
    const TsExtrapolation& extrap = _data->postExtrapolation;
    TsExtrapMode mode = extrap.mode;

    // We have a case of extrapolation looping that's resolved to an extrap
    // region of held or value block. Set the mode accordingly.
    if (extrap.IsLooping()) {
        if (_firstKnotTime == _lastKnotTime) {
            mode = TsExtrapHeld;
        } else {
            if (TF_VERIFY(extrap.loopBoundaryTime.has_value(),
                          "_UpdatePostExtrapSegment should trigger with "
                          "looping extrap only when loopBoundaryTime has "
                          "a value."))
            {   
                mode = extrap.loopBoundaryTime.value() == _lastKnotTime
                    ? TsExtrapHeld
                    : TsExtrapValueBlock;
            } else {
                mode = TsExtrapValueBlock;
            }
        }
    }

    // The end point is easy.
    GfVec2d endPt(_lastKnotTime, _lastKnotValue);

    // The slope depends on the post-extrapolation mode.
    double slope = 0.0;  // Covers value-block and held extrapolation
    Ts_SegmentInterp interp = (mode == TsExtrapValueBlock
                               ? Ts_SegmentInterp::ValueBlock
                               : Ts_SegmentInterp::PostExtrap);

    if (mode == TsExtrapSloped) {
        slope = _data->postExtrapolation.slope;
    }

    // Short circuit the simple cases here. If this is not linear, or if it
    // is but there's a discontinuity, then we're done.
    if (mode != TsExtrapLinear ||
        _lastKnotPreValue != _lastKnotValue)
    {
        _segment = Ts_Segment{endPt,
                              {0.0, 0.0},
                              {0.0, 0.0},
                              {+inf, slope},
                              interp};
        return;
    }

    // Assuming there's no discontinuity, linear extrpolation uses the same
    // slope as the spline at the last knot. Determining that derivative can be
    // tricky, but we've got a Ts_SegmentKnotIterator that can give us the last
    // knot segment.
    Ts_SegmentKnotIterator tmpKnotIt(_data,
                                     GfInterval(_firstKnotTime, _lastKnotTime),
                                     /*reverse = */true);
    Ts_Segment lastSeg;
    if (tmpKnotIt.AtEnd()) {
        // There was no last knot segment. Slope is 0.0;
        slope = 0.0;
    } else {
        lastSeg= *tmpKnotIt;
        slope = lastSeg._ComputeDerivative(/*u = */1.0);
    }

    _segment = Ts_Segment{endPt,
                          {0.0, 0.0},
                          {0.0, 0.0},
                          {+inf, slope},
                          Ts_SegmentInterp::PostExtrap};
}

PXR_NAMESPACE_CLOSE_SCOPE
