//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#ifndef PXR_IMAGING_HD_ST_RANGE_ALIGNMENT_H
#define PXR_IMAGING_HD_ST_RANGE_ALIGNMENT_H

#include "pxr/pxr.h"
#include "pxr/imaging/hd/bufferArray.h"
#include "pxr/imaging/hgi/capabilities.h"

#include <numeric>

PXR_NAMESPACE_OPEN_SCOPE

/// Returns the alignment in bytes required for the offset at which a range of
/// a buffer array with the given usage is bound, or 0 if ranges of the buffer
/// array are never bound on their own.
inline size_t
HdSt_GetRangeBindingOffsetAlignment(
    HdBufferArrayUsageHint usageHint,
    HgiCapabilities const *capabilities)
{
    if (!(usageHint & HdBufferArrayUsageHintBitsAlignRanges)) {
        return 0;
    }
    if (usageHint & HdBufferArrayUsageHintBitsStorage) {
        return capabilities->GetShaderStorageBufferOffsetAlignment();
    }
    if (usageHint & HdBufferArrayUsageHintBitsUniform) {
        return capabilities->GetUniformBufferOffsetAlignment();
    }
    return 0;
}

/// Returns the alignment, in elements, of the start of a range for it to
/// start at a multiple of \p byteAlignment bytes, when elements are
/// \p elementSize bytes: the smallest n such that n * elementSize is a
/// multiple of byteAlignment.
inline size_t
HdSt_GetRangeElementAlignment(size_t byteAlignment, size_t elementSize)
{
    if (byteAlignment <= 1 || elementSize == 0) {
        return 1;
    }
    return byteAlignment / std::gcd(byteAlignment, elementSize);
}

/// Rounds \p index up to a multiple of \p alignment.
inline size_t
HdSt_AlignRangeIndex(size_t index, size_t alignment)
{
    return alignment <= 1 ? index
                          : ((index + alignment - 1) / alignment) * alignment;
}

PXR_NAMESPACE_CLOSE_SCOPE

#endif // PXR_IMAGING_HD_ST_RANGE_ALIGNMENT_H
