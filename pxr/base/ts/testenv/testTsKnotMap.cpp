//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"

#include "pxr/base/ts/knot.h"
#include "pxr/base/ts/knotMap.h"
#include "pxr/base/ts/types.h"
#include "pxr/base/ts/valueTypeDispatch.h"

#include "pxr/base/gf/interval.h"
#include "pxr/base/tf/diagnosticLite.h"
#include "pxr/base/tf/enum.h"
#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/vt/dictionary.h"
#include "pxr/base/vt/value.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

template <typename T>
struct SetKnotValues
{
    void operator()(TsKnot* knot, double value,
                    std::optional<double> preValue)
    {
        knot->SetValue(T(value));
        if (preValue) {
            knot->SetPreValue(T(*preValue));
        }
    }
};


// Makes a knot of any supported value type. The knot is dual-valued if
// preValue is given.
static TsKnot
MakeTypedKnot(
    const TfType& type, TsTime time, double value, TsInterpMode interp,
    std::optional<double> preValue = std::nullopt)
{
    TsKnot knot(type);
    knot.SetTime(time);
    knot.SetNextInterpolation(interp);
    TsDispatchToValueTypeTemplate<SetKnotValues>(
        type, &knot, value, preValue);
    return knot;
}

// Short wrapper to make a double valued knot.
static TsKnot
MakeKnot(
    TsTime time, double value, TsInterpMode interp = TsInterpHeld,
    std::optional<double> preValue = std::nullopt)
{
    return MakeTypedKnot(TfType::Find<double>(), time, value,
                         interp, preValue);
}

using TimeVec = std::vector<TsTime>;

static TimeVec
Times(const TsKnotMap& knots)
{
    TimeVec times;
    for (const TsKnot& knot : knots) {
        times.push_back(knot.GetTime());
    }
    return times;
}

static void
TestConstructionAndSize()
{
    TsKnotMap empty;
    TF_VERIFY(empty.empty());
    TF_VERIFY(empty.size() == 0);
    TF_VERIFY(empty.begin() == empty.end());

    // Initializer-list construction is unique and sorted by time. The first
    // knot at a given time wins.
    TsKnotMap knots{MakeKnot(3, 30), MakeKnot(1, 10), MakeKnot(2, 20),
                    MakeKnot(1, 99)};
    TF_VERIFY(knots.size() == 3);
    TF_VERIFY(!knots.empty());
    TF_VERIFY((Times(knots) == TimeVec{1, 2, 3}), "%s",
              TfStringify(knots).c_str());
    double value = 0;
    knots.find(1)->GetValue(&value);
    TF_VERIFY(value == 10, "value = %g", value);

    knots.clear();
    TF_VERIFY(knots.empty());

    TsKnotMap a{MakeKnot(1, 1)};
    TsKnotMap b{MakeKnot(5, 5), MakeKnot(6, 6)};
    a.swap(b);
    TF_VERIFY((Times(a) == TimeVec{5, 6}));
    TF_VERIFY((Times(b) == TimeVec{1}));
}

static void
TestEquality()
{
    TsKnotMap a{MakeKnot(1, 1), MakeKnot(2, 2)};
    TsKnotMap b{MakeKnot(1, 1), MakeKnot(2, 2)};
    TF_VERIFY(a == b);
    TF_VERIFY(!(a != b));

    // Different value.
    TsKnotMap c{MakeKnot(1, 1), MakeKnot(2, 3)};
    TF_VERIFY(a != c);

    // Different time.
    TsKnotMap d{MakeKnot(1, 1), MakeKnot(2.5, 2)};
    TF_VERIFY(a != d);

    // Different size.
    TsKnotMap e{MakeKnot(1, 1)};
    TF_VERIFY(a != e);

    // Different custom data on one knot.
    TsKnot withData = MakeKnot(2, 2);
    withData.SetCustomDataByKey("key", VtValue(1));
    TsKnotMap f{MakeKnot(1, 1), withData};
    TF_VERIFY(a != f);

    // Different value type.
    TsFloatKnot floatKnot;
    floatKnot.SetTime(1);
    floatKnot.SetValue(1.0f);
    TF_VERIFY(TsKnotMap{floatKnot} != TsKnotMap{MakeKnot(1, 1)});

    // Different interpolation mode.
    TsKnotMap g{MakeKnot(1, 1, TsInterpLinear), MakeKnot(2, 2)};
    TF_VERIFY(a != g);

    TF_VERIFY(TsKnotMap() == TsKnotMap());
}

static void
TestInsert()
{
    TsKnotMap knots;

    auto result = knots.insert(MakeKnot(2, 20));
    TF_VERIFY(result.second);
    TF_VERIFY(result.first->GetTime() == 2);

    // Inserting out of order keeps the map sorted.
    knots.insert(MakeKnot(3, 30));
    knots.insert(MakeKnot(1, 10));
    TF_VERIFY((Times(knots) == TimeVec{1, 2, 3}));

    // Inserting at an existing time changes nothing and returns the existing
    // knot.
    result = knots.insert(MakeKnot(2, 99));
    TF_VERIFY(!result.second);
    double value = 0;
    result.first->GetValue(&value);
    TF_VERIFY(value == 20, "value = %g", value);
    TF_VERIFY(knots.size() == 3);
}

static void
TestErase()
{
    const TsKnotMap original{MakeKnot(1, 1), MakeKnot(2, 2), MakeKnot(3, 3),
                             MakeKnot(4, 4), MakeKnot(5, 5)};

    // erase(time)
    TsKnotMap knots = original;
    TF_VERIFY(knots.erase(3) == 1);
    TF_VERIFY(knots.erase(3) == 0);
    TF_VERIFY(knots.erase(3.5) == 0);
    TF_VERIFY((Times(knots) == TimeVec{1, 2, 4, 5}));

    // erase(iterator) returns the following knot.
    knots = original;
    TsKnotMap::iterator next = knots.erase(knots.find(2));
    TF_VERIFY(next != knots.end() && next->GetTime() == 3);
    TF_VERIFY((Times(knots) == TimeVec{1, 3, 4, 5}));
    next = knots.erase(knots.find(5));
    TF_VERIFY(next == knots.end());

    // erase(first, last) is half-open and returns last.
    knots = original;
    next = knots.erase(knots.find(2), knots.find(4));
    TF_VERIFY(next != knots.end() && next->GetTime() == 4);
    TF_VERIFY((Times(knots) == TimeVec{1, 4, 5}));

    // Erasing an empty range is a no-op.
    knots = original;
    knots.erase(knots.find(2), knots.find(2));
    TF_VERIFY(knots == original);

    // Erasing through end().
    knots.erase(knots.find(3), knots.end());
    TF_VERIFY((Times(knots) == TimeVec{1, 2}));
}

static void
TestSearching()
{
    const TsKnotMap knots{MakeKnot(1, 1), MakeKnot(2, 2), MakeKnot(4, 4)};
    const TsKnotMap empty;

    // find: exact matches only.
    TF_VERIFY(knots.find(2) != knots.end() && knots.find(2)->GetTime() == 2);
    TF_VERIFY(knots.find(3) == knots.end());
    TF_VERIFY(knots.find(0) == knots.end());
    TF_VERIFY(knots.find(5) == knots.end());
    TF_VERIFY(empty.find(1) == empty.end());

    // lower_bound: first knot at or after the time.
    TF_VERIFY(knots.lower_bound(2)->GetTime() == 2);
    TF_VERIFY(knots.lower_bound(3)->GetTime() == 4);
    TF_VERIFY(knots.lower_bound(-100)->GetTime() == 1);
    TF_VERIFY(knots.lower_bound(4.5) == knots.end());
    TF_VERIFY(empty.lower_bound(0) == empty.end());

    // upper_bound: first knot strictly after the time.
    TF_VERIFY(knots.upper_bound(2)->GetTime() == 4, "exact match is skipped");
    TF_VERIFY(knots.upper_bound(1.5)->GetTime() == 2);
    TF_VERIFY(knots.upper_bound(-100)->GetTime() == 1);
    TF_VERIFY(knots.upper_bound(4) == knots.end());
    TF_VERIFY(knots.upper_bound(100) == knots.end());
    TF_VERIFY(empty.upper_bound(0) == empty.end());

    // Non-const versions.
    TsKnotMap mutableKnots = knots;
    TF_VERIFY(mutableKnots.lower_bound(2) == mutableKnots.begin() + 1);
    TF_VERIFY(mutableKnots.upper_bound(2) == mutableKnots.begin() + 2);

    // FindClosest: nearest knot, ties go to the later knot.
    TF_VERIFY(knots.FindClosest(2)->GetTime() == 2);
    TF_VERIFY(knots.FindClosest(1.4)->GetTime() == 1);
    TF_VERIFY(knots.FindClosest(1.6)->GetTime() == 2);
    TF_VERIFY(knots.FindClosest(1.5)->GetTime() == 2, "tie goes to later");
    TF_VERIFY(knots.FindClosest(3)->GetTime() == 4, "tie goes to later");
    TF_VERIFY(knots.FindClosest(-100)->GetTime() == 1);
    TF_VERIFY(knots.FindClosest(100)->GetTime() == 4);
    TF_VERIFY(empty.FindClosest(1) == empty.end());
}

static void
TestIteration()
{
    TsKnotMap knots{MakeKnot(3, 3), MakeKnot(1, 1), MakeKnot(2, 2)};

    TF_VERIFY((Times(knots) == TimeVec{1, 2, 3}));

    TimeVec reversed;
    for (auto it = knots.rbegin(); it != knots.rend(); ++it) {
        reversed.push_back(it->GetTime());
    }
    TF_VERIFY((reversed == TimeVec{3, 2, 1}));

    const TsKnotMap& constKnots = knots;
    TF_VERIFY(constKnots.cbegin() == constKnots.begin());
    TF_VERIFY(constKnots.cend() == constKnots.end());
    TF_VERIFY(constKnots.crbegin() == constKnots.rbegin());
    TF_VERIFY(constKnots.crend() == constKnots.rend());
}

static void
TestQueries()
{
    // GetValueType
    TsKnotMap empty;
    TF_VERIFY(empty.GetValueType().IsUnknown());

    TF_VERIFY(TsKnotMap{MakeKnot(1, 1)}.GetValueType() == TfType::Find<double>());

    TsFloatKnot floatKnot;
    floatKnot.SetTime(1);
    TF_VERIFY(TsKnotMap{floatKnot}.GetValueType() == TfType::Find<float>());

    // GetTimeSpan
    TF_VERIFY(empty.GetTimeSpan().IsEmpty());
    TF_VERIFY(TsKnotMap{MakeKnot(2, 1)}.GetTimeSpan() == GfInterval(2, 2));
    TsKnotMap knots{MakeKnot(5, 1), MakeKnot(-1, 1), MakeKnot(3, 1)};
    TF_VERIFY(knots.GetTimeSpan() == GfInterval(-1, 5));

    // HasCurveSegments: only the next-interpolation of non-final knots counts.
    TF_VERIFY(!empty.HasCurveSegments());
    TF_VERIFY(!TsKnotMap{MakeKnot(1, 1, TsInterpCurve)}.HasCurveSegments(),
              "a final knot's interpolation does not define a segment");
    TF_VERIFY(!TsKnotMap({MakeKnot(1, 1, TsInterpHeld),
                          MakeKnot(2, 1, TsInterpLinear),
                          MakeKnot(3, 1, TsInterpCurve)}).HasCurveSegments());
    TF_VERIFY(TsKnotMap({MakeKnot(1, 1, TsInterpHeld),
                         MakeKnot(2, 1, TsInterpCurve),
                         MakeKnot(3, 1, TsInterpHeld)}).HasCurveSegments());
}

// Return a vector of all the supported TfTypes:
// { TfType::Find<double>(), TfType::Find<float>(), ... }
static std::vector<TfType>
AllValueTypes()
{
#define _TF_TYPE_CLAUSE(unused, tuple)                  \
    TfType::Find<TS_SPLINE_VALUE_CPP_TYPE(tuple)>(),

    return
        {
            TF_PP_SEQ_FOR_EACH(_TF_TYPE_CLAUSE,
                               ~,
                               TS_SPLINE_SUPPORTED_VALUE_TYPES)
        };
    
#undef _TF_TYPE_CLAUSE
}

// Builds a knot map with knots at the given times.
static TsKnotMap
BuildKnotMap(const TfType& type, const std::vector<TsTime>& times, bool dual)
{
    TsKnotMap knots;
    for (TsTime time : times) {
        const TsInterpMode interp =
            time == 2 ? TsInterpCurve :
            time == 3 ? TsInterpLinear : TsInterpHeld;
        const double value = time * 0.5 + 1;
        TsKnot knot = MakeTypedKnot(
            type, time, value, interp,
            dual ? std::optional<double>(value - 0.5) : std::nullopt);
        if (time == 3) {
            knot.SetCustomDataByKey("k", VtValue(7));
        }
        knots.insert(knot);
    }
    return knots;
}

// Writes a compact, one-line-per-knot text form of the knot map:
//   {time}: [Pre {preValue}, ]{value}, {nextInterp}, {preTanWidth},
//   {preTanSlope}, {postTanWidth}, {postTanSlope}
// followed by an indented custom data line if the knot has custom data.
static void
WriteKnotMap(std::ostream& out, const TsKnotMap& knots)
{
    for (const TsKnot& knot : knots) {
        VtValue value, preValue, preSlope, postSlope;
        knot.GetValue(&value);
        knot.GetPreTanSlope(&preSlope);
        knot.GetPostTanSlope(&postSlope);

        out << knot.GetTime() << ": ";
        if (knot.IsDualValued()) {
            knot.GetPreValue(&preValue);
            out << "Pre " << preValue << ", ";
        }
        out << value << ", "
            << TfEnum::GetName(knot.GetNextInterpolation()).substr(8) << ", "
            << knot.GetPreTanWidth() << ", " << preSlope << ", "
            << knot.GetPostTanWidth() << ", " << postSlope << "\n";

        const VtDictionary customData = knot.GetCustomData();
        if (!customData.empty()) {
            out << "    customData " << customData << "\n";
        }
    }
}

// Applies RepeatInterval to a matrix of knot maps and writes each result to
// the output stream, to be compared against a baseline.
static void
TestRepeatIntervalBaseline(std::ostream& out)
{
    const std::map<std::string, std::vector<TsTime>> layouts = {
        // Knots before, inside, at the end of, and after the loop region.
        {"full", {-5, 0, 2, 3, 4, 5, 6, 9}},
        // No knot at repeatEnd.
        {"noEndKnot", {-5, 0, 2, 3, 5, 6, 9}},
        // Gaps: no knots at most overwrite boundaries, one far knot after.
        {"sparse", {-5, 2, 3, 9}},
        // Only the prototype.
        {"protoOnly", {2, 3}},
        // A single knot.
        {"single", {2}},
    };
    const std::vector<std::pair<unsigned, unsigned>> counts = {
        {0, 0}, {1, 0}, {0, 1}, {2, 0}, {0, 2}, {1, 1}, {2, 3}};
    const std::vector<double> offsets = {0.0, 1.5, -2.25};

    TF_AXIOM(AllValueTypes().size() == 5);
    for (const TfType& type : AllValueTypes()) {
        for (const auto& layout : layouts) {
            for (bool dual : {false, true}) {
                for (const auto& count : counts) {
                    for (double offset : offsets) {
                        const std::string label = TfStringPrintf(
                            "%s layout=%s dual=%d pre=%u post=%u offset=%g",
                            type.GetTypeName().c_str(),
                            layout.first.c_str(), dual, count.first,
                            count.second, offset);
                        const TsKnotMap original =
                            BuildKnotMap(type, layout.second, dual);
                        TsKnotMap knots = original;
                        const bool ok = knots.RepeatInterval(
                            2.0, 4.0, count.first, count.second, offset);
                        TF_VERIFY(ok, "%s: RepeatInterval returned false",
                                  label.c_str());
                        if (count.first == 0 && count.second == 0) {
                            TF_VERIFY(knots == original,
                                      "%s: RepeatInterval changed the knots",
                                      label.c_str());
                        }
                        out << "=== " << label << "\n";
                        WriteKnotMap(out, knots);
                    }
                }
            }
        }
    }
}

static double
MaxFinite(const TfType& type)
{
    if (type == TfType::Find<float>()) {
        return std::numeric_limits<float>::max();
    }
    if (type == TfType::Find<GfHalf>()) {
        return std::numeric_limits<GfHalf>::max();
    }
    // double, GfTimeCode, and GfDuration all store doubles.
    return std::numeric_limits<double>::max();
}

// RepeatInterval must fail with a coding error and leave the map untouched.
static void
CheckRepeatFails(const std::string& label, const TsKnotMap& input,
                 TsTime start, TsTime end, unsigned pre, unsigned post,
                 double offset)
{
    TsKnotMap knots = input;
    TfErrorMark mark;
    const bool ok = knots.RepeatInterval(start, end, pre, post, offset);
    TF_VERIFY(!ok, "%s: expected RepeatInterval to fail", label.c_str());
    TF_VERIFY(!mark.IsClean(), "%s: expected an error", label.c_str());
    mark.Clear();
    TF_VERIFY(knots == input, "%s: map was modified\n%s", label.c_str(),
              TfStringify(knots).c_str());
}

static void
TestRepeatIntervalOverflow()
{
    for (const TfType& type : AllValueTypes()) {
        const std::string name = type.GetTypeName();
        const double max = MaxFinite(type);
        auto knot = [&](TsTime t, double v,
                        std::optional<double> pre = std::nullopt) {
            return MakeTypedKnot(type, t, v, TsInterpHeld, pre);
        };

        // A later knot in the prototype overflows when repeated; the end
        // copy of the first knot does not.
        CheckRepeatFails(name + " repeated knot value",
                         TsKnotMap{knot(0, 0), knot(1, 0.75 * max)},
                         0, 2, 0, 1, 0.3 * max);

        // Only the final start-knot copy overflows.
        CheckRepeatFails(name + " end copy value",
                         TsKnotMap{knot(0, 0)}, 0, 1, 0, 2, 0.4 * max);

        // Pre-repeats overflow in the negative direction.
        CheckRepeatFails(name + " pre-repeat value",
                         TsKnotMap{knot(0, 0)}, 0, 1, 3, 0, -0.4 * max);

        // Only the pre-value of a dual-valued knot overflows.
        CheckRepeatFails(name + " pre-value",
                         TsKnotMap{knot(0, 0, 0.75 * max)}, 0, 1, 0, 1,
                         0.3 * max);

        // Times overflow. This is independent of the value type, but varying
        // the type is cheap.
        const double bigTime = 1e308;
        CheckRepeatFails(name + " post time",
                         TsKnotMap{knot(bigTime, 0)}, bigTime, 1.5e308, 0, 2,
                         0);
        CheckRepeatFails(name + " pre time",
                         TsKnotMap{knot(-bigTime, 0)}, -bigTime, -0.5e308, 3,
                         0, 0);
    }
}

static void
TestRepeatIntervalErrors()
{
    const TsKnotMap knots{MakeKnot(1, 1), MakeKnot(2, 2), MakeKnot(3, 3)};
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();

    CheckRepeatFails("no knot at start", knots, 1.5, 3, 1, 1, 1);
    CheckRepeatFails("empty map", TsKnotMap(), 1, 2, 1, 1, 1);
    CheckRepeatFails("end == start", knots, 1, 1, 1, 1, 1);
    CheckRepeatFails("end < start", knots, 2, 1, 1, 1, 1);
    CheckRepeatFails("start is NaN", knots, nan, 3, 1, 1, 1);
    CheckRepeatFails("end is NaN", knots, 1, nan, 1, 1, 1);
    CheckRepeatFails("end is inf", knots, 1, inf, 1, 1, 1);
    CheckRepeatFails("start is -inf", knots, -inf, 3, 1, 1, 1);
    CheckRepeatFails("offset is NaN", knots, 1, 3, 1, 1, nan);
    CheckRepeatFails("offset is inf", knots, 1, 3, 1, 1, inf);

    // Validation happens before the zero-count no-op.
    CheckRepeatFails("zero counts, no start knot", knots, 1.5, 3, 0, 0, 1);

    // Valid, but with zero counts: succeeds and changes nothing.
    TsKnotMap unchanged = knots;
    TF_VERIFY(unchanged.RepeatInterval(1, 3, 0, 0, 5));
    TF_VERIFY(unchanged == knots);
}

static bool
HasTimesAndValues(const TsKnotMap& knots,
                  const std::vector<std::pair<TsTime, double>>& expected)
{
    if (knots.size() != expected.size()) {
        return false;
    }
    size_t i = 0;
    for (const TsKnot& knot : knots) {
        double value = 0;
        knot.GetValue(&value);
        if (knot.GetTime() != expected[i].first ||
            value != expected[i].second) {
            return false;
        }
        ++i;
    }
    return true;
}

// Expected results worked out by hand, independent of the baker.
static void
TestRepeatIntervalExpected()
{
    // Pre, post, offset, an untouched knot beyond the loop, and the final
    // start-knot copy. The repeated region [0, 2) holds the knots at 0 and 1.
    TsKnotMap a{MakeKnot(0, 1), MakeKnot(1, 2), MakeKnot(5, 9)};
    TF_VERIFY(a.RepeatInterval(0, 2, 1, 1, 10));
    TF_VERIFY(HasTimesAndValues(a, {{-2, -9}, {-1, -8}, {0, 1}, {1, 2},
                                    {2, 11}, {3, 12}, {4, 21}, {5, 9}}),
        "%s", TfStringify(a).c_str());

    // A knot exactly at repeatEnd is replaced by the final start-knot copy
    // when postCount is 0; a later knot survives.
    TsKnotMap b{MakeKnot(0, 1), MakeKnot(1, 2), MakeKnot(2, 77),
        MakeKnot(7, 9)};
    TF_VERIFY(b.RepeatInterval(0, 2, 1, 0, 10));
    TF_VERIFY(HasTimesAndValues(b, {{-2, -9}, {-1, -8}, {0, 1}, {1, 2},
                                    {2, 11}, {7, 9}}),
        "%s", TfStringify(b).c_str());

    // A knot exactly where the final copy lands is replaced, and a knot
    // covered by the post-repeats is removed.
    TsKnotMap c{MakeKnot(0, 1), MakeKnot(1, 2), MakeKnot(3, 55),
        MakeKnot(4, 77), MakeKnot(6, 9)};
    TF_VERIFY(c.RepeatInterval(0, 2, 0, 1, 10));
    TF_VERIFY(HasTimesAndValues(c, {{0, 1}, {1, 2}, {2, 11}, {3, 12}, {4, 21},
                                    {6, 9}}),
        "%s", TfStringify(c).c_str());
}

int
main(int argc, char** argv)
{
    if (argc != 2) {
        std::cerr << "usage: " << argv[0] << " <output file>" << std::endl;
        return 1;
    }
    std::ofstream out(argv[1]);
    if (!out) {
        std::cerr << "Could not open " << argv[1] << std::endl;
        return 1;
    }

    TestConstructionAndSize();
    TestEquality();
    TestInsert();
    TestErase();
    TestSearching();
    TestIteration();
    TestQueries();
    TestRepeatIntervalBaseline(out);
    TestRepeatIntervalExpected();
    TestRepeatIntervalErrors();
    TestRepeatIntervalOverflow();

    return 0;
}
