//
// Copyright 2024 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/pxr.h"
#include "pxr/base/ts/binary.h"
#include "pxr/base/ts/splineData.h"
#include "pxr/base/ts/valueTypeDispatch.h"
#include "pxr/base/ts/typeHelpers.h"
#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/tf/stl.h"

#include <map>
#include <utility>
#include <limits>
#include <memory>
#include <cstring>

PXR_NAMESPACE_OPEN_SCOPE


// Verify that type sizes are the same on all platforms.
static_assert(sizeof(double) == 8);
static_assert(sizeof(float) == 4);
static_assert(sizeof(GfHalf) == 2);

// Byte-oriented I/O.  This works because we assume every platform is
// little-endian, and the bit patterns of arithmetic types are always the same.
// See arch/assumptions.cpp.  For GfHalf, we control the bit pattern.
//
// The explicit types in calls are technically unnecessary.  They are to help
// document the format.

template <typename T>
static void _WriteBytes(
    std::vector<uint8_t>* const buf,
    const T &value)
{
    const size_t origSize = buf->size();
    buf->resize(origSize + sizeof(T));
    memcpy(buf->data() + origSize, &value, sizeof(T));
}

template <typename T>
static bool _ReadBytes(
    const uint8_t** const readPtr,
    size_t* const remain,
    T* const valueOut)
{
    if (*remain < sizeof(T))
    {
        TF_RUNTIME_ERROR("Unexpected end of data while parsing");
        return false;
    }

    memcpy(valueOut, *readPtr, sizeof(T));

    *readPtr += sizeof(T);
    *remain -= sizeof(T);

    return true;
}

////////////////////////////////////////////////////////////////////////////////
// WRITE TO BINARY DATA

namespace
{
    template <typename T>
    struct _BinaryDataWriter
    {
        void operator()(
            const Ts_SplineData &dataIn,
            const uint8_t dataVersion,
            const bool isHermite,
            std::vector<uint8_t>* const buf)
        {
            const Ts_TypedSplineData<T> &data =
                static_cast<const Ts_TypedSplineData<T>&>(dataIn);

            // Knot count.
            if (data.knots.size() > std::numeric_limits<uint32_t>::max())
            {
                TF_CODING_ERROR("Huge number of spline knots, cannot write");
                return;
            }
            _WriteBytes<uint32_t>(
                buf, static_cast<uint32_t>(data.knots.size()));

            for (const Ts_TypedKnotData<T> knot : data.knots)
            {
                // Flag byte:
                // Bit 0: whether dual-valued.
                // Bits 1-2: next segment interpolation mode.
                // Bit 3: curve type.
                uint8_t flagByte = knot.dualValued;
                flagByte |= static_cast<uint8_t>(knot.nextInterp) << 1;

                // TsKnot no longer has a curveType member, but older USD code
                // may be reading the data we're writing and they may expect
                // curveType to be stored. Store the spline's curveType as the
                // knot's curveType.
                //
                // Note: if we ever have (dataVersion >= 5) then no code reading
                // or writing that data version will ever have knot curve types
                // and we can use these header bits for something else.
                flagByte |= static_cast<uint8_t>(data.curveType) << 3;

                _WriteBytes<uint8_t>(buf, flagByte);

                // Knot time and value.
                _WriteBytes<double>(buf, knot.time);
                _WriteBytes<T>(buf, knot.value);

                // Pre-value, if dual-valued.
                if (knot.dualValued)
                {
                    _WriteBytes<T>(buf, knot.preValue);
                }

                // Tangent widths, if not Hermite.
                if (!isHermite)
                {
                    _WriteBytes<double>(buf, knot.preTanWidth);
                    _WriteBytes<double>(buf, knot.postTanWidth);
                }

                // Tangent slopes.
                _WriteBytes<T>(buf, knot.preTanSlope);
                _WriteBytes<T>(buf, knot.postTanSlope);

                if (dataVersion > 1) {
                    // Tangent algorithms
                    uint8_t algorithmByte =
                        (static_cast<uint8_t>(knot.preTanAlgorithm)
                         | (static_cast<uint8_t>(knot.postTanAlgorithm) << 4));
                    _WriteBytes<uint8_t>(buf, algorithmByte);
                }
            }
        }
    };
}

// static
uint8_t Ts_BinaryDataAccess::GetBinaryFormatVersion(
    const TsSpline& spline)
{
    // Version 1: initial spline implementation
    // Version 2: addition of tangent algorithm AutoEase
    // Version 3: addition of loopBoundaryTime for looped extrapolation
    //            addition of GfTimeCode value type to replace timeValued bit
    // Version 4: addition of GfDuration valued type

    // Check from highest to lowest version so we can stop checking when we
    // match a version requirement.
    TfType valueType = spline.GetValueType();
    if (valueType == Ts_GetType<GfDuration>()) {
        return 4;
    }

    if (valueType == Ts_GetType<GfTimeCode>()) {
        return 3;
    }

    // Check looped extrapolation for specification of loopBoundaryTime.
    const Ts_SplineData &data = *(spline._data.get());
    const TsExtrapolation& preExtrap = data.preExtrapolation;
    const TsExtrapolation& postExtrap = data.postExtrapolation;
    if ((preExtrap.IsLooping() && preExtrap.loopBoundaryTime.has_value()) ||
        (postExtrap.IsLooping() && postExtrap.loopBoundaryTime.has_value()))
    {
        return 3;
    }

    // Scan the knots for a tangent algorithm != None
    const size_t knotCount = data.times.size();
    for (size_t i = 0; i < knotCount; ++i) {
        const Ts_KnotData* knotData = data.GetKnotPtrAtIndex(i);
        if (knotData->preTanAlgorithm != TsTangentAlgorithmNone ||
            knotData->postTanAlgorithm != TsTangentAlgorithmNone)
        {
            return 2;
        }
    }

    return 1;
}

// static
void Ts_BinaryDataAccess::GetBinaryData(
    const TsSpline &spline,
    std::vector<uint8_t>* const buf,
    const std::unordered_map<TsTime, VtDictionary>** const customDataOut)
{
    // If spline is empty, output trivial data: empty blob, empty customData.
    // In practice this won't be hit because our caller will inline empty
     // splines.
    if (!spline._data)
    {
        static const std::unordered_map<TsTime, VtDictionary> emptyCustomData;
        *customDataOut = &emptyCustomData;
        return;
    }

    const Ts_SplineData &data = *(spline._data.get());
    TfType valueType = spline.GetValueType();
    const bool hasLoops = (spline._GetInnerLoopParams() != Ts_LoopParams());
    const bool isHermite = (spline.GetCurveType() == TsCurveTypeHermite);

    // Get the version to use for the spline's encoded data.
    const uint8_t dataVersion = GetBinaryFormatVersion(spline);

    // Buffer size:
    // Header:  ((dataVersion > 2) ? 3 : 2)
    // Extraps: ((dataVersion > 2) ? 4 : 2) * sizeof(double)
    // Loop params: sizeof(LoopParams)
    // Knots: N * sizeof(Ts_TypedKnotData<T>)
    const size_t bufSize =
        ((dataVersion > 2) ? 3 : 2)
        + ((dataVersion > 2) ? 4 : 2) * sizeof(double)
        + sizeof(Ts_LoopParams)
        + data.times.size() * data.GetKnotStructSize();
    buf->reserve(bufSize);

    // Map of value types to descriptors.
    static const std::map<TfType, uint8_t> typeMap = {
        { TfType(),                 0 },    // Can be valid with no knots.
        { Ts_GetType<double>(),     1 },
        { Ts_GetType<float>(),      2 },
        { Ts_GetType<GfHalf>(),     3 },
        { Ts_GetType<GfTimeCode>(), 4 },
        { Ts_GetType<GfDuration>(), 5 },
    };

    const uint8_t typeDescriptor = TfMapLookupByValue(typeMap, valueType, 0);

    // Header byte 1:
    // Bits 0-3: version.  Must exist in all versions.
    // Bits 4-6 (version > 2): value type.
    // Bit 7: curve type.
    //
    // NOTE: dataVersion <= 2 always implicitly writes 0-valued
    //       legacy timeValued to bit 6, because all 1-valued legacy time
    //       valued splines are upgraded to to dataVersion > 2 GfTimeCode
    //       splines.
    uint8_t headerByte = (dataVersion
                          | (typeDescriptor << 4)
                          | (static_cast<uint8_t>(data.curveType) << 7));
    _WriteBytes<uint8_t>(buf, headerByte);

    // Header byte 2:
    // Bits 0-2: pre-extrapolation mode.
    // Bits 3-5: post-extrapolation mode.
    // Bit 6: whether inner loops enabled.
    headerByte = (static_cast<uint8_t>(data.preExtrapolation.mode)
                  | (static_cast<uint8_t>(data.postExtrapolation.mode) << 3)
                  | (hasLoops << 6));
    _WriteBytes<uint8_t>(buf, headerByte);

    // Header byte 3:
    // Bit 0: whether pre-extrapolation is looping and has loopBoundaryTime
    // Bit 1: whether post-extrapolation is looping and has loopBoundaryTime
    if (dataVersion > 2) {
        const bool bit0 = data.preExtrapolation.IsLooping() &&
            data.preExtrapolation.loopBoundaryTime.has_value();
        const bool bit1 = data.postExtrapolation.IsLooping() &&
            data.postExtrapolation.loopBoundaryTime.has_value();
        headerByte = static_cast<uint8_t>(bit0)
                   | static_cast<uint8_t>(bit1) << 1;
        _WriteBytes<uint8_t>(buf, headerByte);

        // For each looping extrapolation with loopBoundaryTime, write
        // loopBoundaryTime. We can write this immediately because
        // the last header byte is written.
        if (bit0) {
            _WriteBytes<double>(buf,
                data.preExtrapolation.loopBoundaryTime.value());
        }
        if (bit1) {
            _WriteBytes<double>(buf,
                data.postExtrapolation.loopBoundaryTime.value());
        }
    }

    // For each sloped extrapolation, write slope.
    if (data.preExtrapolation.mode == TsExtrapSloped)
    {
        _WriteBytes<double>(buf, data.preExtrapolation.slope);
    }
    if (data.postExtrapolation.mode == TsExtrapSloped)
    {
        _WriteBytes<double>(buf, data.postExtrapolation.slope);
    }

    // Write inner loop params, if applicable.
    if (hasLoops)
    {
        const Ts_LoopParams &lp = data.loopParams;
        _WriteBytes<double>(buf, lp.protoStart);
        _WriteBytes<double>(buf, lp.protoEnd);
        _WriteBytes<int32_t>(buf, lp.numPreLoops);
        _WriteBytes<int32_t>(buf, lp.numPostLoops);
        _WriteBytes<double>(buf, lp.valueOffset);
    }

    // Write knot data, if any.  This is value-type-specific.
    if (valueType)
    {
        TsDispatchToStorageValueTypeTemplate<_BinaryDataWriter>(
            valueType, data, dataVersion, isHermite, buf);
    }

    // Provide a diagnostic if we under-reserved.
    TF_VERIFY(buf->size() <= bufSize);

    // Custom data is returned separately.  Our caller knows how to serialize
    // dictionaries, so we don't need to.
    *customDataOut = &(data.customData);
}

////////////////////////////////////////////////////////////////////////////////
// READ FROM BINARY DATA

#define READ(dest)                                   \
    if (!_ReadBytes(readPtr, remain, dest))          \
    {                                                \
        *ok = false;                                 \
        return;                                      \
    }

namespace
{
    template <typename T>
    struct _BinaryDataReaderV1_4
    {
        void operator()(
            uint8_t version,
            Ts_SplineData* const dataIn,
            const bool isHermite,
            const uint8_t** const readPtr,
            size_t* const remain,
            bool* const ok)
        {
            Ts_TypedSplineData<T>* const data =
                static_cast<Ts_TypedSplineData<T>*>(dataIn);

            *ok = true;

            // Knot count.
            uint32_t knotsRemain = 0;
            READ(&knotsRemain);

            while (knotsRemain)
            {
                knotsRemain--;

                Ts_TypedKnotData<T> knot;

                // Flag byte.
                uint8_t flagByte = 0;
                READ(&flagByte);
                knot.dualValued = flagByte & 0x01;
                knot.nextInterp =
                    static_cast<TsInterpMode>((flagByte & 0x06) >> 1);

                // Knot time and value.
                READ(&knot.time);
                READ(&knot.value);

                // Pre-value, if dual-valued.
                if (knot.dualValued)
                {
                    READ(&knot.preValue);
                }

                // Tangent widths, if not Hermite.
                if (!isHermite)
                {
                    READ(&knot.preTanWidth);
                    READ(&knot.postTanWidth);
                }

                // Tangent slopes
                READ(&knot.preTanSlope);
                READ(&knot.postTanSlope);

                if (version > 1) {
                    // Read the tangent algorithms.
                    uint8_t algorithmByte;
                    READ(&algorithmByte);
                    knot.preTanAlgorithm =
                        static_cast<TsTangentAlgorithm>(algorithmByte & 0x0f);
                    knot.postTanAlgorithm =
                        static_cast<TsTangentAlgorithm>(algorithmByte >> 4);
                }

                data->times.push_back(knot.time);
                data->knots.push_back(knot);
            }
        }
    };
}

#undef READ
#define READ(dest)                                   \
    if (!_ReadBytes(&readPtr, &remain, dest))        \
    {                                                \
        return {};                                   \
    }

// static
TsSpline Ts_BinaryDataAccess::_ParseV1_4(
    uint8_t version,
    const std::vector<uint8_t> &buf,
    std::unordered_map<TsTime, VtDictionary> &&customData)
{
    const uint8_t *readPtr = buf.data();
    size_t remain = buf.size();

    // Map of value-type descriptors to value types.
    static const std::map<uint8_t, TfType> typeMap = {
        { 0, Ts_GetType<double>() },    // Value type unspecified.
        { 1, Ts_GetType<double>() },
        { 2, Ts_GetType<float>()  },
        { 3, Ts_GetType<GfHalf>() },
        { 4, Ts_GetType<GfTimeCode>() },
        { 5, Ts_GetType<GfDuration>() },
    };

    // Header byte 1.
    uint8_t headerByte = 0;
    READ(&headerByte);
    const uint8_t typeDescriptor = version > 2 ? (headerByte & 0x70) >> 4
                                               : (headerByte & 0x30) >> 4;
    TfType valueType =
        TfMapLookupByValue(typeMap, typeDescriptor, TfType());
    if (!valueType)
    {
        TF_RUNTIME_ERROR("Bad spline type descriptor");
        return {};
    }

    // If the legacy time valued bit is specified, upgrade the in-memory spline
    // representation to using GfTimeCode directly.
    if (version <= 2) {
        const bool timeValued = headerByte & 0x40;
        if (timeValued) {
            valueType = Ts_GetType<GfTimeCode>();
        }
    }

    // Now that we know value type, create typed SplineData.
    std::unique_ptr<Ts_SplineData> data(Ts_SplineData::Create(valueType));

    // Read flags.
    data->isTyped = (typeDescriptor != 0);
    data->curveType = static_cast<TsCurveType>((headerByte & 0x80) >> 7);
    const bool isHermite = (data->curveType == TsCurveTypeHermite);

    // Header byte 2.
    READ(&headerByte);
    data->preExtrapolation.mode =
        static_cast<TsExtrapMode>(headerByte & 0x07);
    data->postExtrapolation.mode =
        static_cast<TsExtrapMode>((headerByte & 0x38) >> 3);
    const bool hasLegacyLooping = headerByte & 0x40;

    // Header byte 3.
    // For each looping extrapolation with loopBoundaryTime, read
    // loopBoundaryTime.
    if (version > 2) {
        READ(&headerByte);
        if (headerByte & 0x1) {
            double preLoopBoundaryTime;
            READ(&preLoopBoundaryTime);
            data->preExtrapolation.loopBoundaryTime = preLoopBoundaryTime;
        }
        if (headerByte & 0x2) {
            double postLoopBoundaryTime;
            READ(&postLoopBoundaryTime);
            data->postExtrapolation.loopBoundaryTime = postLoopBoundaryTime;
        }
    }

    // For each sloped extrapolation, read slope.
    if (data->preExtrapolation.mode == TsExtrapSloped)
    {
        READ(&(data->preExtrapolation.slope));
    }
    if (data->postExtrapolation.mode == TsExtrapSloped)
    {
        READ(&(data->postExtrapolation.slope));
    }

    // Read inner loop params, if present.
    TsTime repeatStart, repeatEnd;
    unsigned int preCount, postCount;
    double valueOffset;
    if (hasLegacyLooping)
    {
        double tmpPreCount, tmpPostCount;
        READ(&repeatStart);
        READ(&repeatEnd);
        READ(&tmpPreCount);
        READ(&tmpPostCount);
        READ(&valueOffset);

        // Clamp to 0 so negative values don't blow up the unsigned ints.
        tmpPreCount = std::max(0.0, tmpPreCount);
        tmpPostCount = std::max(0.0, tmpPostCount);
        preCount = static_cast<unsigned int>(tmpPreCount);
        postCount = static_cast<unsigned int>(tmpPostCount);
    }

    // Read knot data, if any.  This is value-type-specific.
    if (valueType)
    {
        bool ok = false;
        TsDispatchToStorageValueTypeTemplate<_BinaryDataReaderV1_4>(
            valueType, version, data.get(), isHermite, &readPtr, &remain, &ok);
        if (!ok)
        {
            return {};
        }
    }

    if (hasLegacyLooping) {
        // There were loop parameters in the stored spline. Bake them into the
        // knots if they are valid. Otherwise silently ignore them.  Check for
        // validity before calling TsKnotMap::RepeatInterval to avoid error
        // messages.
        if (std::binary_search(data->times.begin(), data->times.end(),
                               repeatStart) &&
            repeatEnd > repeatStart &&
            (preCount > 0 || postCount > 0))
        {
            // Grab the knots directly from data
            TsKnotMap knots{data.get()};
            if (knots.RepeatInterval(repeatStart, repeatEnd,
                                     preCount, postCount,
                                     valueOffset))
            {
                // See also TsSpline::SetKnots
                data->ClearKnots();
                data->ReserveForKnotCount(knots.size());
                for (const TsKnot&  knot : knots) {
                    data->PushKnot(knot._GetData(), knot.GetCustomData());
                }
            }
        }
    }

    // Provide a diagnostic if we left any data unread.
    TF_VERIFY(remain == 0);

    // Move externally-parsed customData into SplineData.
    data->customData = std::move(customData);

    // Transfer data into a TsSpline.
    TsSpline spline(data.release());
    spline._UpdateAllTangents();
    return spline;
}

#undef READ

// static
TsSpline Ts_BinaryDataAccess::CreateSplineFromBinaryData(
    const std::vector<uint8_t> &buf,
    std::unordered_map<TsTime, VtDictionary> &&customData)
{
    TsSpline spline;

    // Check for trivial data.
    if (buf.empty())
    {
        return spline;
    }

    // Check version and parse.
    const uint8_t version = buf[0] & 0x0F;
    switch (version) {
      case 1:
      case 2:
      case 3:
      case 4:
        spline = _ParseV1_4(version, buf, std::move(customData));
        break;

      default:
        // Bad version, or future version.  For a future version, caller should
        // have detected at a higher level that this data isn't something that
        // this software version is forward-compatible with.
        TF_CODING_ERROR("Unknown spline data version %u", version);
    }

    return spline;
}


PXR_NAMESPACE_CLOSE_SCOPE
