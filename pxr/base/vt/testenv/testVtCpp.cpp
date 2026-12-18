//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/vt/array.h"
#include "pxr/base/vt/arrayEdit.h"
#include "pxr/base/vt/arrayEditBuilder.h"
#include "pxr/base/vt/dictionary.h"
#include "pxr/base/vt/value.h"
#include "pxr/base/vt/valueComposeOver.h"
#include "pxr/base/vt/valueRef.h"
#include "pxr/base/vt/valueTransform.h"
#include "pxr/base/vt/streamOut.h"
#include "pxr/base/vt/traits.h"
#include "pxr/base/vt/types.h"
#include "pxr/base/vt/typeHeaders.h"
#include "pxr/base/vt/visitValue.h"

#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/iterator.h"
#include "pxr/base/tf/stopwatch.h"
#include "pxr/base/tf/token.h"
#include "pxr/base/tf/enum.h"
#include "pxr/base/tf/preprocessorUtilsLite.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/tf/type.h"
#include "pxr/base/tf/fileUtils.h"
#include "pxr/base/tf/span.h"
#include "pxr/base/tf/stl.h"

#include "pxr/base/arch/attributes.h"
#include "pxr/base/arch/defines.h"
#include "pxr/base/arch/fileSystem.h"
#include "pxr/base/arch/pragmas.h"

#include <cstdio>
#include <cmath>
#include <iterator>
#include <iostream>
#include <limits>
#include <new>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

using std::string;
using std::vector;
using std::cout;
using std::endl;
PXR_NAMESPACE_USING_DIRECTIVE

// --------------------------------------------------------------------------
// Compile-time checks for GfTimeCode / GfDuration VtArray arithmetic.
//
// The VtArray operators deduce their result element type from the underlying
// element operation, so these assertions pin down the dimensionally-typed
// results (e.g. TimeCode - TimeCode -> Duration) and guard against
// integer-promotion regressions for homogeneous element types.
// --------------------------------------------------------------------------

// Array-array, homogeneous time family.
static_assert(std::is_same_v<
    decltype(std::declval<VtTimeCodeArray>() - std::declval<VtTimeCodeArray>()),
    VtDurationArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtTimeCodeArray>() + std::declval<VtTimeCodeArray>()),
    VtTimeCodeArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtTimeCodeArray>() / std::declval<VtTimeCodeArray>()),
    VtDoubleArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtDurationArray>() + std::declval<VtDurationArray>()),
    VtDurationArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtDurationArray>() - std::declval<VtDurationArray>()),
    VtDurationArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtDurationArray>() / std::declval<VtDurationArray>()),
    VtDoubleArray>);

// Array-array, cross-type time family.
static_assert(std::is_same_v<
    decltype(std::declval<VtTimeCodeArray>() + std::declval<VtDurationArray>()),
    VtTimeCodeArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtTimeCodeArray>() - std::declval<VtDurationArray>()),
    VtTimeCodeArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtDurationArray>() + std::declval<VtTimeCodeArray>()),
    VtTimeCodeArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtDurationArray>() - std::declval<VtTimeCodeArray>()),
    VtTimeCodeArray>);

// Scalar forms.  The double path preserves the array element type; the
// cross-type scalar path follows the element operator's return type.
static_assert(std::is_same_v<
    decltype(std::declval<VtTimeCodeArray>() * 2.0), VtTimeCodeArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtDurationArray>() * 2.0), VtDurationArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtTimeCodeArray>() - std::declval<GfTimeCode>()),
    VtDurationArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtTimeCodeArray>() - std::declval<GfDuration>()),
    VtTimeCodeArray>);
static_assert(std::is_same_v<
    decltype(std::declval<GfDuration>() - std::declval<VtTimeCodeArray>()),
    VtTimeCodeArray>);

// Homogeneous non-time regression: element type must be preserved exactly
// (no char/short -> int promotion, no cross-numeric promotion).
static_assert(std::is_same_v<
    decltype(std::declval<VtIntArray>() + std::declval<VtIntArray>()),
    VtIntArray>);
static_assert(std::is_same_v<
    decltype(std::declval<VtCharArray>() + std::declval<VtCharArray>()),
    VtCharArray>);

// Negative checks: ops that do not exist at the element level must be
// SFINAE-removed rather than hard-error.
template <class L, class R, class = void>
struct _VtHasMul : std::false_type {};
template <class L, class R>
struct _VtHasMul<L, R,
    std::void_t<decltype(std::declval<L>() * std::declval<R>())>>
    : std::true_type {};

template <class L, class R, class = void>
struct _VtHasMod : std::false_type {};
template <class L, class R>
struct _VtHasMod<L, R,
    std::void_t<decltype(std::declval<L>() % std::declval<R>())>>
    : std::true_type {};

static_assert(!_VtHasMul<VtTimeCodeArray, VtTimeCodeArray>::value);
static_assert(!_VtHasMul<VtDurationArray, VtDurationArray>::value);
static_assert(!_VtHasMod<VtTimeCodeArray, VtTimeCodeArray>::value);
static_assert(!_VtHasMod<VtDurationArray, VtDurationArray>::value);
// Heterogeneous non-time pairs stay forbidden.
static_assert(!_VtHasMul<VtIntArray, VtFloatArray>::value);

// Types for testing extended VtVisitValue dispatch.
struct _ExtTypeA {
    int value;
    friend bool operator==(_ExtTypeA const &l, _ExtTypeA const &r) {
        return l.value == r.value;
    }
};

struct _ExtTypeB {
    std::string name;
    friend bool operator==(_ExtTypeB const &l, _ExtTypeB const &r) {
        return l.name == r.name;
    }
};

// Additional types to exercise the hash-table dispatch path (need > 8 total).
template <int I>
struct _ExtType {
    int x;
    friend bool operator==(_ExtType const &l, _ExtType const &r) {
        return l.x == r.x;
    }
};

using _ExtTypeC = _ExtType<0>;
using _ExtTypeD = _ExtType<1>;
using _ExtTypeE = _ExtType<2>;
using _ExtTypeF = _ExtType<3>;
using _ExtTypeG = _ExtType<4>;
using _ExtTypeH = _ExtType<5>;
using _ExtTypeI = _ExtType<6>;

// Register them for VtVisitValue

#define VT_ADD_EXT_VISIT_VALUE_TYPE _ExtTypeA
#include "pxr/base/vt/addExtVisitValueType.h"

#define VT_ADD_EXT_VISIT_VALUE_TYPE _ExtTypeB
#include "pxr/base/vt/addExtVisitValueType.h"

#define VT_ADD_EXT_VISIT_VALUE_TYPE _ExtTypeC
#include "pxr/base/vt/addExtVisitValueType.h"

#define VT_ADD_EXT_VISIT_VALUE_TYPE _ExtTypeD
#include "pxr/base/vt/addExtVisitValueType.h"

#define VT_ADD_EXT_VISIT_VALUE_TYPE _ExtTypeE
#include "pxr/base/vt/addExtVisitValueType.h"

#define VT_ADD_EXT_VISIT_VALUE_TYPE _ExtTypeF
#include "pxr/base/vt/addExtVisitValueType.h"

#define VT_ADD_EXT_VISIT_VALUE_TYPE _ExtTypeG
#include "pxr/base/vt/addExtVisitValueType.h"

#define VT_ADD_EXT_VISIT_VALUE_TYPE _ExtTypeH
#include "pxr/base/vt/addExtVisitValueType.h"

#define VT_ADD_EXT_VISIT_VALUE_TYPE _ExtTypeI
#include "pxr/base/vt/addExtVisitValueType.h"

static void die(const std::string &msg) {
    TF_FATAL_ERROR("ERROR: %s failed.", msg.c_str());
}

static void testArray() {

    // Test traits.
    static_assert(VtIsArray<VtIntArray>::value);
    static_assert(!VtIsArray<VtIntArrayEdit>::value);
    static_assert(!VtIsArray<int>::value);
    static_assert(!VtIsArray<std::vector<int>>::value);

    static_assert(!VtIsArrayEdit<VtIntArray>::value);
    static_assert(VtIsArrayEdit<VtIntArrayEdit>::value);
    static_assert(!VtIsArrayEdit<int>::value);
    static_assert(!VtIsArrayEdit<std::vector<int>>::value);

    VtDoubleArray da(60);

    double val = 1;
    TF_FOR_ALL(elem, da)
        *elem = val++;

    val = 1;
    for (VtDoubleArray::const_iterator i = da.begin(); i != da.end(); ++i)
        if (*i != val++)
            die("iterator");

    // Do copy-on-write cases.
    VtDoubleArray da2 = da;
    da2[0] = 333.333;

    if (da2[0] != 333.333 || 
        da[0] == 333.333)
        die("copy-on-write");

    // Try swapping
    VtDoubleArray daCopy = da;
    VtDoubleArray da2Copy = da2;

    da.swap(da2);
    TF_AXIOM(da == da2Copy);
    TF_AXIOM(da2 == daCopy);

    using std::swap;
    swap(da, da2);
    TF_AXIOM(da == daCopy);
    TF_AXIOM(da2 == da2Copy);

    {
        // Try default-constructing a VtArray.
        VtDoubleArray def;
        TF_AXIOM(def.size() == 0);
        
        // Try iterating over the array.
        std::vector<double> v(def.begin(), def.end());
        TF_AXIOM(v.empty());

        // Test resizing a default constructed array.
        def.resize(123);
        TF_AXIOM(def.size() == 123);
    }

    {
        // Try creating an empty VtArray.
        VtDoubleArray array(0);
        TF_AXIOM(array.size() == 0);

        // Try iterating over the array.
        std::vector<double> v(array.begin(), array.end());
        TF_AXIOM(v.empty());
    }

    {
        // Construct from iterators
        std::vector<int> v = {0,1,2,3,4,5};
        VtIntArray v2 { v.begin(), v.end() };
        VtIntArray v3 { v.data(), v.data()+v.size() }; 
        
        TF_AXIOM(v2.size() == v.size());
        TF_AXIOM(v3.size() == v.size());

        for (int i = 0; i < (int)v.size(); ++i) {
            TF_AXIOM(v2[i] == i);
            TF_AXIOM(v3[i] == i);
        }
    }

    {
        // Array push_back and resize.
        VtDoubleArray array(0);

        // Push back on a rank-1 array.
        TF_AXIOM(array.size() == 0);
        array.push_back(1.234);
        TF_AXIOM(array.size() == 1);
        TF_AXIOM(array[0] == 1.234);

        array.push_back(2.3456);
        TF_AXIOM(array.size() == 2);
        TF_AXIOM(array[0] == 1.234);
        TF_AXIOM(array[1] == 2.3456);

        array.pop_back();
        TF_AXIOM(array.size() == 1);
        TF_AXIOM(array[0] == 1.234);

        // Resize should preserve elements.
        array.resize(100);
        TF_AXIOM(array.size() == 100);
        TF_AXIOM(array[0] == 1.234);
        TF_AXIOM(array[1] == 0.0);
        TF_AXIOM(array[50] == 0.0);
        TF_AXIOM(array[99] == 0.0);

        for (size_t i = 0; i != 100; ++i)
            array[i] = i;

        array.resize(1000);
        TF_AXIOM(array.size() == 1000);
        for (size_t i = 0; i != 1000; ++i) {
            if (i < 100) {
                TF_AXIOM(array[i] == i);
            } else {
                TF_AXIOM(array[i] == 0);
            }
        }

        array.resize(10);
        TF_AXIOM(array.size() == 10);
        for (size_t i = 0; i != 10; ++i) {
            TF_AXIOM(array[i] == i);
        }

        array.pop_back();
        array.pop_back();
        array.pop_back();
        array.pop_back();
        array.pop_back();

        TF_AXIOM(array.size() == 5);

        array.resize(10, 9.99);
        TF_AXIOM(array.size() == 10);
        TF_AXIOM(array[5] == 9.99 &&
                 array[6] == 9.99 &&
                 array[7] == 9.99 &&
                 array[8] == 9.99 &&
                 array[9] == 9.99);
    }

    {
        // Test that mutating shape data doesn't affect copies of an array.
        VtArray<int> a(4);
        a._GetShapeData()->otherDims[0] = 4;
        a._GetShapeData()->otherDims[1] = 0;

        VtArray<int> b = a;
        const auto &ca = a;
        const auto &cb = b;
        TF_AXIOM(ca._GetShapeData()->otherDims[0] ==
                 cb._GetShapeData()->otherDims[0]);
        TF_AXIOM(ca._GetShapeData()->otherDims[1] ==
                 cb._GetShapeData()->otherDims[1]);

        b._GetShapeData()->otherDims[0] = 2;
        b._GetShapeData()->otherDims[1] = 2;
        b._GetShapeData()->otherDims[2] = 0;

        // Check that a's shape data is unchanged
        TF_AXIOM(ca._GetShapeData()->otherDims[0] == 4);
        TF_AXIOM(ca._GetShapeData()->otherDims[1] == 0);

        // and that b's shape data has been updated as expected.
        TF_AXIOM(cb._GetShapeData()->otherDims[0] == 2);
        TF_AXIOM(cb._GetShapeData()->otherDims[1] == 2);
        TF_AXIOM(cb._GetShapeData()->otherDims[2] == 0);
    }
    
    {
        // Test initializer lists for VtArrays;
        VtArray<int> array1({1, 2, 3, 4});
        TF_AXIOM(array1.size() == 4);
        TF_AXIOM(array1[0] == 1);
        TF_AXIOM(array1[1] == 2);
        TF_AXIOM(array1[2] == 3);
        TF_AXIOM(array1[3] == 4);
        array1.assign({5, 6});
        TF_AXIOM(array1.size() == 2);
        TF_AXIOM(array1[0] == 5);
        TF_AXIOM(array1[1] == 6);
        array1.assign({});
        TF_AXIOM(array1.size() == 0);
        array1 = {7, 8, 9};
        TF_AXIOM(array1.size() == 3);
        TF_AXIOM(array1.AsConst()[0] == 7);
        TF_AXIOM(array1.AsConst()[1] == 8);
        TF_AXIOM(array1.AsConst()[2] == 9);
        array1 = {};
        TF_AXIOM(array1.size() == 0);
        
        VtArray<int> empty({});
        TF_AXIOM(empty.size() == 0);

        auto testImplicit = [](const VtArray<int>& array, size_t size) {
            TF_AXIOM(array.size() == size);
        };
        testImplicit({1,2,3}, 3);
    }

    {
        // Test VtArray -> TfSpan conversions.

        const VtIntArray constData({1,2,3,4,5});
        
        {
            VtIntArray copy(constData);

            TfSpan<const int> span = copy;
            // Make sure we didn't detach.
            TF_AXIOM(span.data() == constData.cdata());
            TF_AXIOM(span.size() == copy.size());
        }
        {
            VtIntArray copy(constData);

            auto span = TfMakeConstSpan(copy);
            // Make sure we didn't detach.
            TF_AXIOM(span.data() == constData.cdata());
            TF_AXIOM(span.size() == copy.size());
        }

        {
            VtIntArray copy(constData);

            TfSpan<int> span = copy;
            // Should have detached.
            TF_AXIOM(span.data() == copy.cdata() &&
                     span.data() != constData.cdata());
            TF_AXIOM(span.size() == copy.size());
        }

        {
            VtIntArray copy(constData);
            
            auto span = TfMakeSpan(copy);
            // Should have detached.
            TF_AXIOM(span.data() == copy.cdata() &&
                     span.data() != constData.cdata());
            TF_AXIOM(span.size() == copy.size());
        }

        // Array assign, ensure that we distinguish assign(size_t, int) from
        // assign(iterator, iterator) for integral-valued arrays.
        VtIntArray ia;
        ia.assign(123, 456);
        TF_AXIOM(ia.size() == 123);
        TF_AXIOM(ia[0] == 456);
        TF_AXIOM(ia[122] == 456);
        TF_AXIOM(ia[61] == 456);
        std::vector<int> ints { 3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5, 8 };
        ia.assign(ints.begin(), ints.end());
        TF_AXIOM(ia.size() == ints.size());
        TF_AXIOM(std::equal(ia.begin(), ia.end(), ints.begin()));
    }

    {
        // Test VtArray resize with filling function.
        VtDoubleArray da;
        da.resize(1234, [](double *f, double *l) {
                int n = 0;
                while (f != l) {
                    new (f++) double(n++);
                }
            });
        TF_AXIOM(da.size() == 1234);
        for (int n = 0; n != 1234; ++n) {
            TF_AXIOM(da.cdata()[n] == double(n));
        }

        // Make it bigger.
        da.resize(2345, [](double *f, double *l) {
                int n = 0;
                while (f != l) {
                    new (f++) double(n++);
                }
            });
        TF_AXIOM(da.size() == 2345);
        for (int n = 1234; n != 2345; ++n) {
            TF_AXIOM(da.cdata()[n] == double(n-1234));
        }

        // Make it smaller.
        da.resize(123, [](double *f, double *l) {
                TF_FATAL_ERROR("Expected no added elements");
            });
        TF_AXIOM(da.size() == 123);
        for (int n = 0; n != 123; ++n) {
            TF_AXIOM(da.cdata()[n] == double(n));
        }
    }
    {
        // Test VtArray insert.
        VtIntArray ia;
        TF_AXIOM(*ia.insert(ia.cbegin(), 9) == 9);
        TF_AXIOM(ia.size() == 1);

        TF_AXIOM(*ia.insert(ia.cend(), -9) == -9);
        TF_AXIOM(ia.size() == 2);
        TF_AXIOM(ia == VtIntArray({ 9, -9 }));

        TF_AXIOM(*ia.insert(ia.cbegin()+1, 3) == 3);
        TF_AXIOM(ia.size() == 3);
        TF_AXIOM(ia == VtIntArray({ 9, 3, -9 }));

        {
            VtIntArray ia2 { ia };
            // Elements from the array.
            TF_AXIOM(*ia2.insert(ia2.cbegin(), ia2.AsConst()[1]) == 3);
            TF_AXIOM(ia2.size() == 4);
            TF_AXIOM(ia2 == VtIntArray({ 3, 9, 3, -9 }));
        
            TF_AXIOM(*ia2.insert(ia2.cend(), ia2.AsConst()[1]) == 9);
            TF_AXIOM(ia2.size() == 5);
            TF_AXIOM(ia2 == VtIntArray({ 3, 9, 3, -9, 9 }));
        }

        // 4 7s at index 2.
        TF_AXIOM(*ia.insert(ia.cbegin()+2, 4, 7) == 7);
        TF_AXIOM(ia.size() == 7);
        TF_AXIOM(ia == VtIntArray({ 9, 3, 7, 7, 7, 7, -9 }));

        // Initializer list.
        TF_AXIOM(*ia.insert(ia.cbegin()+3, {1, 2, 3, 4}) == 1);
        TF_AXIOM(ia.size() == 11);
        TF_AXIOM(ia == VtIntArray({ 9, 3, 7, 1, 2, 3, 4, 7, 7, 7, -9 }));

        // Range.
        VtIntArray ia2 = ia;
        TF_AXIOM(*ia2.insert(ia2.cbegin()+4, ia.cbegin()+1, ia.cend()-1) == 3);
        TF_AXIOM(ia2 == VtIntArray({ 9, 3, 7, 1, 3, 7, 1, 2, 3, 4, 7, 7,
                                     7, 2, 3, 4, 7, 7, 7, -9 }));

        // Fill function
        ia = VtIntArray { 9, 9, 9, 9 };
        ia.insert(ia.cbegin() + 2, 3, [](int *b, int *e) {
            int x = 4;
            while (b != e) {
                new (b++) int { x++ };
            }
        });
        TF_AXIOM(ia.size() == 7);
        TF_AXIOM(ia == VtIntArray({ 9, 9, 4, 5, 6, 9, 9 }));
    }
    {
        // Test VtArray erasing from the middle
        VtIntArray array({1, 2, 3, 4, 5, 6});
        VtIntArray::iterator it = array.erase(
            array.cbegin() + 2, array.cbegin() + 4);
        TF_AXIOM(array.size() == 4);
        TF_AXIOM(array == VtIntArray({1, 2, 5, 6}));
        TF_AXIOM(it == array.begin() + 2);
    }
    {
        // Test VtArray erasing from the beginning
        VtIntArray array({1, 2, 3, 4, 5, 6});
        VtIntArray::iterator it = array.erase(
            array.cbegin(), array.cbegin() + 4);
        TF_AXIOM(array.size() == 2);
        TF_AXIOM(array == VtIntArray({5, 6}));
        TF_AXIOM(it == array.begin());
    }
    {
        // Test VtArray erasing to the end
        VtIntArray array({1, 2, 3, 4, 5, 6});
        VtIntArray::iterator it = array.erase(array.cbegin()+4, array.cend());
        TF_AXIOM(array.size() == 4);
        TF_AXIOM(array == VtIntArray({1, 2, 3, 4}));
        TF_AXIOM(it == array.end());
    }
    {
        // Test VtArray erasing all
        VtIntArray array({1, 2, 3, 4, 5, 6});
        VtIntArray::iterator it = array.erase(array.cbegin(), array.cend());
        TF_AXIOM(array.empty());
        TF_AXIOM(array == VtIntArray({}));
        TF_AXIOM(it == array.end());
    }
    {
        // Test VtArray erasing single element with copy
        VtIntArray array({1, 2, 3, 4, 5, 6});
        VtIntArray copy = array;
        VtIntArray::iterator it = array.erase(array.cbegin() + 2);
        TF_AXIOM(array.size() == 5);
        TF_AXIOM(array == VtIntArray({1, 2, 4, 5, 6}));
        TF_AXIOM(it == array.begin() + 2);
        TF_AXIOM(copy.size() == 6);
        TF_AXIOM(copy == VtIntArray({1, 2, 3, 4, 5, 6}));
    }
    {
        // Test VtArray erasing all with copy
        VtIntArray array({1, 2, 3, 4, 5, 6});
        VtIntArray copy = array;
        VtIntArray::iterator it = array.erase(array.cbegin(), array.cend());
        TF_AXIOM(array.empty());
        TF_AXIOM(array == VtIntArray({}));
        TF_AXIOM(it == array.end());
        TF_AXIOM(copy.size() == 6);
        TF_AXIOM(copy == VtIntArray({1, 2, 3, 4, 5, 6}));
    }
    {
        // Test VtArray erasing all strings with copies
        VtStringArray array({"one", "two", "three", "four"});
        VtStringArray copy = array;
        VtStringArray::iterator it = array.erase(array.cbegin(), array.cend());
        TF_AXIOM(array.empty());
        TF_AXIOM(array == VtStringArray());
        TF_AXIOM(it == array.end());
        TF_AXIOM(copy.size() == 4);
        TF_AXIOM(copy == VtStringArray({"one", "two", "three", "four"}));
    }
    {
        // Test VtArray erasing single element string
        VtStringArray array({"one", "two", "three", "four"});
        array.erase(array.cbegin() + 1);
        TF_AXIOM(array.size() == 3);
        TF_AXIOM(array == VtStringArray({"one", "three", "four"}));
    }
    {
        // Test erasing an empty range from an empty vec
        VtStringArray array;
        VtStringArray::iterator it =
            array.erase(array.cbegin(), array.cbegin());
        TF_AXIOM(array.empty());
        TF_AXIOM(it == array.cbegin());
        TF_AXIOM(it == array.cend());        
    }
    {
        // Ensure that iterator returned from erase returns the same value 
        // for vector and array
        VtIntArray array({1, 2, 3, 4, 5, 6});
        std::vector<int> vector({1, 2, 3, 4, 5, 6});
        
        VtIntArray::iterator arrayIt = array.erase(
            std::next(array.cbegin(), 1));
        std::vector<int>::iterator vectorIt = vector.erase(
            std::next(vector.cbegin(), 1));
        
        TF_AXIOM(*vectorIt == 3);
        TF_AXIOM(*vectorIt == *arrayIt);

        VtIntArray::iterator emptyArrayIt = 
            array.erase(array.cbegin(), array.cbegin());
        std::vector<int>::iterator emptyVectorIt = 
            vector.erase(vector.cbegin(), vector.cbegin());

        TF_AXIOM(*emptyVectorIt == 1);
        TF_AXIOM(*emptyVectorIt == *emptyArrayIt);

        // When erasing the last element in an array, make sure we return
        // the new end()
        VtIntArray::iterator lastArrayIt = array.erase(
            std::next(array.cend(), - 1));
        std::vector<int>::iterator lastVectorIt = 
            vector.erase(std::next(vector.cend(), - 1));
        TF_AXIOM(lastVectorIt == vector.end());
        TF_AXIOM(lastArrayIt == array.end());
    }
    {
        // Test emplace_back and push_back with rvalue references
        std::string hello("hello");
        std::string world("world");
        std::string ciao("ciao");
        std::string aloha("aloha");
        VtStringArray array({hello});
        TF_AXIOM(array.size() == 1);
        TF_AXIOM(array.front() == "hello");
        TF_AXIOM(array.cfront() == "hello");
        TF_AXIOM(hello == "hello");
        // Ensure that emplace_back forwards an rvalue to world
        array.emplace_back(std::move(world));
        TF_AXIOM(array.back() == "world");
        // Ensure that the rvalue version of push_back is used
        array.push_back(std::move(ciao));
        TF_AXIOM(array.size() == 3);
        TF_AXIOM(array.back() == "ciao");
        TF_AXIOM(array.cback() == "ciao");
        // Ensure that the lvalue version of push_back is used
        array.push_back(aloha);
        TF_AXIOM(array.size() == 4);
        TF_AXIOM(array.back() == "aloha");
        TF_AXIOM(array.cback() == "aloha");
        TF_AXIOM(aloha == "aloha");
    }
    {
        // Test that checks that MakeUnique creates a unique copy of the data 
        // if necessary.
        VtIntArray v1 = {0,1,2,3,4,5};
        VtIntArray v2 (v1);

        // this call should create a copy since v1 and v2 share the same data
        TF_AXIOM(v1.IsIdentical(v2));
        TF_AXIOM (v2.MakeUnique());
        TF_AXIOM(!v1.IsIdentical(v2));
        // v2's data should be unique by this point so calling MakeUnique should
        // not make any copies.
        TF_AXIOM (!v2.MakeUnique());
        
        TF_AXIOM(v2.size() == v1.size());
        for (int i = 0; i < (int)v1.size(); ++i) {
            TF_AXIOM(v1[i] == i);
            TF_AXIOM(v2[i] == i);
        }
    }
}

// When compiling with address sanitizer, disable `testArrayBadAlloc`.
// With an address sanitized build the following test won't throw the
// expected std::bad_alloc, so only run the test for non-sanitized builds.
// Note that annotating the test function with ARCH_NO_SANITIZE_ADDRESS
// won't work since the assertion occurs within VtArray and not the test.
//
// When compiling for wasm, disable `testArrayBadAlloc`. The way the resize
// is handled does not trigger a std::bad_alloc exception but instead
// triggers a native exception from the host that bubbles up to the JS
// runtime environment.
#if !defined(ARCH_SANITIZE_ADDRESS) && !defined(ARCH_OS_WASM_VM)
static void testArrayBadAlloc()
{
    // Test that attempts to create overly large arrays throw
    // std::bad_alloc

    VtIntArray ia;
    try {
        ia.resize(ia.max_size());
        TF_FATAL_ERROR("Did not throw std::bad_alloc");
    }
    catch (std::bad_alloc const &) {
        // pass
    }

    VtDoubleArray da;
    try {
        da.resize(da.max_size());
        TF_FATAL_ERROR("Did not throw std::bad_alloc");
    }
    catch (std::bad_alloc const &) {
        // pass
    }
}
#endif

static void testRecursiveDictionaries()
{
    VtDictionary outer;
    VtDictionary mid;
    VtDictionary inner; 

    VtDictionary outerCopy = outer;
   
    inner["one"] = VtValue(1);
    mid["inner"] = VtValue(inner);
    outer["mid"] = VtValue(mid);

    VtDictionary midCopy = outer["mid"].Get<VtDictionary>();
    VtDictionary innerCopy = inner;
    innerCopy["two"] = VtValue(2);
    midCopy["inner"] = innerCopy;
    
    TF_AXIOM(innerCopy != inner);
    TF_AXIOM(midCopy != mid);
    TF_AXIOM(outerCopy != outer);
}


static void testDictionaryKeyPathAPI()
{
    VtDictionary dict1, dict2;

    dict1.SetValueAtPath("foo:bar:baz", VtValue(1.234));
    TF_AXIOM(!dict1.empty());
    TF_AXIOM(dict1.size() == 1);
    TF_AXIOM(dict1.GetValueAtPath("foo:bar:baz"));
    TF_AXIOM(*dict1.GetValueAtPath("foo:bar:baz") == VtValue(1.234));
    TF_AXIOM(dict1.GetValueAtPath("foo:bar")->IsHolding<VtDictionary>());

    dict2["baz"] = VtValue(1.234);
    TF_AXIOM(*dict1.GetValueAtPath("foo:bar") == dict2);

    dict1.SetValueAtPath("foo:foo", VtValue(dict2));
    TF_AXIOM(dict1.GetValueAtPath("foo:foo:baz")->IsHolding<double>());
    TF_AXIOM(dict1.GetValueAtPath("foo:foo:baz")->Get<double>() == 1.234);
    TF_AXIOM(*dict1.GetValueAtPath("foo:foo") == dict2);

    TF_AXIOM(dict1.GetValueAtPath("does:not:exist") == NULL);

    dict1.SetValueAtPath("top", VtValue("level"));
    TF_AXIOM(*dict1.GetValueAtPath("top") == dict1["top"]);

    TF_AXIOM(dict1.size() == 2);

    dict1.EraseValueAtPath("does-not-exist");
    TF_AXIOM(dict1.size() == 2);

    dict1.EraseValueAtPath("top");
    TF_AXIOM(dict1.size() == 1);

    // Set another element in the foo:foo dict, then erase both elements.
    // Removing the last should remove the entire subdict.
    dict1.SetValueAtPath("foo:foo:qux", VtValue(1234));
    dict1.EraseValueAtPath("foo:foo:baz");
    TF_AXIOM(dict1.GetValueAtPath("foo:foo")->Get<VtDictionary>().size() == 1);
    dict1.EraseValueAtPath("foo:foo:qux");
    TF_AXIOM(dict1.GetValueAtPath("foo:foo") == NULL);

    // Remove an entire subdict at once.
    dict1.SetValueAtPath("foo:bar:qux", VtValue(1234));
    dict1.EraseValueAtPath("foo:bar");
    TF_AXIOM(dict1.GetValueAtPath("foo:bar:baz") == NULL);
    TF_AXIOM(dict1.GetValueAtPath("foo:bar:qux") == NULL);
    TF_AXIOM(dict1.GetValueAtPath("foo:bar") == NULL);
}


static void testDictionary() {

    // test recursive dictionaries.
    testRecursiveDictionaries();
    
    double d = 1.5;
    bool b = false;
    string s("a string");

    VtDictionary dictionary;

    // test empty dictionary's erase range method
    dictionary.erase(dictionary.begin(), dictionary.end());
    if ( dictionary != VtDictionary())
        die("VtDictionary::erase range");

    dictionary["key1"] = VtValue(d);
    dictionary["key2"] = VtValue(b);

    // test full dictionary's erase range method
    dictionary.erase(dictionary.begin(), dictionary.end());
    if ( dictionary != VtDictionary())
        die("VtDictionary::erase range");

    dictionary["key1"] = VtValue(d);
    dictionary["key2"] = VtValue(b);

    VtDictionary dictionary2;
    dictionary2["key2"] = VtValue(s);

    // In-place creation and code coverage for equality operator.
    if ( VtDictionary{{"key1", VtValue(d)}, {"key2", VtValue(b)}} !=
         dictionary) {
        die("VtDictionary");
    }
    if ( VtDictionary{{"key1", VtValue(d)}, {"key2X", VtValue(b)}} ==
         dictionary ) {
        die("VtDictionary");
    }
    if ( VtDictionary{{"key1", VtValue(d)}, {"key2", VtValue(true)}} ==
         dictionary ) {
        die("VtDictionary");
    }
    if ( VtDictionary{{"key1", VtValue(d)}} ==
         dictionary ) {
        die("VtDictionary");
    }

    // Composite dictionary2 over dictionary.
    VtDictionaryOver(dictionary2, &dictionary);

    // Make sure the result is the same if we create a new dictionary.
    if ( VtDictionaryOver(dictionary2, dictionary) != dictionary ) {
        die("VtDictionaryOver");
    }

    // Call Over with a NULL pointer.
    {
        TfErrorMark m;
        VtDictionaryOver(dictionary2, NULL);
        TF_AXIOM(!m.IsClean());
        m.Clear();
    }

    // Look up a value that was there before the composite.
    if ( !VtDictionaryIsHolding<double>(dictionary, "key1") ) {
        die("VtDictionaryIsHolding");
    }
    if (VtDictionaryGet<double>(dictionary, "key1") != d) {
        die("VtDictionaryGet");
    }

    // Look up a value that resulted from the composite.
    if ( !VtDictionaryIsHolding<string>(dictionary, "key2") ) {
        die("VtDictionaryIsHolding");
    }
    if (VtDictionaryGet<string>(dictionary, "key2") != s) {
        die("VtDictionaryGet");
    }

    // Look up a key that's not there.
    if ( VtDictionaryIsHolding<double>(dictionary, "key3") ) {
        die("VtDictionaryIsHolding");
    }

    dictionary["key1"] = VtValue(d);
    dictionary2["key3"] = VtValue(s);

    // Composite dictionary over dictionary2.
    VtDictionaryOver(&dictionary, dictionary2);

    // Make sure the result is the same if we create a new dictionary.
    if ( VtDictionaryOver(dictionary, dictionary2) != dictionary ) {
        die("VtDictionaryOver");
    }
    // Call Over with a NULL pointer.
    {
        TfErrorMark m;
        VtDictionaryOver(NULL, dictionary2);
        TF_AXIOM(!m.IsClean());
        m.Clear();
    }

    // Look up a value that was there before the composite.
    if ( !VtDictionaryIsHolding<double>(dictionary, "key1") ) {
        die("VtDictionaryIsHolding");
    }
    if (VtDictionaryGet<double>(dictionary, "key1") != d) {
        die("VtDictionaryGet");
    }

    // Look up a value that resulted from the composite.
    if ( !VtDictionaryIsHolding<string>(dictionary, "key3") ) {
        die("VtDictionaryIsHolding");
    }
    if (VtDictionaryGet<string>(dictionary, "key3") != s) {
        die("VtDictionaryGet");
    }
}

static void testDictionaryOverRecursive() {
    double d = 1.5;
    double d2 = 2.5;
    bool b = false;
    bool b2 = true;
    string s("a string");

    VtDictionary subDictA;
    subDictA["key1"] = VtValue(d);
    subDictA["key2"] = VtValue(b);

    VtDictionary subDictB;
    subDictB["key2"] = VtValue(s);
    subDictB["key3"] = VtValue(b2);

    VtDictionary dictionaryA;
    dictionaryA["key1"] = VtValue(d);
    dictionaryA["key2"] = VtValue(b);
    dictionaryA["subDict"] = VtValue(subDictA);

    VtDictionary dictionaryB;
    dictionaryB["key2"] = VtValue(s);
    dictionaryB["key3"] = VtValue(d2);
    dictionaryB["subDict"] = VtValue(subDictB);

    VtDictionary aOverBSubResultRecursive;
    aOverBSubResultRecursive["key1"] = VtValue(d);
    aOverBSubResultRecursive["key2"] = VtValue(b);
    aOverBSubResultRecursive["key3"] = VtValue(b2);

    VtDictionary aOverBResult;
    aOverBResult["key1"] = VtValue(d);
    aOverBResult["key2"] = VtValue(b);
    aOverBResult["key3"] = VtValue(d2);
    aOverBResult["subDict"] = VtValue(subDictA);

    VtDictionary aOverBResultRecursive;
    aOverBResultRecursive["key1"] = VtValue(d);
    aOverBResultRecursive["key2"] = VtValue(b);
    aOverBResultRecursive["key3"] = VtValue(d2);
    aOverBResultRecursive["subDict"] = VtValue(aOverBSubResultRecursive);

    // Check methods that take references for strong and weak.
    //
    if ( VtDictionaryOver(dictionaryA, dictionaryB) != aOverBResult ) {
        die("VtDictionaryOver - two ref version");
    }
    static_assert(VtValueTypeCanCompose<VtDictionary>::value);
    TF_AXIOM(VtValueRef { dictionaryA }.CanComposeOver());
    if ( VtDictionaryOverRecursive(dictionaryA, dictionaryB) 
        != aOverBResultRecursive ) {
        die("VtDictionaryOverRecursive - two ref version recursive");
    }

    // Check methods that pointer for strong, reference for weak
    //
    {
        TfErrorMark m;
        VtDictionaryOverRecursive(NULL, dictionaryB);
        TF_AXIOM(!m.IsClean());
        m.Clear();
    }

    VtDictionary aCopy = dictionaryA;
    VtDictionaryOver(&aCopy, dictionaryB);
    if ( aCopy != aOverBResult ) {
        die("VtDictionaryOver - strong Ptr version");
    }
    aCopy = dictionaryA;
    VtDictionaryOverRecursive(&aCopy, dictionaryB);
    if ( aCopy != aOverBResultRecursive ) {
        die("VtDictionaryOverRecursive - strong Ptr version");
    }

    // Check methods that use reference for strong, pointer for weak
    //
    {
        TfErrorMark m;
        VtDictionaryOverRecursive(dictionaryA, NULL);
        TF_AXIOM(!m.IsClean());
        m.Clear();
    }

    VtDictionary bCopy = dictionaryB;
    VtDictionaryOver(dictionaryA, &bCopy);
    if ( bCopy != aOverBResult ) {
        die("VtDictionaryOver - strong ref, weak Ptr version");
    }
    bCopy = dictionaryB;
    VtDictionaryOverRecursive(dictionaryA, &bCopy);
    if ( bCopy != aOverBResultRecursive ) {
        die("VtDictionaryOverRecursive - strong ref, weak Ptr version");
    }
}

static void
testDictionaryIterators()
{
    // Test iterator-related things that might break if one were to attempt a
    // copy-on-write implementation for VtDictionary.

    VtDictionary::value_type key1("key1", VtValue(false));
    VtDictionary::value_type key2("key2", VtValue(true));
    VtDictionary::value_type key3("key3", VtValue());

    // Check that copy + insertion + destruction does not invalidate iterators.
    {
        VtDictionary a = {key1, key2};
        VtDictionary::iterator i = a.find(key2.first);

        {
            std::unique_ptr<VtDictionary> b = std::make_unique<VtDictionary>(a);
            a.insert(std::make_pair(key3.first, key3.second));
        }

        a.erase(i);

        VtDictionary expected = {key1, key3};
        if (a != expected) {
            die("VtDictionary::erase(Iterator) - failed after copy");
        }
    }

    // Check that copy + insertion does not result in invalid iterators.
    {
        VtDictionary a = {key1, key2};
        VtDictionary::const_iterator i = a.find(key2.first);
        a.insert(std::make_pair(key3.first, key3.second));
        VtDictionary::const_iterator j = a.find(key2.first);
        if (i != j) {
            die("VtDictionary - iterators to same element do not compare "
                "equal");
        }
    }

    // Check that iterator distance is preserved across a making a copy and
    // destroying it.
    {
        VtDictionary a = {key1, key2};
        VtDictionary expected = {key1, key2};
        VtDictionary::const_iterator i = a.find(key2.first);
        VtDictionary::const_iterator j = expected.find(key2.first);
        {
            std::unique_ptr<VtDictionary> b = std::make_unique<VtDictionary>(a);
            VtDictionary::value_type v(key3.first, key3.second);
            a.insert(v);
            expected.insert(v);
        }
        VtDictionary::const_iterator aEnd = a.end();
        VtDictionary::const_iterator expectedEnd = expected.end();
        if (std::distance(i, aEnd) != std::distance(j, expectedEnd)) {
            die("VtDictionary - incorrect iterator distance after copy");
        }
    }

    // Check that iterators who point to same keys in a container, also
    // dereference to equal values.
    {
        VtDictionary a = {key1, key2};
        VtDictionary::const_iterator i = a.find(key1.first);
        {
            std::unique_ptr<VtDictionary> b = std::make_unique<VtDictionary>(a);
            a[key1.first] = VtValue(12);
        }

        VtDictionary::const_iterator j = a.find(key1.first);
        if (i != j) {
            die("VtDictionary - iterators to same item do not compare equal");
        }

        if (*i != *j) {
            die("VtDictionary - dereferenced iterators to same item do not "
                "have equal values.");
        }
    }


    // Check a dictionaries erase method allows iterator incrementing
    {
        VtDictionary a = {key1, key2, key3};
        for (auto it = a.begin(); it != a.end();) {
            it = a.erase(it);
        }

        if (!a.empty()) {
            die("VtDictionary::erase iterator did not remove all items");
        }
    }

}

namespace {
struct _MoveCounter {
    int copies = 0;
    int moves = 0;
    int value = 0;

    _MoveCounter() = default;
    explicit _MoveCounter(int v) : value(v) {}
    _MoveCounter(const _MoveCounter &o)
        : copies(o.copies + 1), moves(o.moves), value(o.value) {}
    _MoveCounter(_MoveCounter &&o) noexcept
        : copies(o.copies), moves(o.moves + 1), value(o.value) {}
    _MoveCounter &operator=(const _MoveCounter &o) {
        copies = o.copies + 1; moves = o.moves; value = o.value;
        return *this;
    }
    _MoveCounter &operator=(_MoveCounter &&o) noexcept {
        copies = o.copies; moves = o.moves + 1; value = o.value;
        return *this;
    }
    bool operator==(const _MoveCounter &o) const { return value == o.value; }
};
}

static void
testDictionaryInsertion()
{
    // Exercise VtDictionary::insert, try_emplace, and insert_or_assign.
    VtDictionary dict;

    // Insert a key-value
    {
        auto [it, didInsert] = dict.insert({"key1", VtValue(1)});
        TF_AXIOM(didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key1");
        TF_AXIOM(it->second.IsHolding<int>());
        TF_AXIOM(it->second.UncheckedGet<int>() == 1);
        TF_AXIOM(it == dict.find("key1"));
        TF_AXIOM(dict.size() == 1);
    }

    // Insert a second key-value.
    {
        auto [it, didInsert] = dict.insert({"key2", VtValue(2)});
        TF_AXIOM(didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key2");
        TF_AXIOM(it->second.IsHolding<int>());
        TF_AXIOM(it->second.UncheckedGet<int>() == 2);
        TF_AXIOM(it == dict.find("key2"));
        TF_AXIOM(dict.size() == 2);
    }

    // Try inserting a duplicate key.
    {
        auto [it, didInsert] = dict.insert({"key1", VtValue(5)});
        TF_AXIOM(!didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key1");
        TF_AXIOM(it->second.IsHolding<int>());
        TF_AXIOM(it->second.UncheckedGet<int>() == 1);
        TF_AXIOM(it == dict.find("key1"));
        TF_AXIOM(dict.size() == 2);
    }
    
    // try_emplace a new key with an lvalue
    {
        _MoveCounter value(5);
        auto [it, didInsert] = dict.try_emplace("key3", value);
        TF_AXIOM(didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key3");
        TF_AXIOM(it->second.IsHolding<_MoveCounter>());
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().value == 5);
        TF_AXIOM(it == dict.find("key3"));
        TF_AXIOM(dict.size() == 3);

        // value should be copied, not moved.
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().moves == 0);
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().copies == 1);
    }

    // try_emplace a new key with an rvalue
    {
        _MoveCounter value(6);
        auto [it, didInsert] = dict.try_emplace("key4", std::move(value));
        TF_AXIOM(didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key4");
        TF_AXIOM(it->second.IsHolding<_MoveCounter>());
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().value == 6);
        TF_AXIOM(it == dict.find("key4"));
        TF_AXIOM(dict.size() == 4);

        // value should be moved, not copied
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().moves == 1);
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().copies == 0);
    }

    // try_emplace an rvalue but the key already exists
    {
        _MoveCounter value(7);
        auto [it, didInsert] = dict.try_emplace("key4", value);
        TF_AXIOM(!didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key4");
        TF_AXIOM(it->second.IsHolding<_MoveCounter>());

        // The existing value from the previous try_emplace should be unchanged
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().value == 6);
        TF_AXIOM(it == dict.find("key4"));
        TF_AXIOM(dict.size() == 4);

        // The moves/copies on this value should be the same as the previous
        // block.
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().moves == 1);
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().copies == 0);
    }

    // try_emplace a new rvalue ref key with an rvalue
    {
        _MoveCounter value(8);
        std::string key = "key to move";
        auto [it, didInsert] =
            dict.try_emplace(std::move(key), std::move(value));
        TF_AXIOM(didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key to move");
        TF_AXIOM(it->second.IsHolding<_MoveCounter>());
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().value == 8);
        TF_AXIOM(it == dict.find("key to move"));
        TF_AXIOM(dict.size() == 5);

        // value should be moved, not copied
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().moves == 1);
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().copies == 0);
    }

    // try_emplace an rvalue with a rvalue ref key but the key already exists
    {
        _MoveCounter value(9);
        std::string key = "key to move";
        auto [it, didInsert] =
            dict.try_emplace(std::move(key), std::move(value));
        TF_AXIOM(!didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key to move");
        TF_AXIOM(it->second.IsHolding<_MoveCounter>());

        // The existing value from the previous try_emplace should be unchanged
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().value == 8);
        TF_AXIOM(it == dict.find("key to move"));
        TF_AXIOM(dict.size() == 5);

        // The moves/copies on this value should be the same as the previous
        // block.
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().moves == 1);
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().copies == 0);
    }

    // insert_or_assign a new key with an lvalue
    {
        _MoveCounter value(10);
        auto [it, didInsert] = dict.insert_or_assign("key5", value);
        TF_AXIOM(didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key5");
        TF_AXIOM(it->second.IsHolding<_MoveCounter>());
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().value == 10);
        TF_AXIOM(it == dict.find("key5"));
        TF_AXIOM(dict.size() == 6);

        // value should be copied, not moved
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().moves == 0);
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().copies == 1);
    }

    // insert_or_assign a new key with an rvalue
    {
        _MoveCounter value(11);
        auto [it, didInsert] = dict.insert_or_assign("key6", std::move(value));
        TF_AXIOM(didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key6");
        TF_AXIOM(it->second.IsHolding<_MoveCounter>());
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().value == 11);
        TF_AXIOM(it == dict.find("key6"));
        TF_AXIOM(dict.size() == 7);

        // value should be moved, not copied
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().moves == 1);
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().copies == 0);
    }

    // insert_or_assign an lvalue but the key already exists
    {
        _MoveCounter value(12);
        auto [it, didInsert] = dict.insert_or_assign("key6", value);
        TF_AXIOM(!didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key6");
        TF_AXIOM(it->second.IsHolding<_MoveCounter>());
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().value == 12);
        TF_AXIOM(it == dict.find("key6"));
        TF_AXIOM(dict.size() == 7);

        // value should be copied, not moved
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().moves == 0);
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().copies == 1);
    }

    // insert_or_assign move a value that doesn't exist and move its key.
    {
        _MoveCounter value(13);
        std::string key = "key to move 2";
        auto [it, didInsert] = dict.insert_or_assign(
            std::move(key), std::move(value));
        TF_AXIOM(didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key to move 2");
        TF_AXIOM(it->second.IsHolding<_MoveCounter>());
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().value == 13);
        TF_AXIOM(it == dict.find("key to move 2"));
        TF_AXIOM(dict.size() == 8);

        // value should be moved, not copied
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().moves == 1);
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().copies == 0);
    }

    // insert_or_assign move a value that does exist and using key rvalue ref.
    {
        _MoveCounter value(14);
        std::string key = "key to move 2";
        auto [it, didInsert] = dict.insert_or_assign(
            std::move(key), std::move(value));
        TF_AXIOM(!didInsert);
        TF_AXIOM(it != dict.end());
        TF_AXIOM(it->first == "key to move 2");
        TF_AXIOM(it->second.IsHolding<_MoveCounter>());
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().value == 14);
        TF_AXIOM(it == dict.find("key to move 2"));
        TF_AXIOM(dict.size() == 8);

        // value should be moved, not copied
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().moves == 1);
        TF_AXIOM(it->second.UncheckedGet<_MoveCounter>().copies == 0);
    }
}

static void
testDictionaryInitializerList()
{
    const VtDictionary dict{};
    TF_AXIOM(dict.empty());

    const VtDictionary dict2 = {
        { "key_a", VtValue(1) },
        { "key_b", VtValue(2) }
    };
    TF_AXIOM(!dict2.empty());

    int i = 0;
    for (const char* k : {"key_a", "key_b"}) {
        auto it = dict2.find(k);
        TF_AXIOM(it != dict2.end());
        TF_AXIOM(it->first == k);
        TF_AXIOM(it->second.IsHolding<int>());
        TF_AXIOM(it->second.UncheckedGet<int>() == ++i);
    }
}

// dest and source types are flipped so we can allow compiler to infer
// source type
template <class VB, class VA>
static
void _TestVecCast(VA const &vecA)
{
    string  typeNameA = ArchGetDemangled<VA>();
    string  typeNameB = ArchGetDemangled<VB>();
    VtValue  val(vecA);
    
    if (!val.CanCast<VB>()){
        die("Could not cast type " + typeNameA + " to a " + typeNameB);
    }

    TF_AXIOM(!val.Cast<VB>().IsEmpty());

    if (!(val.UncheckedGet<VB>() == VB(vecA)) ){
        die("Unboxed " + typeNameA + " to " + typeNameB + "did no compare equal");
    }
}

template <class VB, class VA>
static
void _FailVecCast(VA const &vecA)
{
    string  typeNameA = ArchGetDemangled<VA>();
    string  typeNameB = ArchGetDemangled<VB>();
    VtValue  val(vecA);
    
    if (val.CanCast<VB>()){
        die("Should not have been able to cast " + typeNameA + " to a " + typeNameB);
    }

    TF_AXIOM( val.Cast<VB>().IsEmpty() );

}

struct _NotStreamable {};
// Equality comparison requirement.
bool operator==(const _NotStreamable &l, const _NotStreamable &r)
{
    return true;
}

struct _NotDefaultConstructible
{
    explicit _NotDefaultConstructible(int x) {}
    bool operator==(const _NotDefaultConstructible &other) const {
        return true;
    }
};

enum Vt_TestEnum {
    Vt_TestEnumVal1,
    Vt_TestEnumVal2
};
TF_REGISTRY_FUNCTION(TfType)
{
    TfType::Define<Vt_TestEnum>();
}
TF_REGISTRY_FUNCTION(TfEnum)
{
    TF_ADD_ENUM_NAME(Vt_TestEnumVal1);
    TF_ADD_ENUM_NAME(Vt_TestEnumVal2);
}

static void testValue() {
    {
        // Test that we can create values holding non-streamable types. 
        _NotStreamable n;
        VtValue v(n);
        VtValue copy = v;
        copy = n;
    }

    {
        // Test that we can store non-default-constructible objects in VtValue.
        _NotDefaultConstructible n(123);
        VtValue v(n);
        VtValue copy = v;
        copy = n;
    }

    {
        VtValue v(Vt_TestEnumVal1);
        TF_AXIOM(TfStringify(v) == "Vt_TestEnumVal1");
        v = Vt_TestEnumVal2;
        TF_AXIOM(TfStringify(v) == "Vt_TestEnumVal2");
    }

    {
        // Test that floating-point values stream as expected.
        TF_AXIOM(TfStringify(VtValue(0.0)) == "0");
        TF_AXIOM(TfStringify(VtValue(3.14159)) == "3.14159");
        TF_AXIOM(TfStringify(VtValue(0.1)) == "0.1");
        TF_AXIOM(TfStringify(VtValue(-0.000001)) == "-0.000001");
        TF_AXIOM(TfStringify(
             VtValue(std::numeric_limits<double>::infinity())) == "inf");
        TF_AXIOM(TfStringify(
             VtValue(-std::numeric_limits<double>::infinity())) == "-inf");

        TF_AXIOM(TfStringify(VtValue(0.0f)) == "0");
        TF_AXIOM(TfStringify(VtValue(3.14159f)) == "3.14159");
        TF_AXIOM(TfStringify(VtValue(0.1f)) == "0.1");
        TF_AXIOM(TfStringify(VtValue(-0.000001f)) == "-0.000001");
        TF_AXIOM(TfStringify(
             VtValue(std::numeric_limits<float>::infinity())) == "inf");
        TF_AXIOM(TfStringify(
             VtValue(-std::numeric_limits<float>::infinity())) == "-inf");
    }

    VtValue v(1.234);
    if (!v.IsHolding<double>())
        die("IsHolding");
    
    if (v.Get<double>() != 1.234)
        die("Get");

    if (v.GetTypeid() != typeid(double))
        die("GetTypeid");

    if (v.GetType() != TfType::Find<double>())
        die("GetType for unregistered type");

    if (v.GetElementTypeid() != typeid(void))
        die("GetElementTypeid for non-shaped type");

    v = VtValue("hello world");
    if (v.GetElementTypeid() != typeid(void))
        die("GetElementTypeid for non-shaped, non-stack-held type");

    if (v.IsArrayValued())
        die("IsArrayValued for non-array type");

    // Now test with shaped case.
    v = VtValue(VtDoubleArray(9));
    if (v.GetElementTypeid() != typeid(double))
        die("GetElementTypeid");

    // Test casts...

    v = VtValue(2.345);
    if (!v.CanCast<double>())
        die("CanCast to same type");
    if (v != VtValue::Cast<double>(v))
        die("Cast to same type");

    v = VtValue(2.345);
    if (!v.CanCast<int>())
        die("CanCast double to int");
    if (v.Cast<int>() != 2)
        die("Cast double to int");

    v = VtValue(2.345);
    if (!v.CanCast<short>())
        die("CanCast double to short");
    if (v.Cast<short>() != short(2))
        die("Cast double to short");

    v = VtValue(1.25);
    if (!v.CanCast<float>())
        die("CanCast double to float");
    if (v.Cast<float>() != 1.25f)
        die("Cast double to float");

    v = VtValue(1.25);
    if (v.CanCast<GfVec3d>())
        die("CanCast double to Vec3d");
    if (!v.Cast<GfVec3d>().IsEmpty())
        die("Cast to Vec3d type is not empty");

    v = VtValue(1.25);
    if (!v.CanCastToTypeOf(v))
        die("CanCast to same type");
    if (v.CastToTypeOf(v).Get<double>() != 1.25)
        die("Casting to same type got wrong value");
    
    v = VtValue(1.25);
    VtValue v2 = VtValue(3);
    if (!v.CanCastToTypeOf(v2))
        die("CanCast to type of another value");
    if (v2.CastToTypeOf(v).Get<double>() != 3.0)
        die("Could not cast to type of another value");

    v = VtValue(1.25);
    v2 = VtValue(3);
    if (!v.CanCastToTypeOf(v2))
        die("CanCast to type of another value");
    if (VtValue::CastToTypeOf(v2, v).Get<double>() != 3.0)
        die("Could not cast to type of another value");

    v = VtValue(1.25);
    if (!v.CanCastToTypeid(typeid(double)))
        die("CanCast to typeid of same type");
    if (!v.CanCastToTypeid(typeid(int)))
        die("CanCast double to typeid of int");
    if (v.CanCastToTypeid(typeid(GfVec3d)))
        die("CanCast double to typeid of GfVec3d");

    // Check that too large doubles cast to float infinities
    v = VtValue(1e50);
    if (!v.CanCast<float>())
        die("CanCast of too large double to float");
    if (v.Cast<float>() != std::numeric_limits<float>::infinity())
        die("Cast of too large double to float is not +inf");
    
    v = VtValue(-1e50);
    if (!v.CanCast<float>())
        die("CanCast of too small double to float");
    if (v.Cast<float>() != -std::numeric_limits<float>::infinity())
        die("Cast of too small double to float is not -inf");

    // Check that double infinities cast to float infinities
    v = VtValue(std::numeric_limits<double>::infinity());
    if (!v.CanCast<float>())
        die("CanCast of double +inf to float");
    if (v.Cast<float>() != std::numeric_limits<float>::infinity())
        die("Cast of double +inf to float is not +inf");

    v = VtValue(-std::numeric_limits<double>::infinity());
    if (!v.CanCast<float>())
        die("CanCast of double -inf to float");
    if (v.Cast<float>() != -std::numeric_limits<float>::infinity())
        die("Cast of double -inf to float is not -inf");

    // Check that float infinities cast to double infinities
    v = VtValue(std::numeric_limits<float>::infinity());
    if (!v.CanCast<double>())
        die("CanCast of float +inf to double");
    if (v.Cast<double>() != std::numeric_limits<double>::infinity())
        die("Cast of float +inf to double is not +inf");

    v = VtValue(-std::numeric_limits<float>::infinity());
    if (!v.CanCast<double>())
        die("CanCast of float -inf to double");
    if (v.Cast<double>() != -std::numeric_limits<double>::infinity())
        die("Cast of float -inf to double is not -inf");

    // Check that really large long long casts to double
    v = VtValue(1000000000000000000ll);
    if (!v.CanCast<double>())
        die("CanCast of really large long long to double");
    if (v.Cast<double>() != 1e+18)
        die("Cast of really large long long to double");

    // Check that really large long long casts to float
    v = VtValue(1000000000000000000ll);
    if (!v.CanCast<float>())
        die("CanCast of really large long long to float");
    if (v.Cast<float>() != 1e+18f)
        die("Cast of really large long long to float");
        
    // Check that really large long long casts to GfHalf infinity
    v = VtValue(1000000000000000000ll);
    if (!v.CanCast<GfHalf>())
        die("CanCast of really large long long to GfHalf");
    if (v.Cast<GfHalf>() != std::numeric_limits<GfHalf>::infinity())
        die("Cast of really large long long to GfHalf is not +inf");

    // Check that really small long long casts to minus GfHalf infinity
    v = VtValue(-1000000000000000000ll);
    if (!v.CanCast<GfHalf>())
        die("CanCast of really small long long to GfHalf");
    if (v.Cast<GfHalf>() != -std::numeric_limits<GfHalf>::infinity())
        die("Cast of really small long long to GfHalf is not -inf");

    // Check that too large unsigned short casts to GfHalf infinity
    v = VtValue((unsigned short)65535);
    if (!v.CanCast<GfHalf>())
        die("CanCast of too large unsigned short to GfHalf");
    if (v.Cast<GfHalf>() != std::numeric_limits<GfHalf>::infinity())
        die("Cast of too large unsigned short to GfHalf is not +inf");

    // Some sanity checks
    v = VtValue((int)0);
    if (!v.CanCast<double>())
        die("CanCast of integer zero to double");
    if (v.Cast<double>() != 0.0)
        die("Cast of integer zero to double not zero");

    v = VtValue((int)-1);
    if (!v.CanCast<double>())
        die("CanCast of integer -1 to double");
    if (v.Cast<double>() != -1.0)
        die("Cast of integer -1 to double not -1");

    v = VtValue((int)+1);
    if (!v.CanCast<double>())
        die("CanCast of integer one to double");
    if (v.Cast<double>() != +1.0)
        die("Cast of integer one to double not one");

    // Range-checked casts.
    v = VtValue(std::numeric_limits<short>::max());
    v.Cast<short>();
    TF_AXIOM(v.IsHolding<short>() &&
             v.UncheckedGet<short>() == std::numeric_limits<short>::max());
    // Out-of-range should fail.
    v = VtValue(std::numeric_limits<int>::max());
    v.Cast<short>();
    TF_AXIOM(v.IsEmpty());

    v = VtValue(std::numeric_limits<unsigned int>::max());
    v.Cast<int>();
    TF_AXIOM(v.IsEmpty());

    // expected to succeed
    _TestVecCast<GfVec2h>(GfVec2i(1, 2));
    _TestVecCast<GfVec2f>(GfVec2i(1, 2));
    _TestVecCast<GfVec2d>(GfVec2i(1, 2));
    _TestVecCast<GfVec2f>(GfVec2h(1, 2));
    _TestVecCast<GfVec2d>(GfVec2h(1, 2));
    _TestVecCast<GfVec2d>(GfVec2f(1, 2));
    _TestVecCast<GfVec2h>(GfVec2f(1, 2));
    _TestVecCast<GfVec2h>(GfVec2d(1, 2));
    _TestVecCast<GfVec2f>(GfVec2d(1, 2));

    _TestVecCast<GfVec3h>(GfVec3i(1, 2, 3));
    _TestVecCast<GfVec3f>(GfVec3i(1, 2, 3));
    _TestVecCast<GfVec3d>(GfVec3i(1, 2, 3));
    _TestVecCast<GfVec3f>(GfVec3h(1, 2, 3));
    _TestVecCast<GfVec3d>(GfVec3h(1, 2, 3));
    _TestVecCast<GfVec3d>(GfVec3f(1, 2, 3));
    _TestVecCast<GfVec3h>(GfVec3f(1, 2, 3));
    _TestVecCast<GfVec3h>(GfVec3d(1, 2, 3));
    _TestVecCast<GfVec3f>(GfVec3d(1, 2, 3));

    _TestVecCast<GfVec4h>(GfVec4i(1, 2, 3, 4));
    _TestVecCast<GfVec4f>(GfVec4i(1, 2, 3, 4));
    _TestVecCast<GfVec4d>(GfVec4i(1, 2, 3, 4));
    _TestVecCast<GfVec4f>(GfVec4h(1, 2, 3, 4));
    _TestVecCast<GfVec4d>(GfVec4h(1, 2, 3, 4));
    _TestVecCast<GfVec4d>(GfVec4f(1, 2, 3, 4));
    _TestVecCast<GfVec4h>(GfVec4f(1, 2, 3, 4));
    _TestVecCast<GfVec4h>(GfVec4d(1, 2, 3, 4));
    _TestVecCast<GfVec4f>(GfVec4d(1, 2, 3, 4));

    _FailVecCast<GfVec4i>(GfVec4h(1, 2, 3, 4));
    _FailVecCast<GfVec4i>(GfVec4f(1, 2, 3, 4));
    _FailVecCast<GfVec4i>(GfVec4d(1, 2, 3, 4));

    _FailVecCast<GfVec3i>(GfVec3h(1, 2, 3));
    _FailVecCast<GfVec3i>(GfVec3f(1, 2, 3));
    _FailVecCast<GfVec3i>(GfVec3d(1, 2, 3));

    _FailVecCast<GfVec2i>(GfVec2h(1, 2));
    _FailVecCast<GfVec2i>(GfVec2f(1, 2));
    _FailVecCast<GfVec2i>(GfVec2d(1, 2));

    // Equality special cases.

    v = VtValue();
    v2 = VtValue();

    if (!(v == v2))
        die("comparison with empty");

    v = VtValue(1.234);

    if (v == v2)
        die("comparison with empty");

    v2 = VtValue("hello");

    if (v == v2)
        die("comparison of mismatched types");

    v = VtValue(1234.0);
    v2 = VtValue(1234);
    if (v == v2)
        die("comparison of mismatched stack-held types");

    // Coverage

    v = VtValue();
    if (v.IsArrayValued())
        die("IsArrayValued for empty value");

    v = VtValue(1.234);
    if (v.IsArrayValued())
        die("scalar value reports it is shaped");

    v = VtValue(VtDoubleArray());
    if (!v.IsArrayValued())
        die("array value reports it is not an array");


    // Streaming...
    VtDictionary d;
    d["foo"] = 1.234;
    d["bar"] = "baz";

    vector<VtValue> vals;
    vals.push_back(VtValue(1.234));
    vals.push_back(VtValue("hello world"));

    std::ostringstream stream;
    stream << VtValue(d);
    if (stream.str().empty())
        die("couldn't stream value holding dictionary.");

    std::ostringstream stream2;
    stream2 << VtValue(vals);
    if (stream2.str().empty())
        die("couldn't stream value holding vector of values.");


    // Default stuff...
    TF_AXIOM(VtDictionaryGet<double>(d, "foo", VtDefault = 0) == 1.234);
    TF_AXIOM(VtDictionaryGet<double>(d, "noKey", VtDefault = 3.14) == 3.14);
    TF_AXIOM(VtDictionaryGet<string>(d, "bar", VtDefault = "hello") == "baz");
    TF_AXIOM(VtDictionaryGet<string>(d, "noKey", VtDefault = "bye") == "bye");


    // Casting a VtValue holding a TfToken to a string.
    {
        TfToken token("token");
        VtValue val(token);
        TF_AXIOM(val.IsHolding<TfToken>());
        val.Cast<string>();
        TF_AXIOM(val.IsHolding<string>());
        TF_AXIOM(val.Get<string>() == "token");
    }

    // Assignment and equality with string literals.
    {
        VtValue val;
        val = "hello";
        TF_AXIOM(val.IsHolding<string>());
        TF_AXIOM(val.Get<string>() == "hello");
        TF_AXIOM(val == "hello");
        TF_AXIOM("hello" == val);
    }

    // Equality
    {
        double d = 1.234, e = 2.71828;
        VtValue v(d);
        TF_AXIOM(v == d);
        TF_AXIOM(d == v);
        TF_AXIOM(v != e);
        TF_AXIOM(e != v);
    }

    // IsHolding<VtValue>
    {
        VtValue v(1.234);
        TF_AXIOM(v.IsHolding<double>());
        TF_AXIOM(v.IsHolding<VtValue>());
    }

    // Shapeliness and other stuff with non-stack-held arrays.
    {
        VtVec2iArray a(2), b(3);
        VtValue v(a);
        VtValue vclone(v);
        TF_AXIOM(v.Get<VtVec2iArray>().size() == 2);
        v = b;
        TF_AXIOM(v.Get<VtVec2iArray>().size() == 3);
        TF_AXIOM(v.IsArrayValued());
        TF_AXIOM(!v.IsArrayEditValued());
        TF_AXIOM(v.GetElementTypeid() == typeid(GfVec2i));
        TF_AXIOM(vclone.Get<VtVec2iArray>().size() == 2);
    }

    // Element type of VtValue holding VtArrayEdit.
    {
        VtDoubleArrayEdit dae;
        VtValue v { dae };
        TF_AXIOM(v.IsHolding<VtDoubleArrayEdit>());
        TF_AXIOM(!v.IsArrayValued());
        TF_AXIOM(v.IsArrayEditValued());
        TF_AXIOM(v.GetElementTypeid() == typeid(double));
    }

    // Precision-casting of VtArrays
    {
        // only testing float <-> double... compound Vec types should
        // be the same
        VtFloatArray  fa(3), fRoundTripped;
        VtDoubleArray  da;

        fa[0] = 1.23456567;
        fa[1] = 4.63256635;
        fa[2] = 123443634.432;

        VtValue  v(fa);
        v.Cast<VtDoubleArray>();
        TF_AXIOM(v.IsHolding<VtDoubleArray>());
        da = v.UncheckedGet<VtDoubleArray>();

        VtValue vv(da);
        vv.Cast<VtFloatArray>();
        TF_AXIOM(vv.IsHolding<VtFloatArray>());
        fRoundTripped = vv.UncheckedGet<VtFloatArray>();
        // verify they compare euqal, but are physically two different arrays
        TF_AXIOM(fRoundTripped == fa);
        TF_AXIOM(!fRoundTripped.IsIdentical(fa));
    }

    // Test swapping VtValues holding dictionaries.
    {
        VtValue a, b;
        VtDictionary d1, d2;

        d1["foo"] = "bar";
        d2["bar"] = "foo";

        a = d1;
        b = d2;

        a.Swap(b);

        TF_AXIOM(a.Get<VtDictionary>().count("bar"));
        TF_AXIOM(b.Get<VtDictionary>().count("foo"));
    }

    // Test creating VtValues by taking contents of objects, and destructively
    // removing contents from objects.
    {
        string s("hello world!");
        VtValue v = VtValue::Take(s);
        TF_AXIOM(s.empty());
        TF_AXIOM(v.IsHolding<string>());
        TF_AXIOM(v.UncheckedGet<string>() == "hello world!");
        v.Swap(s);
        TF_AXIOM(v.IsHolding<string>());
        TF_AXIOM(v.UncheckedGet<string>().empty());
        TF_AXIOM(s == "hello world!");
        
        v.Swap(s);
        TF_AXIOM(v.IsHolding<string>() &&
                 v.UncheckedGet<string>() == "hello world!");
        string t = v.Remove<string>();
        TF_AXIOM(t == "hello world!");
        TF_AXIOM(v.IsEmpty());

        v.Swap(t);
        TF_AXIOM(t.empty());
        TF_AXIOM(v.IsHolding<string>() &&
                 v.UncheckedGet<string>() == "hello world!");

        t = v.UncheckedRemove<string>();
        TF_AXIOM(t == "hello world!");
        TF_AXIOM(v.IsEmpty());

        // Held value mutation.
        v = t;
        TF_AXIOM(v.Mutate<string>([](std::string &str) { str += "!"; }));
        TF_AXIOM(v.Get<string>() == "hello world!!");
        v.UncheckedMutate<string>([](std::string &str) { str += "!"; });
        TF_AXIOM(v.Get<string>() == "hello world!!!");

        TF_AXIOM(!v.Mutate<int>([](int &i) { ++i; }));
        TF_AXIOM(v.Get<string>() == "hello world!!!");
    }

    // Test calling Get with incorrect type.  Should issue an error and produce
    // some "default" value.

    {
        VtValue empty;
        TfErrorMark m;
        TF_AXIOM(empty.Get<bool>() == false);
        TF_AXIOM(!m.IsClean());
        m.Clear();
    }

#define _VT_TEST_ZERO_VALUE(unused, elem)                               \
    {                                                                   \
        VtValue empty;                                                  \
        TfErrorMark m;                                                  \
        TF_AXIOM(empty.Get<VT_TYPE(elem)>() == VtZero<VT_TYPE(elem)>());\
        TF_AXIOM(!m.IsClean());                                         \
        m.Clear();                                                      \
    }
    
    TF_PP_SEQ_FOR_EACH(_VT_TEST_ZERO_VALUE, ~,
        VT_VEC_VALUE_TYPES
        VT_MATRIX_VALUE_TYPES
        VT_QUATERNION_VALUE_TYPES
        VT_DUALQUATERNION_VALUE_TYPES);

#undef _VT_TEST_ZERO_VALUE

    {
        VtValue d(1.234);
        TfErrorMark m;
        TF_AXIOM(d.Get<double>() == 1.234);
        TF_AXIOM(m.IsClean());

        m.SetMark();
        TF_AXIOM(d.Get<int>() == 0);
        TF_AXIOM(!m.IsClean());
        
        m.SetMark();
        TF_AXIOM(d.Get<string>() == string());
        TF_AXIOM(!m.IsClean());
        m.Clear();
    }
}

struct _Unhashable {};
bool operator==(_Unhashable, _Unhashable) { return true; }

static void
testValueHash()
{
    static_assert(VtIsHashable<int>(), "");
    static_assert(VtIsHashable<double>(), "");
    static_assert(VtIsHashable<GfVec3f>(), "");
    static_assert(VtIsHashable<std::string>(), "");
    static_assert(!VtIsHashable<_Unhashable>(), "");

    VtValue vHashable{1};
    VtValue vUnhashable{_Unhashable{}};

    // Test the dynamic hashability check.
    TF_AXIOM(vHashable.CanHash());
    TF_AXIOM(!vUnhashable.CanHash());

    {
        // Test that hashable types can hash without error.
        TfErrorMark m;
        vHashable.GetHash();
        TF_AXIOM(m.IsClean());
    }

    {
        // Test that unhashable types post an error when attempting to hash.
        TfErrorMark m;
        vUnhashable.GetHash();
        TF_AXIOM(!m.IsClean());
        m.Clear();
    }
}

static void
testArrayHash()
{
    VtArray<int> array = {1, 2, 3, 4, 5, 10, 100};
    TF_AXIOM(TfHash()(array) == TfHash()(array));
    TF_AXIOM(TfHash()(array) == TfHash()(VtArray<int>(array)));
}

template <class T>
struct _TypedProxy : VtTypedValueProxyBase
{
    explicit _TypedProxy(T const &val) : val(val) {}
    T val;
};

template <class T>
T const &
VtGetProxiedObject(_TypedProxy<T> const &tp) {
    return tp.val;
}

static void
testTypedVtValueProxy()
{
    // Make a value holding double, and a proxy also holding a double.
    VtValue vdouble(1.234), vproxy(_TypedProxy<double>(1.234));

    TF_AXIOM(vdouble.IsHolding<double>());
    TF_AXIOM(vproxy.IsHolding<double>());
    TF_AXIOM(vproxy.IsHolding<_TypedProxy<double>>());

    TF_AXIOM(vdouble == vproxy);
    TF_AXIOM(TfStringify(vdouble) == TfStringify(vproxy));
    TF_AXIOM(vproxy.Get<double>() == 1.234);

    // Change the proxy double value to be not equal.
    vproxy = _TypedProxy<double>(2.345);
    TF_AXIOM(vproxy.IsHolding<double>());
    TF_AXIOM(vproxy.IsHolding<_TypedProxy<double>>());

    TF_AXIOM(vdouble != vproxy);
    TF_AXIOM(TfStringify(vdouble) != TfStringify(vproxy));
    TF_AXIOM(vproxy.Get<double>() == 2.345);

    // Swap the value in the proxy, this should collapse out the proxy.
    double d = 3.456;
    vproxy.UncheckedSwap(d);
    TF_AXIOM(d == 2.345);
    TF_AXIOM(vproxy.IsHolding<double>());
    TF_AXIOM(!vproxy.IsHolding<_TypedProxy<double>>());
    TF_AXIOM(vproxy.Get<double>() == 3.456);


    // Check that array API stuff works.
    VtFloatArray fa { 1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f };
    VtValue varray(fa), varrayProxy((_TypedProxy<VtFloatArray>(fa)));

    TF_AXIOM(varrayProxy.IsHolding<VtFloatArray>());
    TF_AXIOM(varrayProxy.IsHolding<_TypedProxy<VtFloatArray>>());
    
    TF_AXIOM(varrayProxy.IsArrayValued());
    TF_AXIOM(!varrayProxy.IsArrayEditValued());
    TF_AXIOM(varrayProxy.GetArraySize() == 7);
    TF_AXIOM(varrayProxy.GetElementTypeid() == typeid(float));
    TF_AXIOM(varrayProxy.Get<VtFloatArray>() == fa);

}

struct _ErasedDoubleProxy : VtErasedValueProxyBase
{
    explicit _ErasedDoubleProxy(double val) : val(val) {}
    mutable std::shared_ptr<VtValue> vtValue;
    double val;
};

bool VtErasedProxyHoldsType(_ErasedDoubleProxy const &,
                            std::type_info const &queryType) {
    return TfSafeTypeCompare(queryType, typeid(double));
}

TfType VtGetErasedProxiedTfType(_ErasedDoubleProxy const &) {
    return TfType::Find<double>();
}

VtValue const *VtGetErasedProxiedVtValue(_ErasedDoubleProxy const &p) {
    // This would need synchronization for thread safety in general, leaving it
    // out of the test for clarity's sake.
    if (!p.vtValue) {
        p.vtValue.reset(new VtValue(p.val));
    }
    return p.vtValue.get();
}

std::ostream &operator<<(std::ostream &o, _ErasedDoubleProxy const &p) {
    return VtStreamOut(p.val, o);
}

static void
testErasedVtValueProxy()
{
    // Make a value holding double, and a proxy also holding a double.
    VtValue vdouble(1.234), vproxy(_ErasedDoubleProxy(1.234));

    TF_AXIOM(vdouble.IsHolding<double>());
    TF_AXIOM(vproxy.IsHolding<double>());
    TF_AXIOM(vproxy.IsHolding<_ErasedDoubleProxy>());

    TF_AXIOM(vdouble == vproxy);
    TF_AXIOM(TfStringify(vdouble) == TfStringify(vproxy));
    TF_AXIOM(vproxy.Get<double>() == 1.234);

    // Change the proxy double value to be not equal.
    vproxy = _ErasedDoubleProxy(2.345);
    TF_AXIOM(vproxy.IsHolding<double>());
    TF_AXIOM(vproxy.IsHolding<_ErasedDoubleProxy>());

    TF_AXIOM(vdouble != vproxy);
    TF_AXIOM(TfStringify(vdouble) != TfStringify(vproxy));
    TF_AXIOM(vproxy.Get<double>() == 2.345);

    // Swap the value in the proxy, this should collapse out the proxy.
    double d = 3.456;
    vproxy.UncheckedSwap(d);
    TF_AXIOM(d == 2.345);
    TF_AXIOM(vproxy.IsHolding<double>());
    TF_AXIOM(!vproxy.IsHolding<_ErasedDoubleProxy>());
    TF_AXIOM(vproxy.Get<double>() == 3.456);
}

static void
testCombinedVtValueProxies()
{
    VtValue tproxy(_TypedProxy<double>(1.234));
    VtValue eproxy(_ErasedDoubleProxy(1.234));

    TF_AXIOM(tproxy.IsHolding<double>());
    TF_AXIOM(eproxy.IsHolding<double>());

    TF_AXIOM(tproxy == eproxy);
    TF_AXIOM(TfStringify(eproxy) == TfStringify(tproxy));
    TF_AXIOM(tproxy.Get<double>() == eproxy.Get<double>());

    tproxy.Swap(eproxy);
    
    TF_AXIOM(tproxy == eproxy);
    TF_AXIOM(TfStringify(eproxy) == TfStringify(tproxy));
    TF_AXIOM(tproxy.Get<double>() == eproxy.Get<double>());

    TF_AXIOM(tproxy.IsHolding<_ErasedDoubleProxy>());
    TF_AXIOM(eproxy.IsHolding<_TypedProxy<double>>());
}

struct Stringify
{
    std::string operator()(int x) const {
        return TfStringPrintf("int: %d", x);
    };

    std::string operator()(double x) const {
        return TfStringPrintf("double: %.2f", x);
    }

    std::string operator()(std::string const &str) const {
        return TfStringPrintf("string: '%s'", str.c_str());
    };

    template <class T>
    std::string operator()(VtArray<T> const &arr) const {
        return TfStringPrintf("array: sz=%zu", arr.size());
    }
    
    template <class T>
    std::string operator()(VtArrayEdit<T> const &arrayEdit) const {
        return "array edit";
    }

    std::string operator()(VtValue const &unknown) const {
        return "unknown type";
    }
};

struct RoundOrMinusOne
{
    int operator()(int x) const { return x; }

    int operator()(double x) const { return static_cast<int>(rint(x)); }

    int operator()(VtValue const &val) const { return -1; }
};

struct GetArraySize
{
    template <class T>
    size_t operator()(VtArray<T> const &array) const {
        return array.size();
    }

    template <class T>
    size_t operator()(VtArrayEdit<T> const &arrayEdit) const {
        return 0xED17;
    }

    size_t operator()(VtValue const &val) const {
        return ~0;
    }
};

template <class T, class U>
struct IsSameOrArrayOfVisitor
{
    static std::string Visit() {
        return std::is_same_v<T, U> ? "same" : "different";
    }
};

template <class T>
struct GetSizeOfVisitor
{
    static size_t Visit() { return sizeof(T); }
};

template <class T, class U>
struct IsSameTypeVisitor
{
    static bool Visit() { return std::is_same_v<T, U>; }
};

template <class T, class U>
struct IsSameOrArrayOfVisitor<VtArray<T>, U>
{
    static std::string Visit() {
        return std::is_same_v<T, U> ? "same" : "different";
    }
};

template <class U>
struct IsSameOrArrayOfVisitor<VtValue, U>
{
    static std::string Visit() {
        return "unknown";
    }
};

// The following: MakeNew, WrapperBase, SingleWrapper, and ArrayWrapper demo how
// to use VtVisitValueType that takes a template-template argument to invoke
// things like factory Type<T>::New() functions where T is the held-type of a
// VtValue.

template <class T, template <class ...> class Template>
struct MakeNew {
    template <class ...Args>
    static auto Visit(Args&&...args) {
        return Template<T>::New(std::forward<Args>(args)...);
    }
};

class WrapperBase {
public:
    virtual ~WrapperBase() = default;
};

template <class T>
class SingleWrapper : public WrapperBase
{
public:
    T obj;
    static std::unique_ptr<WrapperBase> New() {
        return std::make_unique<SingleWrapper>();
    }
    virtual ~SingleWrapper() = default;
};

template <class T>
class ArrayWrapper : public WrapperBase
{
public:
    std::unique_ptr<T []> array;
    static std::unique_ptr<WrapperBase> New(size_t sz) {
        return std::unique_ptr<ArrayWrapper>(new ArrayWrapper(sz));
    }
    virtual ~ArrayWrapper() = default;
private:
    explicit ArrayWrapper(size_t sz)
        : array(std::make_unique<T []>(sz)) {}
};

static void
testVisitValue()
{
    VtValue iv(123);
    VtValue dv(1.23);
    VtValue fv(2.34f);
    VtValue hv(GfHalf(3.45));
    VtValue sv(std::string("hello"));
    VtValue av(VtArray<float>(123));
    VtValue ov(std::vector<float>(123));
    VtValue evf(VtArrayEdit<float> {});
    VtValue evi(VtArrayEdit<int> {});

    TF_AXIOM(VtVisitValue(iv, Stringify()) == "int: 123");
    TF_AXIOM(VtVisitValue(dv, Stringify()) == "double: 1.23");
    TF_AXIOM(VtVisitValue(fv, Stringify()) == "double: 2.34");
    TF_AXIOM(VtVisitValue(hv, Stringify()) == "double: 3.45");
    TF_AXIOM(VtVisitValue(sv, Stringify()) == "string: 'hello'");
    TF_AXIOM(VtVisitValue(av, Stringify()) == "array: sz=123");
    TF_AXIOM(VtVisitValue(ov, Stringify()) == "unknown type");
    TF_AXIOM(VtVisitValue(evf, Stringify()) == "array edit");
    TF_AXIOM(VtVisitValue(evi, Stringify()) == "array edit");
    
    TF_AXIOM(VtVisitValue(iv, RoundOrMinusOne()) == 123);
    TF_AXIOM(VtVisitValue(dv, RoundOrMinusOne()) == 1);
    TF_AXIOM(VtVisitValue(fv, RoundOrMinusOne()) == 2);
    TF_AXIOM(VtVisitValue(hv, RoundOrMinusOne()) == 3);
    TF_AXIOM(VtVisitValue(sv, RoundOrMinusOne()) == -1);
    TF_AXIOM(VtVisitValue(av, RoundOrMinusOne()) == -1);
    TF_AXIOM(VtVisitValue(ov, RoundOrMinusOne()) == -1);
    TF_AXIOM(VtVisitValue(evf, RoundOrMinusOne()) == -1);
    TF_AXIOM(VtVisitValue(evi, RoundOrMinusOne()) == -1);
    
    TF_AXIOM(VtVisitValue(av, GetArraySize()) == 123);
    TF_AXIOM(VtVisitValue(iv, GetArraySize()) == size_t(~0));
    TF_AXIOM(VtVisitValue(
                 VtValue(VtArray<GfVec3d>(234)), GetArraySize()) == 234);
    TF_AXIOM(VtVisitValue(evf, GetArraySize()) == 0xED17);
    TF_AXIOM(VtVisitValue(evi, GetArraySize()) == 0xED17);

    // Test that passing extra arguments and TfOverloads works.
    auto multiply = TfOverloads {
        [](int val, int scl=2) { return val * scl; },
        [](double val, int scl=2) { return static_cast<int>(rint(val * scl)); },
        [](VtValue const &val, int scl=2) { return -1; }
    };

    TF_AXIOM(VtVisitValue(iv, multiply) == 246);
    TF_AXIOM(VtVisitValue(dv, multiply) == 2);
    TF_AXIOM(VtVisitValue(fv, multiply) == 5);
    TF_AXIOM(VtVisitValue(sv, multiply) == -1.0);

    TF_AXIOM(VtVisitValue(iv, multiply, 3) == 369);
    TF_AXIOM(VtVisitValue(dv, multiply, 3) == 4);
    TF_AXIOM(VtVisitValue(fv, multiply, 3) == 7);
    TF_AXIOM(VtVisitValue(sv, multiply, 3) == -1.0);

    // VtVisitValueType with just type arguments.
    TF_AXIOM((VtVisitValueType<
              IsSameOrArrayOfVisitor, int>(iv) == "same"));
    TF_AXIOM((VtVisitValueType<
              IsSameOrArrayOfVisitor, int>(fv) == "different"));
    TF_AXIOM((VtVisitValueType<
              IsSameOrArrayOfVisitor, float>(fv) == "same"));
    TF_AXIOM((VtVisitValueType<
              IsSameOrArrayOfVisitor, std::string>(sv) == "same"));
    TF_AXIOM((VtVisitValueType<
              IsSameOrArrayOfVisitor, float>(av) == "same"));
    TF_AXIOM((VtVisitValueType<
              IsSameOrArrayOfVisitor, VtArray<float>>(av) == "different"));
    TF_AXIOM((VtVisitValueType<
              IsSameOrArrayOfVisitor, std::vector<float>>(ov) == "unknown"));

    {
        // VtVisitValueType with a template-template argument.
        std::unique_ptr<WrapperBase> iwrap =
            VtVisitValueType<MakeNew, SingleWrapper>(iv);
        TF_AXIOM(dynamic_cast<SingleWrapper<int> *>(iwrap.get()));

        std::unique_ptr<WrapperBase> iawrap =
            VtVisitValueType<MakeNew, ArrayWrapper>(iv, 123);
        TF_AXIOM(dynamic_cast<ArrayWrapper<int> *>(iawrap.get()));

        std::unique_ptr<WrapperBase> swrap =
            VtVisitValueType<MakeNew, SingleWrapper>(sv);
        TF_AXIOM(dynamic_cast<SingleWrapper<std::string> *>(swrap.get()));
        
        std::unique_ptr<WrapperBase> sawrap =
            VtVisitValueType<MakeNew, ArrayWrapper>(sv, 123);
        TF_AXIOM(dynamic_cast<ArrayWrapper<std::string> *>(sawrap.get()));
    }
}

static void
testExtVisitValue()
{
    // Extended types -- registered via VT_ADD_EXT_VISIT_VALUE_TYPE above.
    VtValue extA(_ExtTypeA{42});
    VtValue extB(_ExtTypeB{"hello"});

    // Known type and truly unknown type for comparison.
    VtValue iv(123);
    VtValue ov(std::vector<float>(5));

    struct Visitor {
        std::string operator()(_ExtTypeA const &a) const {
            return TfStringPrintf("ExtTypeA: %d", a.value);
        }
        std::string operator()(_ExtTypeB const &b) const {
            return TfStringPrintf("ExtTypeB: %s", b.name.c_str());
        }
        std::string operator()(int x) const {
            return TfStringPrintf("int: %d", x);
        }
        std::string operator()(VtValue const &) const {
            return "fallback";
        }
    };

    // Extended types should dispatch to their specific overloads.
    TF_AXIOM(VtVisitValue(extA, Visitor()) == "ExtTypeA: 42");
    TF_AXIOM(VtVisitValue(extB, Visitor()) == "ExtTypeB: hello");

    // Known types still dispatch correctly.
    TF_AXIOM(VtVisitValue(iv, Visitor()) == "int: 123");

    // Truly unknown types still get the VtValue fallback.
    TF_AXIOM(VtVisitValue(ov, Visitor()) == "fallback");

    // Without ext types, extended types get the fallback.
    TF_AXIOM(VtVisitValueWithExtTypes<TfMetaList<>>
             ::VisitValue(extA, Visitor()) == "fallback");
    TF_AXIOM(VtVisitValueWithExtTypes<TfMetaList<>>
             ::VisitValue(extB, Visitor()) == "fallback");

    // SFINAE: visitor that can't accept _ExtTypeA should fall back to VtValue.
    struct PartialVisitor {
        std::string operator()(_ExtTypeB const &b) const {
            return "got B";
        }
        std::string operator()(VtValue const &) const {
            return "fallback";
        }
    };

    TF_AXIOM(VtVisitValue(extA, PartialVisitor()) == "fallback");
    TF_AXIOM(VtVisitValue(extB, PartialVisitor()) == "got B");

    // --- VtVisitValueType with extended types ---

    TF_AXIOM((VtVisitValueType<GetSizeOfVisitor>(iv) == sizeof(int)));
    TF_AXIOM((VtVisitValueType<GetSizeOfVisitor>(extA) == sizeof(_ExtTypeA)));
    TF_AXIOM((VtVisitValueType<GetSizeOfVisitor>(extB) == sizeof(_ExtTypeB)));
    TF_AXIOM((VtVisitValueType<GetSizeOfVisitor>(ov) == sizeof(VtValue)));

    // Without ext types, extended types get VtValue.
    TF_AXIOM((VtVisitValueWithExtTypes<TfMetaList<>>
              ::VisitType<GetSizeOfVisitor>(extA) == sizeof(VtValue)));
    TF_AXIOM((VtVisitValueWithExtTypes<TfMetaList<>>
              ::VisitType<GetSizeOfVisitor>(extB) == sizeof(VtValue)));

    // VtVisitValueType with type args and extended types.
    TF_AXIOM((VtVisitValueType<IsSameTypeVisitor, _ExtTypeA>(extA) == true));
    TF_AXIOM((VtVisitValueType<IsSameTypeVisitor, _ExtTypeA>(extB) == false));
    TF_AXIOM((VtVisitValueType<IsSameTypeVisitor, _ExtTypeB>(extB) == true));
    TF_AXIOM((VtVisitValueType<IsSameTypeVisitor, int>(iv) == true));
    TF_AXIOM((VtVisitValueType<IsSameTypeVisitor, int>(ov) == false));
}

static void
testExtVisitValueHashDispatch()
{
    // This test exercises the hash-table dispatch path, which is used when
    // the extended type list exceeds Vt_VisitValueHashThreshold (currently 8).
    // We have 9 registered ext types (A-I), so all dispatch goes through the
    // hash table.
    static_assert(9 > Vt_VisitValueHashThreshold);

    VtValue a(_ExtTypeA{7});
    VtValue b(_ExtTypeB{"world"});
    VtValue c(_ExtTypeC{10});
    VtValue d(_ExtTypeD{20});
    VtValue e(_ExtTypeE{30});
    VtValue f(_ExtTypeF{40});
    VtValue g(_ExtTypeG{50});
    VtValue h(_ExtTypeH{60});
    VtValue i(_ExtTypeI{70});

    VtValue iv(123);
    VtValue ov(std::vector<float>(5));

    // VtVisitValue: check all ext types dispatch correctly.
    struct Visitor {
        int operator()(_ExtTypeA const &x) const { return x.value; }
        int operator()(_ExtTypeB const &x) const { return -2; }
        int operator()(_ExtTypeC const &x) const { return x.x; }
        int operator()(_ExtTypeD const &x) const { return x.x; }
        int operator()(_ExtTypeE const &x) const { return x.x; }
        int operator()(_ExtTypeF const &x) const { return x.x; }
        int operator()(_ExtTypeG const &x) const { return x.x; }
        int operator()(_ExtTypeH const &x) const { return x.x; }
        int operator()(_ExtTypeI const &x) const { return x.x; }
        int operator()(int x) const { return x; }
        int operator()(VtValue const &) const { return -1; }
    };

    TF_AXIOM(VtVisitValue(a, Visitor()) == 7);
    TF_AXIOM(VtVisitValue(b, Visitor()) == -2);
    TF_AXIOM(VtVisitValue(c, Visitor()) == 10);
    TF_AXIOM(VtVisitValue(d, Visitor()) == 20);
    TF_AXIOM(VtVisitValue(e, Visitor()) == 30);
    TF_AXIOM(VtVisitValue(f, Visitor()) == 40);
    TF_AXIOM(VtVisitValue(g, Visitor()) == 50);
    TF_AXIOM(VtVisitValue(h, Visitor()) == 60);
    TF_AXIOM(VtVisitValue(i, Visitor()) == 70);

    // Known types still go through the jump table.
    TF_AXIOM(VtVisitValue(iv, Visitor()) == 123);

    // Unknown types still fall through.
    TF_AXIOM(VtVisitValue(ov, Visitor()) == -1);

    // VtVisitValueType: check ext types dispatch via hash table.
    TF_AXIOM((VtVisitValueType<GetSizeOfVisitor>(a)  == sizeof(_ExtTypeA)));
    TF_AXIOM((VtVisitValueType<GetSizeOfVisitor>(i)  == sizeof(_ExtTypeI)));
    TF_AXIOM((VtVisitValueType<GetSizeOfVisitor>(iv) == sizeof(int)));
    TF_AXIOM((VtVisitValueType<GetSizeOfVisitor>(ov) == sizeof(VtValue)));

    TF_AXIOM((VtVisitValueType<IsSameTypeVisitor, _ExtTypeI>(i) == true));
    TF_AXIOM((VtVisitValueType<IsSameTypeVisitor, _ExtTypeI>(a) == false));
}

template <typename T>
static void
AssertIsHoldingKnownType(const VtValue &val)
{
    switch (val.GetKnownValueTypeIndex()) {
    case VtGetKnownValueTypeIndex<T>():
        break;
    default:
        TF_FATAL_ERROR("Expected %s (index=%d); got index %d",
                       ArchGetDemangled<T>().c_str(),
                       VtGetKnownValueTypeIndex<T>(),
                       val.GetKnownValueTypeIndex());
    }
}

struct TypeNotKnownToVt {};

static void
testKnownValueTypeIndex()
{
    VtValue iv(123);
    VtValue dv(1.23);
    VtValue fv(2.34f);
    VtValue hv(GfHalf(3.45));
    VtValue sv(std::string("hello"));
    VtValue av(VtArray<float>(123));

    AssertIsHoldingKnownType<int>(iv);
    AssertIsHoldingKnownType<double>(dv);
    AssertIsHoldingKnownType<float>(fv);
    AssertIsHoldingKnownType<GfHalf>(hv);
    AssertIsHoldingKnownType<std::string>(sv);
    AssertIsHoldingKnownType<VtArray<float>>(av);

    TF_AXIOM(VtIsKnownValueType<int>());
    TF_AXIOM(VtIsKnownValueType<VtArray<GfVec3d>>());
    TF_AXIOM(!VtIsKnownValueType<void>());
    TF_AXIOM(!VtIsKnownValueType<TypeNotKnownToVt>());
}

static void testVtCheapToCopy() {
    static_assert(VtValueTypeHasCheapCopy<float>::value, "");
    static_assert(VtValueTypeHasCheapCopy<int>::value, "");
    static_assert(VtValueTypeHasCheapCopy<GfVec3d>::value, "");
    static_assert(VtValueTypeHasCheapCopy<TfToken>::value, "");
    static_assert(!VtValueTypeHasCheapCopy<std::string>::value, "");
    static_assert(!VtValueTypeHasCheapCopy<VtArray<float>>::value, "");
    static_assert(!VtValueTypeHasCheapCopy<VtArray<TfToken>>::value, "");
}

static void testVtValueForwarding()
{
    // _MoveCounter is larger than a pointer (remote storage) and tracks copies
    // vs moves through the VtValue forwarding chain.

    // Ctor from rvalue should move, not copy.
    {
        _MoveCounter obj(42);
        VtValue v(std::move(obj));
        TF_AXIOM(v.IsHolding<_MoveCounter>());
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().value == 42);
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().copies == 0);
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().moves > 0);
    }

    // Ctor from lvalue should copy, not move.
    {
        _MoveCounter obj(7);
        VtValue v(obj);
        TF_AXIOM(v.IsHolding<_MoveCounter>());
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().value == 7);
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().copies > 0);
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().moves == 0);
    }

    // Assignment from rvalue should move, not copy.
    {
        VtValue v;
        _MoveCounter obj(99);
        v = std::move(obj);
        TF_AXIOM(v.IsHolding<_MoveCounter>());
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().value == 99);
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().copies == 0);
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().moves > 0);
    }

    // Assignment from lvalue should copy, not move.
    {
        VtValue v;
        _MoveCounter obj(55);
        v = obj;
        TF_AXIOM(v.IsHolding<_MoveCounter>());
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().value == 55);
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().copies > 0);
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().moves == 0);
    }

    // Reassignment from rvalue over existing held value.
    {
        VtValue v(_MoveCounter(1));
        _MoveCounter obj(2);
        v = std::move(obj);
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().value == 2);
        TF_AXIOM(v.UncheckedGet<_MoveCounter>().copies == 0);
    }

    // Local-storage type (int fits locally): rvalue and lvalue both work.
    {
        int x = 123;
        VtValue v1(std::move(x));
        TF_AXIOM(v1.IsHolding<int>() && v1.UncheckedGet<int>() == 123);

        int y = 456;
        VtValue v2(y);
        TF_AXIOM(v2.IsHolding<int>() && v2.UncheckedGet<int>() == 456);
    }

    // String from rvalue should move.
    {
        std::string s(200, 'x');
        const char *ptr = s.data();
        VtValue v(std::move(s));
        TF_AXIOM(v.IsHolding<std::string>());
        // If the string was moved, the internal buffer pointer is preserved.
        TF_AXIOM(v.UncheckedGet<std::string>().data() == ptr);
    }

    // String from lvalue should copy.
    {
        std::string s(200, 'y');
        const char *ptr = s.data();
        VtValue v(s);
        TF_AXIOM(v.IsHolding<std::string>());
        // Copy means different buffer.
        TF_AXIOM(v.UncheckedGet<std::string>().data() != ptr);
        // Original is intact.
        TF_AXIOM(s == std::string(200, 'y'));
    }

    // char* still maps to std::string (Vt_ValueGetStored).
    {
        const char *lit = "hello";
        VtValue v(lit);
        TF_AXIOM(v.IsHolding<std::string>());
        TF_AXIOM(v.UncheckedGet<std::string>() == "hello");
    }

    // VtValue copy/move ctors still work correctly for all value categories.
    // The non-template VtValue overloads must beat the forwarding templates
    // for every cv/ref combination, otherwise infinite recursion results
    // from the template trying to store a VtValue inside a VtValue.
    {
        VtValue v1(42);

        // Non-const lvalue (VtValue &).
        VtValue v2(v1);
        TF_AXIOM(v2.IsHolding<int>() && v2.UncheckedGet<int>() == 42);

        // Const lvalue (VtValue const &).
        const VtValue &cv1 = v1;
        VtValue v3(cv1);
        TF_AXIOM(v3.IsHolding<int>() && v3.UncheckedGet<int>() == 42);

        // Non-const rvalue (VtValue &&).
        VtValue v4(std::move(v1));
        TF_AXIOM(v4.IsHolding<int>() && v4.UncheckedGet<int>() == 42);
        TF_AXIOM(v1.IsEmpty());

        // Const rvalue (VtValue const &&).
        const VtValue cv2(99);
        VtValue v5(std::move(cv2));
        TF_AXIOM(v5.IsHolding<int>() && v5.UncheckedGet<int>() == 99);
    }

    // VtValue assignment for all value categories.
    {
        VtValue v1(42);
        VtValue v;

        // Non-const lvalue.
        v = v1;
        TF_AXIOM(v.IsHolding<int>() && v.UncheckedGet<int>() == 42);

        // Const lvalue.
        const VtValue &cv1 = v1;
        v = cv1;
        TF_AXIOM(v.IsHolding<int>() && v.UncheckedGet<int>() == 42);

        // Non-const rvalue.
        v = std::move(v1);
        TF_AXIOM(v.IsHolding<int>() && v.UncheckedGet<int>() == 42);
        TF_AXIOM(v1.IsEmpty());

        // Const rvalue.
        const VtValue cv2(77);
        v = std::move(cv2);
        TF_AXIOM(v.IsHolding<int>() && v.UncheckedGet<int>() == 77);
    }

    // VtValue through template forwarding - the common real-world path where
    // const VtValue&& can appear.
    {
        auto forward_construct = [](auto &&val) {
            return VtValue(std::forward<decltype(val)>(val));
        };
        auto forward_assign = [](VtValue &dst, auto &&val) {
            dst = std::forward<decltype(val)>(val);
        };

        VtValue v1(42);
        const VtValue cv(55);

        // Forward non-const lvalue.
        VtValue r1 = forward_construct(v1);
        TF_AXIOM(r1.IsHolding<int>() && r1.UncheckedGet<int>() == 42);

        // Forward const lvalue.
        VtValue r2 = forward_construct(cv);
        TF_AXIOM(r2.IsHolding<int>() && r2.UncheckedGet<int>() == 55);

        // Forward non-const rvalue.
        VtValue r3 = forward_construct(VtValue(66));
        TF_AXIOM(r3.IsHolding<int>() && r3.UncheckedGet<int>() == 66);

        // Forward const rvalue (the tricky case).
        VtValue r4 = forward_construct(std::move(cv));
        TF_AXIOM(r4.IsHolding<int>() && r4.UncheckedGet<int>() == 55);

        // Same via assignment.
        VtValue dst;
        forward_assign(dst, v1);
        TF_AXIOM(dst.UncheckedGet<int>() == 42);
        forward_assign(dst, cv);
        TF_AXIOM(dst.UncheckedGet<int>() == 55);
        forward_assign(dst, VtValue(88));
        TF_AXIOM(dst.UncheckedGet<int>() == 88);
        forward_assign(dst, std::move(cv));
        TF_AXIOM(dst.UncheckedGet<int>() == 55);
    }

    // Cv-qualified arguments: VtValue always holds the unqualified type.
    {
        const int ci = 10;
        VtValue v1(ci);
        TF_AXIOM(v1.IsHolding<int>());
        TF_AXIOM(v1.UncheckedGet<int>() == 10);

        // const rvalue (int const &&).
        VtValue v2(std::move(ci));
        TF_AXIOM(v2.IsHolding<int>());
        TF_AXIOM(v2.UncheckedGet<int>() == 10);

        // volatile int.
        volatile int vi = 20;
        VtValue v3(vi);
        TF_AXIOM(v3.IsHolding<int>());
        TF_AXIOM(v3.UncheckedGet<int>() == 20);

        // const volatile.
        const volatile int cvi = 30;
        VtValue v4(cvi);
        TF_AXIOM(v4.IsHolding<int>());
        TF_AXIOM(v4.UncheckedGet<int>() == 30);

        // Assignment from const rvalue string -- can't steal the buffer (move
        // from const falls back to copy), but stores as std::string.
        const std::string cs(200, 'z');
        const char *origPtr = cs.data();
        VtValue v5;
        v5 = std::move(cs);
        TF_AXIOM(v5.IsHolding<std::string>());
        TF_AXIOM(v5.UncheckedGet<std::string>() == std::string(200, 'z'));
        // Move from const can't steal the buffer -- it's a copy.
        TF_AXIOM(v5.UncheckedGet<std::string>().data() != origPtr);
    }

    // Bitfield construction and assignment - the T const& overload handles
    // bitfields via implicit materialization to a temporary.
    {
        struct Bits {
            unsigned u1 : 1;
            unsigned u4 : 4;
            int s3 : 3;
            bool b : 1;
        };
        Bits bits{};
        bits.u1 = 1;
        bits.u4 = 13;
        bits.s3 = -2;
        bits.b = true;

        // Construction from bitfields preserves the declared type.
        VtValue vu1(bits.u1);
        TF_AXIOM(vu1.IsHolding<unsigned>());
        TF_AXIOM(vu1.UncheckedGet<unsigned>() == 1);

        VtValue vu4(bits.u4);
        TF_AXIOM(vu4.IsHolding<unsigned>());
        TF_AXIOM(vu4.UncheckedGet<unsigned>() == 13);

        VtValue vs3(bits.s3);
        TF_AXIOM(vs3.IsHolding<int>());
        TF_AXIOM(vs3.UncheckedGet<int>() == -2);

        VtValue vb(bits.b);
        TF_AXIOM(vb.IsHolding<bool>());
        TF_AXIOM(vb.UncheckedGet<bool>() == true);

        // Assignment from bitfields.
        VtValue v;
        v = bits.u4;
        TF_AXIOM(v.IsHolding<unsigned>());
        TF_AXIOM(v.UncheckedGet<unsigned>() == 13);

        v = bits.s3;
        TF_AXIOM(v.IsHolding<int>());
        TF_AXIOM(v.UncheckedGet<int>() == -2);

        // Reassignment over existing value from a bitfield.
        VtValue v2(std::string("replace me"));
        v2 = bits.u1;
        TF_AXIOM(v2.IsHolding<unsigned>());
        TF_AXIOM(v2.UncheckedGet<unsigned>() == 1);
    }

    // Enum-typed bitfields.
    {
        enum Color : unsigned { Red, Green, Blue };
        struct Flags {
            Color c : 2;
        };
        Flags f{};
        f.c = Blue;

        VtValue vc(f.c);
        TF_AXIOM(vc.IsHolding<Color>());
        TF_AXIOM(vc.UncheckedGet<Color>() == Blue);

        VtValue v2;
        v2 = f.c;
        TF_AXIOM(v2.IsHolding<Color>());
        TF_AXIOM(v2.UncheckedGet<Color>() == Blue);
    }
}

static void testVtValueRef()
{
    VtValueRef ref;
    TF_AXIOM(ref.IsEmpty());

    {
        int i = 123;
        ref = VtValueRef(i);
        TF_AXIOM(!ref.IsEmpty() && ref.IsHolding<int>());
        TF_AXIOM(ref.Get<int>() == 123);
    }

    {
        float f = 2.34;
        ref = VtValueRef(f);
        TF_AXIOM(!ref.IsEmpty() && ref.IsHolding<float>());
        TF_AXIOM(ref.Get<float>() == 2.34f);
    }

    {
        std::string s = "hello world";
        ref = VtValueRef(s);
        TF_AXIOM(ref.IsHolding<std::string>());
        TF_AXIOM(ref.Get<std::string>() == "hello world");
    }

    {
        // Test that string literals, which pass thru VtValueRef as const char
        // *, will properly convert to VtValues holding std::strings.
        std::string fromLiteral = [](VtValueRef literal) {
            return VtValue { literal }.Get<std::string>();
        }("hello literal");
        TF_AXIOM(fromLiteral == "hello literal");
    }

    {
        // There are some exotic cases where we put function pointers into
        // VtValues -- check that VtValueRef can handle this.
        auto fnPtr = +[](int x) { return x + x; };

        VtValueRef fRef { fnPtr };

        TF_AXIOM(!fRef.IsEmpty());
        TF_AXIOM(fRef.IsHolding<int (*)(int)>());
        TF_AXIOM(fRef.Get<int (*)(int)>()(123) == 246);
    }

    {
        VtIntArray ia = {1, 2, 3, 4};
        ref = VtValueRef(ia);
        TF_AXIOM(ref.IsHolding<VtIntArray>());
        TF_AXIOM(ref.IsArrayValued());
        TF_AXIOM(ref.GetArraySize() == 4);
        TF_AXIOM(ref.GetElementTypeid() == typeid(int));
    }

    {
        VtValue intVal { 321 };
        
        ref = intVal.Ref();
        TF_AXIOM(!ref.IsEmpty() && ref.IsHolding<int>());
        TF_AXIOM(ref.Get<int>() == 321);

        VtValue fromRef = ref;
        TF_AXIOM(!fromRef.IsEmpty() && fromRef.IsHolding<int>());
        TF_AXIOM(fromRef.Get<int>() == 321);

        VtValue explicitRef(ref);
        TF_AXIOM(!explicitRef.IsEmpty() && explicitRef.IsHolding<int>());
        TF_AXIOM(explicitRef.Get<int>() == 321);
    }

    // VtValueRef -> VtValue construction and assignment for all value
    // categories.  The non-template VtValueRef overloads must beat the
    // forwarding templates for every cv/ref combination.
    {
        int x = 42;
        VtValueRef ref(x);

        // Non-const lvalue (VtValueRef &).
        VtValue v1(ref);
        TF_AXIOM(v1.IsHolding<int>() && v1.UncheckedGet<int>() == 42);

        // Const lvalue (VtValueRef const &).
        const VtValueRef &cref = ref;
        VtValue v2(cref);
        TF_AXIOM(v2.IsHolding<int>() && v2.UncheckedGet<int>() == 42);

        // Non-const rvalue (VtValueRef &&).
        VtValue v3 { VtValueRef(x) };
        TF_AXIOM(v3.IsHolding<int>() && v3.UncheckedGet<int>() == 42);

        // Const rvalue (VtValueRef const &&).
        const VtValueRef cref2(x);
        VtValue v4 { std::move(cref2) };
        TF_AXIOM(v4.IsHolding<int>() && v4.UncheckedGet<int>() == 42);
    }

    {
        int x = 99;
        VtValueRef ref(x);
        VtValue v;

        // Assignment from non-const lvalue.
        v = ref;
        TF_AXIOM(v.IsHolding<int>() && v.UncheckedGet<int>() == 99);

        // Assignment from const lvalue.
        const VtValueRef &cref = ref;
        v = cref;
        TF_AXIOM(v.IsHolding<int>() && v.UncheckedGet<int>() == 99);

        // Assignment from non-const rvalue.
        v = VtValueRef(x);
        TF_AXIOM(v.IsHolding<int>() && v.UncheckedGet<int>() == 99);

        // Assignment from const rvalue.
        const VtValueRef cref2(x);
        v = std::move(cref2);
        TF_AXIOM(v.IsHolding<int>() && v.UncheckedGet<int>() == 99);
    }

    // VtValueRef through template forwarding.
    {
        int x = 77;
        VtValueRef ref(x);
        const VtValueRef cref(x);

        auto forwardConstruct = [](auto &&val) {
            return VtValue(std::forward<decltype(val)>(val));
        };
        auto forwardAssign = [](VtValue &dst, auto &&val) {
            dst = std::forward<decltype(val)>(val);
        };

        VtValue r1 = forwardConstruct(ref);
        TF_AXIOM(r1.IsHolding<int>() && r1.UncheckedGet<int>() == 77);

        VtValue r2 = forwardConstruct(cref);
        TF_AXIOM(r2.IsHolding<int>() && r2.UncheckedGet<int>() == 77);

        VtValue r3 = forwardConstruct(VtValueRef(x));
        TF_AXIOM(r3.IsHolding<int>() && r3.UncheckedGet<int>() == 77);

        VtValue r4 = forwardConstruct(std::move(cref));
        TF_AXIOM(r4.IsHolding<int>() && r4.UncheckedGet<int>() == 77);

        VtValue dst;
        forwardAssign(dst, ref);
        TF_AXIOM(dst.UncheckedGet<int>() == 77);
        forwardAssign(dst, cref);
        TF_AXIOM(dst.UncheckedGet<int>() == 77);
        forwardAssign(dst, VtValueRef(x));
        TF_AXIOM(dst.UncheckedGet<int>() == 77);
        forwardAssign(dst, std::move(cref));
        TF_AXIOM(dst.UncheckedGet<int>() == 77);
    }

    {
        int counter = 0;

        VtMutableValueRef ref { counter };

        TF_AXIOM(ref.IsHolding<int>());
        TF_AXIOM(ref.Get<int>() == 0);

        ref = 1;
        
        TF_AXIOM(ref.Get<int>() == 1);
        TF_AXIOM(counter == 1);

        ref.UncheckedAssign(2);

        TF_AXIOM(ref.Get<int>() == 2);
        TF_AXIOM(counter == 2);

        TF_AXIOM(ref.Mutate<int>([](int &c) { c *= 10; }));
        TF_AXIOM(ref.Get<int>() == 20);
        TF_AXIOM(counter == 20);

        int tmp = 999;
        ref.Swap(tmp);
        TF_AXIOM(tmp == 20);
        TF_AXIOM(counter == 999);
        TF_AXIOM(ref.Get<int>() == 999);
    }
}

static void
testVtValueComposeOver()
{
    VtValue val { 123 };
    TF_AXIOM(!val.CanComposeOver());
    TF_AXIOM(!VtValueRef { 123 }.CanComposeOver());

    VtIntArrayEdit iae;
    VtValue iaev { iae };
    TF_AXIOM(iaev.CanComposeOver());
    TF_AXIOM(VtValueRef { iae }.CanComposeOver());

    VtIntArrayEditBuilder builder;
    VtIntArrayEdit zeroNine = builder
        .Prepend(0)
        .Append(9)
        .FinalizeAndReset();

    VtValue zeroNineVal { zeroNine };
    VtValue emptyArrayVal { VtIntArray {} };

    VtValue znVal = VtValueComposeOver(zeroNineVal, emptyArrayVal);
    TF_AXIOM(znVal.IsHolding<VtIntArray>());
    TF_AXIOM((znVal.Get<VtIntArray>() == VtIntArray {0,9}));

    znVal = VtValueComposeOver(zeroNineVal, znVal);
    TF_AXIOM(znVal.IsHolding<VtIntArray>());
    TF_AXIOM((znVal.Get<VtIntArray>() == VtIntArray {0,0,9,9}));

    {
        // Check dictionaries with composing types.
        const VtDictionary strong = {
            { "zn", zeroNineVal },
            { "ea", emptyArrayVal },
            { "sub", VtValue {
                    VtDictionary {
                        { "zn", zeroNineVal },
                        { "ea", emptyArrayVal }
                    }
                }
            }
        };
                    
        const VtDictionary weak = {
            { "zn", VtValue { VtIntArray { 7,7,7 } } },
            { "ea", VtValue { VtIntArray { 8,8,8 } } },
            { "sub", VtValue {
                    VtDictionary {
                        { "zn", VtValue { VtIntArray { 7,7,7 } } },
                        { "ea", VtValue { VtIntArray { 8,8,8 } } }
                    }
                }
            }
        };

        VtValue comp = VtValueComposeOver(strong, weak);
        TF_AXIOM(comp.IsHolding<VtDictionary>());

        const VtDictionary expectedComp = {
            { "zn", VtValue { VtIntArray { 0,7,7,7,9 } } },
            { "ea", emptyArrayVal },
            { "sub", VtValue {
                    VtDictionary {
                        { "zn", VtValue { VtIntArray { 0,7,7,7,9 } } },
                        { "ea", emptyArrayVal }
                    }
                }
            }
        };
        TF_AXIOM(comp == expectedComp);

        VtValue compBG = VtValueComposeOver(strong, VtBackground);
        TF_AXIOM(compBG.IsHolding<VtDictionary>());
        const VtDictionary expectedCompBG = {
            { "zn", VtValue { VtIntArray { 0,9 } } },
            { "ea", emptyArrayVal },
            { "sub", VtValue {
                    VtDictionary {
                        { "zn", VtValue { VtIntArray { 0,9 } } },
                        { "ea", emptyArrayVal }
                    }
                }
            }
        };
        TF_AXIOM(compBG == expectedCompBG);
    }
}

namespace {
template <int Tag>
struct _ComposeElem {
    int v = 0;
    bool operator==(_ComposeElem const &o) const { return v == o.v; }
    template <class HashState>
    friend void TfHashAppend(HashState &h, _ComposeElem const &e) {
        h.Append(e.v);
    }
};
using _RegisteredElem = _ComposeElem<0>;
using _UnregisteredElem = _ComposeElem<1>;
using _UnrelatedElem = _ComposeElem<2>;

size_t
_NumErrors(TfErrorMark const &m)
{
    size_t n = 0;
    for (TfError const &err: m) {
        TF_UNUSED(err);
        ++n;
    }
    return n;
}
}

static void
testVtArrayEditComposeOverRegistration()
{
    // A registered element type composes over arrays, array edits, and the
    // background.
    {
        VtRegisterArrayEditComposeOver<_RegisteredElem>();

        using Array = VtArray<_RegisteredElem>;
        using Edit = VtArrayEdit<_RegisteredElem>;
        const Edit appendOne = VtArrayEditBuilder<_RegisteredElem>()
            .Append({1}).FinalizeAndReset();
        const Array zero { {0} };

        TF_AXIOM(VtValueTypeCanComposeOver(typeid(Edit)));
        TF_AXIOM(VtValueCanComposeOver(appendOne, zero));

        VtValue overArray = VtValueComposeOver(appendOne, zero);
        TF_AXIOM(overArray.IsHolding<Array>());
        TF_AXIOM((overArray.UncheckedGet<Array>() == Array { {0}, {1} }));

        VtValue overEdit = VtValueComposeOver(appendOne, appendOne);
        TF_AXIOM(overEdit.IsHolding<Edit>());
        TF_AXIOM((VtValueComposeOver(overEdit, VtBackground)
                  .Get<Array>() == Array { {1}, {1} }));

        VtValue overBG = VtValueComposeOver(appendOne, VtBackground);
        TF_AXIOM(overBG.IsHolding<Array>());
        TF_AXIOM((overBG.UncheckedGet<Array>() == Array { {1} }));
    }

    // A missing registration returns the stronger value and issues a coding
    // error, once per array edit type.
    {
        using Array = VtArray<_UnregisteredElem>;
        using Edit = VtArrayEdit<_UnregisteredElem>;
        const Edit appendOne = VtArrayEditBuilder<_UnregisteredElem>()
            .Append({1}).FinalizeAndReset();
        const Array zero { {0} };

        TF_AXIOM(VtValueRef { appendOne }.CanComposeOver());
        TF_AXIOM(!VtValueTypeCanComposeOver(typeid(Edit)));
        TF_AXIOM(!VtValueCanComposeOver(appendOne, zero));

        TfErrorMark m;
        std::optional<VtValue> tried = VtValueTryComposeOver(appendOne, zero);
        TF_AXIOM(!tried);
        TF_AXIOM(_NumErrors(m) == 1);
        m.Clear();

        VtValue composed = VtValueComposeOver(appendOne, VtBackground);
        TF_AXIOM(composed.IsHolding<Edit>());
        TF_AXIOM(composed.UncheckedGet<Edit>() == appendOne);
        TF_AXIOM(VtValueComposeOver(appendOne, appendOne).IsHolding<Edit>());
        TF_AXIOM(m.IsClean());
    }

    // Unrelated weaker types are not diagnosed, and do not use up the one
    // report for the array edit type.  Use a type not yet reported.
    {
        using Edit = VtArrayEdit<_UnrelatedElem>;
        const Edit appendOne = VtArrayEditBuilder<_UnrelatedElem>()
            .Append({1}).FinalizeAndReset();

        TfErrorMark m;
        TF_AXIOM(!VtValueTryComposeOver(appendOne, VtValue { 1 }));
        TF_AXIOM(!VtValueTryComposeOver(
                     appendOne, VtArray<_RegisteredElem> { {0} }));
        TF_AXIOM(VtValueComposeOver(
                     appendOne, VtArray<_RegisteredElem> { {0} })
                 .IsHolding<Edit>());
        TF_AXIOM(m.IsClean());

        TF_AXIOM(!VtValueTryComposeOver(appendOne, VtBackground));
        TF_AXIOM(_NumErrors(m) == 1);
        m.Clear();
    }
}

enum XFormTestSwitch
{
    SwitchOff,
    SwitchOn
};

struct XFormTestToggle {};

PXR_NAMESPACE_OPEN_SCOPE
VT_VALUE_TYPE_CAN_TRANSFORM(XFormTestSwitch);
PXR_NAMESPACE_CLOSE_SCOPE

static void
testVtValueTransform()
{
    VtRegisterTransform(
        +[](XFormTestSwitch const &sw, XFormTestToggle const &) {
            return sw == SwitchOff ? SwitchOn : SwitchOff;
        });
    
    XFormTestSwitch off = SwitchOff;
    XFormTestSwitch on = SwitchOn;
    XFormTestToggle toggle;

    VtValueRef offRef = off;
    VtValueRef onRef = on;

    using SwitchArray = VtArray<XFormTestSwitch>;
    using SwitchArrayEdit = VtArrayEdit<XFormTestSwitch>;

    SwitchArray swa { off, on, off, on };

    SwitchArrayEdit swae = VtArrayEditBuilder<XFormTestSwitch>()
        .Append(off)
        .Append(on)
        .Append(off)
        .Append(on)
        .FinalizeAndReset();

    VtDictionary dict {
        { "off", VtValue { off } },
        { "on", VtValue { on } },
        { "swa", VtValue { swa } },
        { "swae", VtValue { swae } },
        { "untransformed", VtValue { "string" } }
    };

    VtDictionary recursiveDict = dict;
    recursiveDict["subdict"] = dict;

    {
        TF_AXIOM(offRef.CanTransform());
        TF_AXIOM(VtValueCanTransform(offRef, toggle));
        TF_AXIOM(onRef.CanTransform());
        TF_AXIOM(VtValueCanTransform(onRef, toggle));
        
        VtValue offXf = VtValueTryTransform(offRef, toggle);
        TF_AXIOM(!offXf.IsEmpty());
        TF_AXIOM(offXf.IsHolding<XFormTestSwitch>());
        TF_AXIOM(offXf.Get<XFormTestSwitch>() == on);
        
        VtValue onXf = VtValueTryTransform(onRef, toggle);
        TF_AXIOM(!onXf.IsEmpty());
        TF_AXIOM(onXf.IsHolding<XFormTestSwitch>());
        TF_AXIOM(onXf.Get<XFormTestSwitch>() == off);
    }

    // Check that VtArray can transform.
    {
        VtValue xf = VtValueTryTransform(swa, toggle);
        TF_AXIOM(!xf.IsEmpty());
        TF_AXIOM(xf.IsHolding<SwitchArray>());
        TF_AXIOM((xf.Get<SwitchArray>() == SwitchArray { on, off, on, off }));
    }

    // Check that a VtDictionary holding both scalar, array, and arrayEdit
    // elements can transform.
    {
        VtValue oxfd = VtValueTryTransform(dict, toggle);
        TF_AXIOM(oxfd.IsHolding<VtDictionary>());
        VtDictionary xfd = oxfd.Remove<VtDictionary>();

        TF_AXIOM(xfd["off"].Get<XFormTestSwitch>() == on);
        TF_AXIOM(xfd["on"].Get<XFormTestSwitch>() == off);
        TF_AXIOM((xfd["swa"].Get<SwitchArray>() ==
                  SwitchArray { on, off, on, off }));

        SwitchArrayEdit ae = VtArrayEditBuilder<XFormTestSwitch>()
            .Append(on).Append(off).Append(on).Append(off).FinalizeAndReset();
        
        TF_AXIOM(xfd["swae"].Get<SwitchArrayEdit>() == ae);
        TF_AXIOM(xfd["untransformed"].Get<std::string>() == "string");
    }

    // Check that a VtDictionary holding both scalar, array, and arrayEdit
    // elements can transform recursively.
    {
        VtValue oxfd = VtValueTryTransform(recursiveDict, toggle);
        TF_AXIOM(oxfd.IsHolding<VtDictionary>());
        VtDictionary xfd = oxfd.Remove<VtDictionary>();

        auto check = [&](VtDictionary d) {
            TF_AXIOM(xfd["off"].Get<XFormTestSwitch>() == on);
            TF_AXIOM(xfd["on"].Get<XFormTestSwitch>() == off);
            TF_AXIOM((xfd["swa"].Get<SwitchArray>() ==
                      SwitchArray { on, off, on, off }));

            SwitchArrayEdit ae = VtArrayEditBuilder<XFormTestSwitch>()
                .Append(on).Append(off).Append(on).Append(off)
                .FinalizeAndReset();

            TF_AXIOM(xfd["swae"].Get<SwitchArrayEdit>() == ae);
            TF_AXIOM(xfd["untransformed"].Get<std::string>() == "string");
        };

        check(xfd);
        check(xfd["subdict"].Get<VtDictionary>());
    }
}

PXR_NAMESPACE_OPEN_SCOPE
struct Vt_ValueTestAccess
{
public:
    static const void *GetHeldObjectPtrForDebugger(const VtValue &value) {
        return value._GetHeldObjectPtrForDebugger();
    }

    template <class T>
    static const T *GetHeldObjectPtrForDebugger(const VtValue &value) {
        TF_AXIOM(value.IsHolding<T>());
        return static_cast<const T *>(
            value._GetHeldObjectPtrForDebugger());
    }
};
PXR_NAMESPACE_CLOSE_SCOPE

static void
testGetHeldObjectPtrForDebugger()
{
    {
        const VtValue v;
        const void *const heldPtr =
            Vt_ValueTestAccess::GetHeldObjectPtrForDebugger(v);
        TF_AXIOM(heldPtr == nullptr);
    }
    {
        const VtValue v(42);
        const int *const heldPtr =
            Vt_ValueTestAccess::GetHeldObjectPtrForDebugger<int>(v);
        TF_AXIOM(*heldPtr == 42);
    }
    {
        const std::string s = "This is a string";
        const VtValue v(s);
        const std::string *const heldPtr =
            Vt_ValueTestAccess::GetHeldObjectPtrForDebugger<std::string>(v);
        TF_AXIOM(*heldPtr == s);
    }
    {
        const VtValue v(_TypedProxy<double>(2.0));
        const double *const heldPtr =
            Vt_ValueTestAccess::GetHeldObjectPtrForDebugger<double>(v);
        TF_AXIOM(*heldPtr == 2.0);
    }
    {
        const VtValue v(_ErasedDoubleProxy(4.0));
        const double *const heldPtr =
            Vt_ValueTestAccess::GetHeldObjectPtrForDebugger<double>(v);
        TF_AXIOM(*heldPtr == 4.0);
    }
    {
        VtDictionary dict;
        dict["one"] = 1;
        dict["two"] = 2;
        const VtValue v(dict);
        const VtDictionary *const heldPtr =
            Vt_ValueTestAccess::GetHeldObjectPtrForDebugger<VtDictionary>(v);
        TF_AXIOM(*heldPtr == dict);
    }
    {
        const VtArray<int> arr{1, 2, 3, 4, 5};
        const VtValue v(arr);
        const VtArray<int> *const heldPtr =
            Vt_ValueTestAccess::GetHeldObjectPtrForDebugger<VtArray<int>>(v);
        TF_AXIOM(*heldPtr == arr);
    }
}

int main(int argc, char *argv[])
{
    testArray();

#if !defined(ARCH_SANITIZE_ADDRESS) && !defined(ARCH_OS_WASM_VM)
    testArrayBadAlloc();
#endif

    testDictionary();
    testDictionaryKeyPathAPI();
    testDictionaryOverRecursive();
    testDictionaryIterators();
    testDictionaryInitializerList();
    testDictionaryInsertion();

    testValue();
    testValueHash();
    testArrayHash();
    testTypedVtValueProxy();
    testErasedVtValueProxy();
    testCombinedVtValueProxies();

    testVisitValue();
    testExtVisitValue();
    testExtVisitValueHashDispatch();
    testKnownValueTypeIndex();
    testVtCheapToCopy();
    testVtValueForwarding();
    testVtValueRef();
    testVtValueComposeOver();
    testVtArrayEditComposeOverRegistration();
    testVtValueTransform();

    testGetHeldObjectPtrForDebugger();

    printf("Test SUCCEEDED\n");

    return 0;
}
