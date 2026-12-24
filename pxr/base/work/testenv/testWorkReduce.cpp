//
// Copyright 2018 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/work/reduce.h"

#include "pxr/base/work/threadLimits.h"

#include "pxr/base/tf/stopwatch.h"
#include "pxr/base/tf/iterator.h"
#include "pxr/base/tf/staticData.h"
#include "pxr/base/arch/fileSystem.h"

#include <functional>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <vector>

using namespace std::placeholders;

PXR_NAMESPACE_USING_DIRECTIVE

static int64_t
sum(size_t begin, size_t end, int64_t val, const std::vector<int>& v)
{
    for (size_t i = begin; i < end; ++i)
        val += v[i];
    return val;
}


static int64_t
plus(int64_t lhs, int64_t rhs)
{
    return lhs + rhs;
}


static void
_PopulateVector(size_t arraySize, std::vector<int> &v)
{
    v.clear();
    v.reserve(arraySize);
    for (size_t i = 0; i < arraySize; ++i) {
        v.push_back(i);
    }
}

// Returns the number of seconds it took to complete this operation.
double
_DoTBBTest(bool verify, const int arraySize, const size_t numIterations)
{
    std::vector<int> v;
    _PopulateVector(arraySize, v);

    TfStopwatch sw;
    sw.Start();
    int64_t res = 0;
    for (size_t i = 0; i < numIterations; i++) {
         res = WorkParallelReduceN(int64_t(0),
            arraySize,
            std::bind(&sum, _1, _2, _3, v),
            std::bind(&plus, _1, _2));
    }

    if (verify) {
        TF_AXIOM(numIterations == 1);
        TF_AXIOM(res == int64_t(arraySize)*(arraySize-1)/2);
    }

    sw.Stop();
    return sw.GetSeconds();
}

// Make sure that the API for WorkParallelReduceN can be
// interchanged.  
void
_DoSignatureTest()
{
    struct F
    {
        // Test that this can be non-const
        int operator()(size_t start, size_t end, int val) {
            return val;
        }
    };

    F f;

    struct B
    {
        // The reduction operator has to be const
        int operator()(int lhs, int rhs) const {
            return lhs + rhs;
        }
    };

    B b;
    int initial = 0;
    WorkParallelReduceN(initial, 100, f, b);

    WorkParallelReduceN(initial, 100, F(), B());
}

// Make sure that subranges are reduced in order.  The reduction need only be
// associative, so each value passed to the loop callback must be the identity
// or cover the subrange that immediately precedes the callback's, and each
// reduction's lhs must immediately precede its rhs.
void
_DoOrderTest()
{
    struct Span
    {
        bool empty;
        size_t begin, end;
    };

    const size_t n = 100000;
    const Span span = WorkParallelReduceN(
        Span { true, 0, 0 },
        n,
        [](size_t begin, size_t end, const Span &value) {
            TF_AXIOM(value.empty || value.end == begin);
            return Span { false, value.empty ? begin : value.begin, end };
        },
        [](const Span &lhs, const Span &rhs) {
            if (lhs.empty) {
                return rhs;
            }
            if (rhs.empty) {
                return lhs;
            }
            TF_AXIOM(lhs.end == rhs.begin);
            return Span { false, lhs.begin, rhs.end };
        },
        /* grainSize */ 1);

    TF_AXIOM(!span.empty && span.begin == 0 && span.end == n);
}

// Make sure that a bool value works.  An implementation that stores
// intermediate values in a std::vector<bool> could lose concurrent writes to
// elements that share a word.  XOR makes every intermediate value affect the
// result, though a lost write is still unlikely to be detected without a race
// detector.
void
_DoBoolTest()
{
    const size_t n = 100001;
    const bool parity = WorkParallelReduceN(
        false,
        n,
        [](size_t begin, size_t end, bool value) {
            for (size_t i = begin; i != end; ++i) {
                value = !value;
            }
            return value;
        },
        [](bool lhs, bool rhs) {
            return lhs != rhs;
        },
        /* grainSize */ 1);

    TF_AXIOM(parity == (n % 2 == 1));
}

int
main(int argc, char **argv)
{
    const bool perfMode = ((argc > 1) && !strcmp(argv[1], "--perf")); 
    const size_t arraySize = 1000000;
    const size_t numIterations = perfMode ? 1000 : 1;

    WorkSetMaximumConcurrencyLimit();

    std::cout << "Initialized with " << 
        WorkGetPhysicalConcurrencyLimit() << " cores..." << std::endl;

    double tbbSeconds = _DoTBBTest(!perfMode, arraySize, numIterations);

    std::cout << "TBB parallel_reduce.h took: " << tbbSeconds << " seconds" 
        << std::endl;

    _DoSignatureTest();
    _DoOrderTest();
    _DoBoolTest();

    if (perfMode) {

        // XXX:perfgen only accepts metric names ending in _time.  See bug 97317
        FILE *outputFile = ArchOpenFile("perfstats.raw", "w");
        fprintf(outputFile,
        "{'profile':'TBB Reduce_time','metric':'time','value':%f,'samples':1}\n",
            tbbSeconds);        
        fclose(outputFile);

    }

    return 0;
}
