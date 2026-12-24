//
// Copyright 2025 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"

#include "pxr/base/ts/knot.h"
#include "pxr/base/ts/raii.h"
#include "pxr/base/ts/spline.h"
#include "pxr/base/ts/tsTest_Museum.h"
#include "pxr/base/ts/tsTest_TsEvaluator.h"

#include "pxr/base/gf/math.h"
#include "pxr/base/tf/diagnosticLite.h"
#include "pxr/base/tf/enum.h"

#include <iostream>
#include <fstream>

PXR_NAMESPACE_USING_DIRECTIVE

// Constants for constructing GfInterval objects
constexpr bool OPEN = false;

// Set the max side of the interval to open if the spline's post extrapolation
// resolves to value-block. Baked-out knots do not convey interpolations of
// value block resulting from extrapolation.
GfInterval
NormalizeInterval(const TsSpline& spline, const GfInterval& interval)
{
    GfInterval normInterval = interval;
    if (spline.GetPostExtrapolation().mode == TsExtrapValueBlock ||
        !spline.IsPostExtrapolationValid())
    {
        normInterval.SetMax(interval.GetMax(), OPEN);
    }
    return normInterval;
}


// Simplify access to the Museum
class SplineSrc
{
    TsTest_TsEvaluator _evaluator;
    std::vector<std::string> _names;
    std::map<std::string, TsSpline> _splines;
    std::map<std::string, GfInterval> _timeIntervals;
    
public:
    SplineSrc()
    {
        _names = TsTest_Museum::GetAllNames();

        for (const auto& name : _names) {
            const TsSpline spline = TsTest_Museum::GetSplineByName(
                name, Ts_GetType<double>());
            const TsKnotMap knots = spline.GetKnots();
            const GfInterval knotInterval = knots.GetTimeSpan();

            _splines[name] = spline;
            _timeIntervals[name] = knotInterval;
        }
    }

    const std::vector<std::string>&
    AllNames() {
        return _names;
    }

    GfInterval
    TimeInterval(const std::string& name) {
        return TfMapLookupByValue(_timeIntervals, name, GfInterval());
    }

    TsSpline Get(const std::string& name,
                 const TfType& valueType = Ts_GetType<double>())
    {
        return TsTest_Museum::GetSplineByName(name, valueType);
    }
};

// Note that result, testId, and splineId are expected to be defined local
// variables. TEST_ASSERT must also be used inside a loop where "continue" is
// valid.
#define TEST_ASSERT(condition, ...)             \
if (!(condition)) {                             \
    std::cerr << testId << ": "                 \
              << splineId << ": "               \
              << TfStringPrintf(__VA_ARGS__)    \
              << std::endl;                     \
    result = false;                             \
    continue;                                   \
}

class BakeTest
{
public:
    SplineSrc splineSrc;
    std::vector<TfType> valueTypes = {
        Ts_GetType<double>(),
        Ts_GetType<float>(),
        Ts_GetType<GfHalf>()
    };

    std::map<TfType, double> epsilons;

    BakeTest()
    {
        epsilons[Ts_GetType<double>()] = 1.0e-10;
        epsilons[Ts_GetType<float>()] = 1.0e-5;
        epsilons[Ts_GetType<GfHalf>()] = 7.0e-3;
    }

    // Verify that the splines evaluate equivalently across interval.
    // This should be kept semantically in sync with
    // testTsSplineTransforms.cpp's VerifySplineEquivalence.
    bool VerifySplineEquivalence(const std::string& testId,
                                 const std::string& splineId,
                                 const TsSpline& spline1,
                                 const TsSpline& spline2,
                                 const GfInterval& interval,
                                 double epsilon)
    {
        // This variable is updated by TEST_ASSERT
        bool result = true;
        
        // Evaluate both splines across interval and ensure that the
        // results are close if not identical.
        double maxError = -1;
        double maxErrorTime = interval.GetMin() - 1.0;

        // Evaluate at 101 points across the time interval.
        for (int i = 0; i < 101; ++i) {
            double t = GfLerp(i/100.0, interval.GetMin(), interval.GetMax());
            bool valid1, valid2;
            double v1, v2;

            if (i == 100 && interval.IsMaxOpen()) {
                valid1 = spline1.EvalPreValue(t, &v1);
                valid2 = spline2.EvalPreValue(t, &v2);
            } else {
                valid1 = spline1.Eval(t, &v1);
                valid2 = spline2.Eval(t, &v2);
            }

            if (!valid1 && !valid2) {
                // No value from both splines.
                continue;
            }

            TEST_ASSERT(valid1 && valid2,
                        "Value-block mismatch or failure at time=%g"
                        " for interval=%s\n"
                        "spline1=%s and spline2=%s",
                        t, TfStringify(interval).c_str(),
                        (valid1
                         ? TfStringify(v1).c_str()
                         : "n/a"),
                        (valid2
                         ? TfStringify(v2).c_str()
                         : "n/a"));

            const double error = std::abs(v1 - v2);
            if (error > maxError) {
                maxError = error;
                maxErrorTime = t;
            }
            
            TEST_ASSERT(GfIsClose(v1, v2, epsilon),
                        "Values are not close at time=%g"
                        " for interval=%s\n"
                        "spline1=%.12g and spline2=%.12g",
                        t, TfStringify(interval).c_str(),
                        v1, v2);
        }

        std::cout << testId << ": "
                  << splineId << ": "
                  << "maxError = " << maxError
                  << " at time = " << maxErrorTime
                  << " for interval " << interval
                  << std::endl;

        if (!result) {
            std::cerr << "Failing splines:\n"
                      << "spline1:\n" << spline1 << "\n"
                      << "spline2:\n" << spline2 << std::endl;
        }
            
        return result;
    }

    bool TestGetKnotsWithLoopsBaked()
    {
        // These variables are used by TEST_ASSERT
        bool result = true;
        const std::string testId = "TestGetKnotsWithLoopsBaked";
        
        for (const std::string& name : splineSrc.AllNames()) {
            const GfInterval interval = splineSrc.TimeInterval(name);
            
            for (const TfType& valueType : valueTypes) {
                // Also used by TEST_ASSERT
                const std::string splineId =
                    name + "<" + valueType.GetTypeName() + ">";

                TsSpline spline1 = splineSrc.Get(name, valueType);

                // The middle 50% of the time interval of the knots.
                GfInterval shortInterval = GfInterval(
                    GfLerp(0.25, interval.GetMin(), interval.GetMax()),
                    GfLerp(0.75, interval.GetMin(), interval.GetMax()));

                // 200% of the time interval of the knots.
                GfInterval longInterval = GfInterval(
                    GfLerp(-0.5, interval.GetMin(), interval.GetMax()),
                    GfLerp( 1.5, interval.GetMin(), interval.GetMax()));


                TsKnotMap shortKnots =
                    spline1.GetKnotsWithLoopsBaked(shortInterval);
                TsKnotMap mediumKnots = 
                    spline1.GetKnotsWithLoopsBaked(interval);
                TsKnotMap longKnots =
                    spline1.GetKnotsWithLoopsBaked(longInterval);

                TsSpline shortSpline(valueType);
                TsSpline mediumSpline(valueType);
                TsSpline longSpline(valueType);
                {
                    // Do not de-regress as we insert them into a new spline. If
                    // the original was regressive, the copy should be as well.
                    TsAntiRegressionAuthoringSelector
                        selector(TsAntiRegressionNone);
                    
                    shortSpline.SetKnots(shortKnots);
                    mediumSpline.SetKnots(mediumKnots);
                    longSpline.SetKnots(longKnots);
                }

                longSpline.SetPreExtrapolation(spline1.GetPreExtrapolation());
                longSpline.SetPostExtrapolation(spline1.GetPostExtrapolation());

                if (!VerifySplineEquivalence(testId, splineId,
                                             spline1, shortSpline,
                                             NormalizeInterval(
                                                spline1,
                                                shortInterval),
                                             epsilons[valueType])
                    || !VerifySplineEquivalence(testId, splineId,
                                                spline1, mediumSpline,
                                                NormalizeInterval(
                                                    spline1,
                                                    interval),
                                                epsilons[valueType])
                    || !VerifySplineEquivalence(testId, splineId,
                                                spline1, longSpline,
                                                NormalizeInterval(
                                                    spline1,
                                                    longInterval),
                                                epsilons[valueType]))
                {
                    // Error message has already been reported.
                    return false;
                }
            }
        }

        return result;
    }

    bool TestBakeOutsideKnotRange()
    {
        const std::string testId =
            "TestBakeOutsideKnotRange";

        TsSpline spline;
        {
            TsKnot k1, k2;
            k1.SetTime(0);
            k1.SetValue(0.0);
            k1.SetNextInterpolation(TsInterpLinear);
            k2.SetTime(10);
            k2.SetValue(10.0);
            k2.SetNextInterpolation(TsInterpLinear);
            spline.SetKnots({k1, k2});
        }
        spline.SetPreExtrapolation(TsExtrapolation(TsExtrapLinear));
        spline.SetPostExtrapolation(TsExtrapolation(TsExtrapLoopRepeat));

        const std::vector<GfInterval> intervals = {
            GfInterval(-20, -2, true, false),
            GfInterval(-20, 0, true, false),
        };

        for (const GfInterval& interval : intervals) {
            const TsKnotMap knots = spline.GetKnotsWithLoopsBaked(interval);

            double value = 0;
            const bool ok = knots.size() == 1
                && knots.begin()->GetTime() == 0
                && knots.begin()->GetValue(&value)
                && value == 0
                && !knots.begin()->IsDualValued();
            if (!ok) {
                std::cerr << testId << ": unexpected baked knots for interval "
                          << interval << std::endl;
                return false;
            }
        }

        return true;
    }
};

int main(int argc, const char **argv)
{
    BakeTest bakeTest;

    if (!bakeTest.TestGetKnotsWithLoopsBaked() ||
        !bakeTest.TestBakeOutsideKnotRange())
    {
        return 1;
    }

    return 0;
}
