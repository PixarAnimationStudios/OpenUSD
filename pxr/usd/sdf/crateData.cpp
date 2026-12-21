//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/pxr.h"
#include "pxr/usd/sdf/crateData.h"

#include "crateFile.h"

#include "pxr/base/tf/bitUtils.h"
#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/mallocTag.h"
#include "pxr/base/tf/ostreamMethods.h"
#include "pxr/base/tf/pathUtils.h"
#include "pxr/base/tf/scopeDescription.h"
#include "pxr/base/tf/stringUtils.h"
#include "pxr/base/tf/typeInfoMap.h"
#include "pxr/base/tf/pxrTslRobinMap/robin_map.h"
#include "pxr/base/tf/pxrTslRobinMap/robin_set.h"
#include "pxr/base/trace/trace.h"

#include "pxr/base/work/dispatcher.h"
#include "pxr/base/work/loops.h"
#include "pxr/base/work/sort.h"
#include "pxr/base/work/utils.h"
#include "pxr/base/work/withScopedParallelism.h"

#include "pxr/usd/sdf/payload.h"
#include "pxr/usd/sdf/schema.h"

#include <tbb/blocked_range.h>
#include <tbb/concurrent_vector.h>

#include <algorithm>
#include <functional>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

using std::make_pair;
using std::pair;
using std::string;
using std::unordered_map;
using std::vector;

PXR_NAMESPACE_OPEN_SCOPE

using namespace Sdf_CrateFile;

static inline bool
_GetBracketingTimes(const vector<double> &times,
                    const double time, double* tLower, double* tUpper)
{
    if (times.empty()) {
        // No samples.
        return false;
    } else if (time <= times.front()) {
        // Time is at-or-before the first sample.
        *tLower = *tUpper = times.front();
    } else if (time >= times.back()) {
        // Time is at-or-after the last sample.
        *tLower = *tUpper = times.back();
    } else {
        auto i = lower_bound(times.begin(), times.end(), time);
        if (*i == time) {
            // Time is exactly on a sample.
            *tLower = *tUpper = *i;
        } else {
            // Time is in-between samples; return the bracketing times.
            *tUpper = *i;
            --i;
            *tLower = *i;
        }
    }
    return true;
}

class Sdf_CrateDataImpl
{
    friend class Sdf_CrateData;

    struct _SpecData;

public:

    Sdf_CrateDataImpl(bool detached) 
        : _lastSet(_data.end())
        , _crateFile(CrateFile::CreateNew(detached)) {}
    
    ~Sdf_CrateDataImpl() {
        // Close file synchronously.  We don't want a race condition
        // on Windows due to the file being open for an indeterminate
        // amount of time.
        _crateFile.reset();

        // Tear down asynchronously.
        WorkMoveDestroyAsync(_data);
    }

    string const &GetAssetPath() const { return _crateFile->GetAssetPath(); }

    // Rewrite the asset this object is currently backed by, in place.
    //
    // Precondition: \p fileName must name the same asset as GetAssetPath(),
    // unless GetAssetPath() is empty.  This is not a "write my content to that
    // file" operation.  This data object still holds ValueReps pointing into
    // the backing asset and are written back out as-is, and only the structural
    // sections above _toc.GetMinimumSectionStart() are fully rewritten.
    // Everything before that offset is assumed to be present in the output
    // already.  Saving to a different asset therefore would either fail to open
    // (the file does not exist, since a non-empty asset path selects
    // ArResolver::WriteMode::Update) or silently produce a corrupt file whose
    // value offsets index into the wrong bytes.
    //
    // Sdf_CrateData::SaveToNewAsset is the entry point for the other case: it
    // materializes our content into a fresh crate, writes a complete new file,
    // and adopts it.
    bool SaveInPlace(string const &fileName) {
        TfAutoMallocTag tag("Sdf_CrateDataImpl::SaveInPlace");

        // Writing anywhere but our own asset corrupts unread values, as above.
        // A mismatch here is a caller bug; refuse rather than write the file.
        if (!TF_VERIFY(GetAssetPath().empty() || GetAssetPath() == fileName,
                       "Asked to rewrite backing asset @%s@ in place, but the "
                       "destination is @%s@",
                       GetAssetPath().c_str(), fileName.c_str())) {
            return false;
        }

        TF_DESCRIBE_SCOPE("Saving usd binary file @%s@", fileName.c_str());

        // Sort by path for better namespace-grouped data layout.
        vector<SdfPath> sortedPaths;
        sortedPaths.reserve(_data.size());
        for (auto const &p: _data) {
            sortedPaths.push_back(p.first);
        }
        WorkParallelSort(
            &sortedPaths,
            [](SdfPath const &p1, SdfPath const &p2) {
                // Prim paths before property paths, then property paths grouped
                // by property name.
                bool p1IsProperty = p1.IsPropertyPath();
                bool p2IsProperty = p2.IsPropertyPath();
                switch ((int)p1IsProperty + (int)p2IsProperty) {
                case 1:
                    return !p1IsProperty;
                case 2:
                    if (p1.GetName() != p2.GetName()) {
                        return p1.GetName() < p2.GetName();
                    }
                // Intentional fall-through
                default:
                case 0:
                    return p1 < p2;
                }
            });

        // Now pack all the specs.
        if (CrateFile::Packer packer = _crateFile->StartPacking(fileName)) {
            for (auto const &p: sortedPaths) {
                auto iter = _data.find(p);
                packer.PackSpec(
                    p, iter->second.specType, iter->second.fields.Get());
            }
            if (packer.Close()) {
                return _PopulateFromCrateFile();
            }
        }
        
        return false;
    }

    template <class ...Args>
    bool Open(string const& assetPath, Args&&... args) {
        TfAutoMallocTag tag("Sdf_CrateDataImpl::Open");

        TF_DESCRIBE_SCOPE("Opening usd binary asset @%s@", assetPath.c_str());
        
        if (auto newData = 
                CrateFile::Open(assetPath, std::forward<Args>(args)...)) {
            _crateFile = std::move(newData);
            return _PopulateFromCrateFile();
        }
        return false;
    }

    inline bool StreamsData() const {
        return _crateFile && !_crateFile->IsDetached();
    }

    inline bool IsDetached() const {
        return _crateFile && _crateFile->IsDetached();
    }

    // Return either TargetPaths or ConnectionPaths as a VtValue.  If
    // specTypeOut is not null, set it to SdfSpecTypeRelationship if we find
    // TargetPaths, otherwise to SdfSpecTypeAttribute if we find
    // ConnectionPaths, otherwise SdfSpecTypeUnknown.
    inline VtValue
    _GetTargetOrConnectionListOpValue(
        SdfPath const &path, SdfSpecType *specTypeOut = nullptr) const {
        VtValue targetPaths;
        SdfSpecType specType = SdfSpecTypeUnknown;
        if (path.IsPrimPropertyPath()) {
            if (Has(path, SdfFieldKeys->TargetPaths, &targetPaths)) {
                specType = SdfSpecTypeRelationship;
            }
            else if (Has(path, SdfFieldKeys->ConnectionPaths, &targetPaths)) {
                specType = SdfSpecTypeAttribute;
            }
            if (!targetPaths.IsHolding<SdfPathListOp>()) {
                specType = SdfSpecTypeUnknown;
                targetPaths = VtValue();
            }
        }
        if (specTypeOut) {
            *specTypeOut = specType;
        }
        return targetPaths;
    }
    
    inline bool _HasTargetOrConnectionSpec(SdfPath const &path) const {
        // We don't store target specs to save space, since in sdf we don't have
        // any fields that may be set on them.  Their presence is determined by
        // whether or not they appear in their owning relationship's Added or
        // Explicit items.
        using std::find;
        SdfPath parentPath = path.GetParentPath();
        SdfPath targetPath = path.GetTargetPath();
        VtValue listOpVal = _GetTargetOrConnectionListOpValue(parentPath);
        if (!listOpVal.IsEmpty()) {
            SdfPathListOp const &listOp =
                listOpVal.UncheckedGet<SdfPathListOp>();
            if (listOp.IsExplicit()) {
                auto const &items = listOp.GetExplicitItems();
                return find(
                    items.begin(), items.end(), targetPath) != items.end();
            } else {
                auto const &added = listOp.GetAddedItems();
                auto const &prepended = listOp.GetPrependedItems();
                auto const &appended = listOp.GetAppendedItems();
                return find(added.begin(),
                            added.end(), targetPath) != added.end() ||
                    find(prepended.begin(),
                         prepended.end(), targetPath) != prepended.end() ||
                    find(appended.begin(),
                         appended.end(), targetPath) != appended.end();
            }
        }
        return false;
    }

    inline bool HasSpec(const SdfPath &path) const {
        if (ARCH_UNLIKELY(path.IsTargetPath())) {
            return _HasTargetOrConnectionSpec(path);
        }
        return _GetSpecData(path) != nullptr;
    }

    inline void EraseSpec(const SdfPath &path) {
        if (ARCH_UNLIKELY(path.IsTargetPath())) {
            // Do nothing, we do not store target specs.
            return;
        }
        _lastSet = _data.end();
        TF_VERIFY(_data.erase(path), "%s", path.GetText());
    }

    inline void MoveSpec(const SdfPath& oldPath,
                         const SdfPath& newPath) {
        if (ARCH_UNLIKELY(oldPath.IsTargetPath())) {
            // Do nothing, we do not store target specs.
            return;
        }
        auto oldIter = _data.find(oldPath);
        if (!TF_VERIFY(oldIter != _data.end())) {
            return;
        }
        _lastSet = _data.end();
        auto tmpFields(std::move(oldIter->second));
        _data.erase_fast(oldIter);
        auto iresult = _data.emplace(newPath, std::move(tmpFields));
        TF_VERIFY(iresult.second);
    }

    inline SdfSpecType GetSpecType(const SdfPath &path) const {
        if (path == SdfPath::AbsoluteRootPath()) {
            return SdfSpecTypePseudoRoot;
        }
        if (path.IsTargetPath()) {
            if (_HasTargetOrConnectionSpec(path)) {
                SdfPath parentPath = path.GetParentPath();
                SdfSpecType parentSpecType = GetSpecType(parentPath);
                if (parentSpecType == SdfSpecTypeRelationship) {
                    return SdfSpecTypeRelationshipTarget;
                }
                else if (parentSpecType == SdfSpecTypeAttribute) {
                    return SdfSpecTypeConnection;
                }
            }
            return SdfSpecTypeUnknown;
        }
        if (_SpecData const *specData = _GetSpecData(path)) {
            return specData->specType;
        }
        return SdfSpecTypeUnknown;
    }

    inline void
    CreateSpec(const SdfPath &path, SdfSpecType specType) {
        if (!TF_VERIFY(specType != SdfSpecTypeUnknown)) {
            return;
        }
        if (path.IsTargetPath()) {
            // Do nothing, we do not store relationship target specs in sdf.
            return;
        }
        // Need to blow/reset the _lastSet cache here, since inserting
        // into the table will invalidate existing references.
        auto iter = _data.emplace(path, _SpecData()).first;
        iter.value().specType = specType;
        _lastSet = iter;
    }

    inline void _VisitSpecs(SdfAbstractData const &data,
                            SdfAbstractDataSpecVisitor* visitor) const {

        // A helper function for spoofing target & connection spec existence --
        // we don't actually store those specs since we don't support fields on
        // them.
        auto doTargetAndConnectionSpecs =
            [this, &data, visitor](SdfPath const &path, SdfSpecType specType) {
            // Spoof existence of target & connection specs.
            if (specType == SdfSpecTypeAttribute ||
                specType == SdfSpecTypeRelationship) {
                SdfPathListOp listOp;
                SdfPathVector specs;
                VtValue listOpVal = _GetTargetOrConnectionListOpValue(path);
                if (!listOpVal.IsEmpty()) {
                    SdfPathListOp const &listOp =
                        listOpVal.UncheckedGet<SdfPathListOp>();
                    if (listOp.IsExplicit()) {
                        specs = listOp.GetExplicitItems();
                    }
                    else {
                        auto const &added = listOp.GetAddedItems();
                        auto const &prepended = listOp.GetPrependedItems();
                        auto const &appended = listOp.GetAppendedItems();
                        specs.resize(
                            added.size() + prepended.size() + appended.size());
                        using std::copy;
                        copy(appended.begin(), appended.end(),
                             copy(prepended.begin(), prepended.end(),
                                  copy(added.begin(), added.end(),
                                       specs.begin())));
                        std::sort(specs.begin(), specs.end());
                        specs.erase(std::unique(specs.begin(), specs.end()),
                                    specs.end());
                    }
                    for (auto const &p: specs) {
                        SdfPath tp = path.AppendTarget(p);
                        if (!visitor->VisitSpec(data, tp)) {
                            return false;
                        }
                    }
                }
            }
            return true;
        };
        
        for (auto const &p: _data) {
            if (!visitor->VisitSpec(data, p.first) ||
                !doTargetAndConnectionSpecs(p.first, p.second.specType)) {
                return;
            }
        }
    }

    inline bool Has(const SdfPath &path,
                    const TfToken &field,
                    SdfAbstractDataValue* value,
                    SdfSpecType *specType=nullptr) const {
        
        if (VtValue const *fieldValue = _GetFieldValue(path, field, specType)) {
            if (value) {
                VtValue val = _DetachValue(*fieldValue);
                if (field == SdfDataTokens->TimeSamples) {
                    // Special case, convert internal TimeSamples to
                    // SdfTimeSampleMap.
                    val = _MakeTimeSampleMap(val);
                } else if (field == SdfFieldKeys->Payload) {
                    // Special case, the payload field is expected to be a list
                    // op but can be represented in crate files as a single 
                    // SdfPayload to be compatible with older crate versions.
                    val = _ToPayloadListOpValue(val);
                }
                return value->StoreValue(std::move(val));
            }
            return true;
        }
        else if (ARCH_UNLIKELY(
                     field == SdfChildrenKeys->ConnectionChildren ||
                     field == SdfChildrenKeys->RelationshipTargetChildren)) {
            return _HasConnectionOrTargetChildren(path, field, value);
        }
        return false;
    }

    inline bool Has(const SdfPath& path,
                    const TfToken & field,
                    VtValue *value,
                    SdfSpecType *specType=nullptr) const {
        // These are too expensive to do here, but could be uncommented for
        // debugging & tracking down corruption.
        //TF_DESCRIBE_SCOPE(GetAssetPath().c_str());
        //TfScopeDescription desc2(field.GetText());
        if (VtValue const *fieldValue = _GetFieldValue(path, field, specType)) {
            if (value) {
                *value = _DetachValue(*fieldValue);
                if (field == SdfDataTokens->TimeSamples) {
                    // Special case, convert internal TimeSamples to
                    // SdfTimeSampleMap.
                    *value = _MakeTimeSampleMap(*value);
                } else if (field == SdfFieldKeys->Payload) {
                    // Special case, the payload field is expected to be a list
                    // op but can be represented in crate files as a single 
                    // SdfPayload to be compatible with older crate versions.
                    *value = _ToPayloadListOpValue(*value);
                }
            }
            return true;
        }
        else if (ARCH_UNLIKELY(
                     field == SdfChildrenKeys->ConnectionChildren ||
                     field == SdfChildrenKeys->RelationshipTargetChildren)) {
            return _HasConnectionOrTargetChildren(path, field, value);
        }
        return false;
    }

    bool _HasConnectionOrTargetChildren(const SdfPath &path,
                                        const TfToken &field,
                                        SdfAbstractDataValue *value) const {
        VtValue listOpVal = _GetTargetOrConnectionListOpValue(path);
        if (!listOpVal.IsEmpty()) {
            if (value) {
                SdfPathListOp const &plo =
                    listOpVal.UncheckedGet<SdfPathListOp>();
                SdfPathVector paths;
                plo.ApplyOperations(&paths);
                value->StoreValue(paths);
            }
            return true;
        }
        return false;
    }

    bool _HasConnectionOrTargetChildren(const SdfPath &path,
                                        const TfToken &field,
                                        VtValue *value) const {
        VtValue listOpVal = _GetTargetOrConnectionListOpValue(path);
        if (!listOpVal.IsEmpty()) {
            if (value) {
                SdfPathListOp const &plo =
                    listOpVal.UncheckedGet<SdfPathListOp>();
                SdfPathVector paths;
                plo.ApplyOperations(&paths);
                *value = paths;
            }
            return true;
        }
        return false;
    }

    inline VtValue Get(const SdfPath& path,
                       const TfToken & field) const {
        VtValue result;
        Has(path, field, &result);
        return result;
    }

    inline std::type_info const &GetTypeid(const SdfPath& path,
                                           const TfToken& field) const {
        if (VtValue const *fieldValue = _GetFieldValue(path, field)) {
            return fieldValue->IsHolding<ValueRep>() ?
                _crateFile->GetTypeid(fieldValue->UncheckedGet<ValueRep>()) :
                fieldValue->GetTypeid();
        }
        return typeid(void);
    }

    inline vector<TfToken> List(const SdfPath& path) const {
        vector<TfToken> names;
        if (_SpecData const *specData = _GetSpecData(path)) {
            auto const &fields = specData->fields.Get();
            names.resize(fields.size());
            for (size_t j=0, jEnd = fields.size(); j != jEnd; ++j) {
                names[j] = fields[j].first;
            }
            // If 'path' is a property path, we may have to "spoof" the
            // existence of connectionChildren or targetChildren.
            if (path.IsPrimPropertyPath()) {
                SdfSpecType specType = SdfSpecTypeUnknown;
                VtValue listOpVal = 
                    _GetTargetOrConnectionListOpValue(path, &specType);
                if (specType == SdfSpecTypeRelationship) {
                    names.push_back(SdfChildrenKeys->RelationshipTargetChildren);
                }
                else if (specType == SdfSpecTypeAttribute) {
                    names.push_back(SdfChildrenKeys->ConnectionChildren);
                }
            }
        }
        return names;
    }

    inline void Set(const SdfPath& path,
                    const TfToken& fieldName,
                    const VtValue& value) {
        if (ARCH_UNLIKELY(value.IsEmpty())) {
            Erase(path, fieldName);
            return;
        }
        if (path.IsTargetPath()) {
            TF_CODING_ERROR("Cannot set fields on relationship target or "
                            "attribute connection specs: "
                            "<%s>:%s = %s", path.GetText(),
                            fieldName.GetText(), TfStringify(value).c_str());
            return;
        }
        if (_lastSet == _data.end() || _lastSet->first != path) {
            auto i = _data.find(path);
            if (!TF_VERIFY(
                    i != _data.end(),
                    "Tried to set field '%s' on nonexistent spec at <%s>",
                    path.GetText(), fieldName.GetText())) {
                return;
            }
            _lastSet = i;
        }

        if (fieldName == SdfChildrenKeys->ConnectionChildren ||
            fieldName == SdfChildrenKeys->RelationshipTargetChildren) {
            // Silently do nothing -- we synthesize these fields from the list
            // ops.
            return;
        }
        
        VtValue const *valPtr = &value;
        VtValue convertedVal;
        if (fieldName == SdfDataTokens->TimeSamples) {
            convertedVal = _Make_TimeSamples(value);
            valPtr = &convertedVal;
        } else if (fieldName == SdfFieldKeys->Payload) {
            // Special case. Some payload list op values can be represented as
            // a single SdfPayload which is compatible with crate file software
            // version 0.7.0 and earlier. We always attempt to write the payload
            // field as old version compatible if possible in case we need to
            // write the file in a 0.7.0 compatible crate file.
            convertedVal = _FromPayloadListOpValue(value);
            valPtr = &convertedVal;
        }
        
        auto &spec = _lastSet.value();
        spec.DetachIfNotUnique();
        auto &fields = spec.fields.GetMutable();
        for (size_t j=0, jEnd = fields.size(); j != jEnd; ++j) {
            if (fields[j].first == fieldName) {
                // Found existing field entry.
                fields[j].second = *valPtr;
                return;
            }
        }
        
        // No existing field entry.
        fields.emplace_back(fieldName, *valPtr);
    }

    inline void Set(const SdfPath& path,
                    const TfToken& field,
                    const SdfAbstractDataConstValue& value) {
        VtValue val;
        TF_AXIOM(value.GetValue(&val));
        return Set(path, field, val);
    }

    inline void Erase(const SdfPath& path, const TfToken & field) {
        auto i = _data.find(path);
        if (i == _data.end())
            return;

        auto &spec = i.value();
        auto const &fields = spec.fields.Get();
        for (size_t j=0, jEnd = fields.size(); j != jEnd; ++j) {
            if (fields[j].first == field) {
                // Detach if not unique, and remove the j'th element.
                spec.DetachIfNotUnique();
                auto &mutableFields = spec.fields.GetMutable();
                mutableFields.erase(mutableFields.begin()+j);
                return;
            }
        }
    }

    inline std::set<double>
    ListAllTimeSamples() const {
        auto times = _ListAllTimeSamples();
        return std::set<double>(times.begin(), times.end());
    }

    inline std::set<double>
    ListTimeSamplesForPath(const SdfPath& path) const {
        auto const &times = _ListTimeSamplesForPath(path);
        return std::set<double>(times.begin(), times.end());
    }

    inline bool GetBracketingTimeSamples(
        double time, double* tLower, double* tUpper) const {
        return _GetBracketingTimes(_ListAllTimeSamples(), time, tLower, tUpper);
    }

    inline size_t
    GetNumTimeSamplesForPath(const SdfPath& path) const {
        return _ListTimeSamplesForPath(path).size();
    }

    inline bool GetBracketingTimeSamplesForPath(
        const SdfPath& path,
        double time, double* tLower, double* tUpper) const {
        return _GetBracketingTimes(
            _ListTimeSamplesForPath(path), time, tLower, tUpper);
    }

    inline bool QueryTimeSample(const SdfPath& path, double time,
                                VtValue *value) const {
        // This is too expensive to do here, but could be uncommented to help
        // debugging or tracking down file corruption.
        //TF_DESCRIBE_SCOPE(GetAssetPath().c_str());
        if (VtValue const *fieldValue =
            _GetFieldValue(path, SdfDataTokens->TimeSamples)) {
            if (fieldValue->IsHolding<TimeSamples>()) {
                auto const &ts = fieldValue->UncheckedGet<TimeSamples>();
                auto const &times = ts.times.Get();
                auto iter = lower_bound(times.begin(), times.end(), time);
                if (iter == times.end() || *iter != time)
                    return false;
                if (value) {
                    auto index = iter - times.begin();
                    *value = _DetachValue(
                        _crateFile->GetTimeSampleValue(ts, index));
                }
                return true;
            }
        }
        return false;
    }

    inline bool QueryTimeSample(const SdfPath& path, double time,
                                SdfAbstractDataValue* value) const {
        if (!value)
            return QueryTimeSample(path, time, static_cast<VtValue *>(nullptr));
        VtValue vtVal;
        return QueryTimeSample(path, time, &vtVal) && value->StoreValue(vtVal);
    }

    inline const std::type_info &
    QueryTimeSampleTypeid(const SdfPath& path, double time) const {
        if (VtValue const *fieldValue =
            _GetFieldValue(path, SdfDataTokens->TimeSamples)) {
            if (fieldValue->IsHolding<TimeSamples>()) {
                auto const &ts = fieldValue->UncheckedGet<TimeSamples>();
                auto const &times = ts.times.Get();
                auto iter = lower_bound(times.begin(), times.end(), time);
                if (iter == times.end() || *iter != time) {
                    return typeid(void);
                }
                auto index = iter - times.begin();
                VtValue val = _crateFile->GetTimeSampleValue(ts, index);
                if (val.IsHolding<ValueRep>()) {
                    return _crateFile->GetTypeid(val.UncheckedGet<ValueRep>());
                }
                return val.GetTypeid();
            }
        }
        return typeid(void);
    }

    inline void
    SetTimeSample(const SdfPath& path, double time,
                  const VtValue & value) {
        if (value.IsEmpty()) {
            EraseTimeSample(path, time);
            return;
        }

        TimeSamples newSamples;
        
        VtValue *fieldValue =
            _GetMutableFieldValue(path, SdfDataTokens->TimeSamples);
        
        if (fieldValue && fieldValue->IsHolding<TimeSamples>()) {
            fieldValue->UncheckedSwap(newSamples);
        }
        
        // Insert or overwrite time into newTimes.
        auto iter = lower_bound(newSamples.times.Get().begin(),
                                newSamples.times.Get().end(), time);
        if (iter == newSamples.times.Get().end() || *iter != time) {
            auto index = iter - newSamples.times.Get().begin();
            // Make the samples mutable, which may invalidate 'iter'.
            _crateFile->MakeTimeSampleTimesAndValuesMutable(newSamples);
            newSamples.times.GetMutable().
                insert(newSamples.times.GetMutable().begin() + index, time);
            newSamples.values.insert(newSamples.values.begin() + index, value);
        } else {
            // Make the values mutable, then modify.
            _crateFile->MakeTimeSampleValuesMutable(newSamples);
            newSamples.values[iter-newSamples.times.Get().begin()] = value;
        }
        
        if (fieldValue) {
            fieldValue->UncheckedSwap(newSamples);
        } else {
            Set(path, SdfDataTokens->TimeSamples, VtValue::Take(newSamples));
        }
    }
    
    inline void EraseTimeSample(const SdfPath& path, double time) {
        TimeSamples newSamples;
        
        VtValue *fieldValue =
            _GetMutableFieldValue(path, SdfDataTokens->TimeSamples);
        
        if (fieldValue && fieldValue->IsHolding<TimeSamples>()) {
            fieldValue->UncheckedSwap(newSamples);
        } else {
            return;
        }
        
        // Insert or overwrite time into newTimes.
        auto iter = lower_bound(newSamples.times.Get().begin(),
                                newSamples.times.Get().end(), time);
        if (iter == newSamples.times.Get().end() || *iter != time)
            return;

        // If we're removing the last sample, remove the entire field to be
        // consistent with SdfData's implementation.
        if (newSamples.times.Get().size() == 1) {
            Erase(path, SdfDataTokens->TimeSamples);
        } else {
            // Otherwise remove just the one sample.
            auto index = iter-newSamples.times.Get().begin();
            // Make the samples mutable, which may invalidate 'iter'.
            _crateFile->MakeTimeSampleTimesAndValuesMutable(newSamples);
            newSamples.times.GetMutable().erase(
                newSamples.times.GetMutable().begin() + index);
            newSamples.values.erase(newSamples.values.begin() + index);
            
            fieldValue->UncheckedSwap(newSamples);
        }
    }

    ////////////////////////////////////////////////////////////////////////
private:
    using TokenSet = pxr_tsl::robin_set<TfToken, TfToken::HashFunctor>;

    bool _PopulateFromCrateFile() {

        // Ensure we start from a clean slate.
        _ClearSpecData();

        TfErrorMark m;

        WorkDispatcher dispatcher;

        // Pull all the data out of the crate file structure that we'll
        // consume.
        vector<CrateFile::Spec> specs;
        vector<CrateFile::Field> fields;
        vector<Sdf_CrateFile::FieldIndex> fieldSets;
        _crateFile->RemoveStructuralData(specs, fields, fieldSets);
                
        // Remove any target specs, we do not store target specs in Sdf, but old
        // files could contain them.  We stopped writing target specs in version
        // 0.1.0, so skip this step if the version is newer or equal to that.
        if (_crateFile->GetFileVersion() < CrateFile::Version(0, 1, 0)) {
            specs.erase(
                remove_if(
                    specs.begin(), specs.end(),
                    [this](CrateFile::Spec const &spec) {
                        return _crateFile->GetPath(
                            spec.pathIndex).IsTargetPath();
                    }),
                specs.end());
        }

        CrateFile const * const crateFile = _crateFile.get();

        // Reserving the space in the _data table is pretty expensive, so start
        // that upfront as a task and overlap it with building up all the live
        // field sets.
        dispatcher.Run([this, &specs, crateFile]() {
            TfAutoMallocTag tag("Sdf", "Sdf_CrateDataImpl::Open",
                                "Sdf_CrateDataImpl main hash table");
            // over-reserve by 25% to help ensure no rehashes.
            _data.reserve(specs.size() + (specs.size() >> 2));
            
            // Do all the insertions first, since inserting can invalidate
            // references.
            for (size_t i = 0; i != specs.size(); ++i) {
                _data.emplace(crateFile->GetPath(specs[i].pathIndex),
                              Sdf_EmptySharedTag);
            }
        });

        // XXX robin_map ?
        typedef Sdf_Shared<_FieldValuePairVector> SharedFieldValuePairVector;
        unordered_map<
            FieldSetIndex, SharedFieldValuePairVector, _Hasher> liveFieldSets;

        for (auto fsBegin = fieldSets.begin(),
                 fsEnd = find(fsBegin, fieldSets.end(), FieldIndex());
             fsBegin != fieldSets.end();
             fsBegin = fsEnd + 1,
                 fsEnd = find(fsBegin, fieldSets.end(), FieldIndex())) {
                    
            // Add this range to liveFieldSets.
            TfAutoMallocTag tag("field data");
            auto &fieldValuePairs =
                liveFieldSets[FieldSetIndex(fsBegin-fieldSets.begin())];
                    
            dispatcher.Run(
                [this, fsBegin, fsEnd, &fields, &fieldValuePairs]()  {
                    try{
                        auto &pairs = fieldValuePairs.GetMutable();
                        pairs.resize(fsEnd-fsBegin);
                        for (size_t i = 0; i < size_t(std::distance(fsBegin,fsEnd)); ++i) {
                            auto const &field = fields[fsBegin[i].value];
                            pairs[i].first = 
                                _crateFile->GetToken(field.tokenIndex);
                            pairs[i].second = _UnpackForField(field.valueRep);
                        } 
                    } catch (const std::exception &e){
                        TF_RUNTIME_ERROR("Encountered exception: %s %s", 
                            e.what(), _crateFile->GetAssetPath().c_str());

                    } catch (...) {
                        TF_RUNTIME_ERROR("Encountered unknown exception");
                    }
                });
        }
                
        dispatcher.Wait();

        if (!m.IsClean()) {
            return false;
        }

        // Create all the specData entries and store pointers to them.
        auto createSpecData =
            [this, crateFile, &liveFieldSets, &specs](
                tbb::blocked_range<size_t> const &r,
                auto&& validateChildrenFn) {

                for (size_t i = r.begin(),
                         end = r.end(); i != end; ++i) {
                    
                    CrateFile::Spec const &spec = specs[i];
                    _SpecData &specData = _data.find(
                        crateFile->GetPath(spec.pathIndex)).value();
                    
                    specData.specType = spec.specType;
                    specData.fields =
                        liveFieldSets.find(spec.fieldSetIndex)->second;
                    
                    std::forward<decltype(validateChildrenFn)>
                        (validateChildrenFn)(spec, specData);
                }
            };

#ifndef PXR_PREFER_SAFETY_OVER_SPEED
        WorkParallelForTBBRange(
            tbb::blocked_range<size_t>(0, specs.size()),
            [&createSpecData](tbb::blocked_range<size_t> const& r) {
                createSpecData(r, [](auto&&...) {});
            });
#else
        // In safety-over-speed mode we perform additional validation
        // on specs in worker threads. We need to collect runtime errors
        // emitted in those threads and transport them back to the
        // original thread.
        tbb::concurrent_vector<TfErrorTransport> errorTransports;

        WorkParallelForTBBRange(
            tbb::blocked_range<size_t>(0, specs.size()),
            [this, &createSpecData, &errorTransports](
                tbb::blocked_range<size_t> const& r) {

                // Reuse a TokenSet for duplicate checking in
                // _ValidateSpecChildren to avoid allocating memory
                // repeatedly.
                TokenSet dupeTokenSet;
                TfErrorMark m;

                createSpecData(
                    r, 
                    [this, &dupeTokenSet](auto&&... args) {
                        _ValidateSpecChildren(
                            std::forward<decltype(args)>(args)..., 
                            &dupeTokenSet);
                    });

                if (!m.IsClean()) {
                    TfErrorTransport transport = m.Transport();
                    errorTransports.grow_by(1)->swap(transport);
                }
            });

        for (TfErrorTransport& transport : errorTransports) {
            transport.Post();
        }

        if (!m.IsClean()) {
            return false;
        }
#endif

        _lastSet = _data.end();

        return true;
    }

    inline VtValue _UnpackForField(ValueRep rep) const {
        VtValue ret;
        if (rep.IsInlined() ||
            rep.GetType() == TypeEnum::TimeSamples ||
            rep.GetType() == TypeEnum::TokenVector) {
            ret = _crateFile->UnpackValue(rep);
        } else {
            ret = rep;
        }
        return ret;
    }

    inline bool _HasValidChildren(const SdfPath &path, 
                                  const VtValue &val,
                                  TokenSet* dupeTokenSet) const {
        if (!val.IsHolding<TfTokenVector>()) {
            return false;
        }

        enum class ErrorType { Invalid, Duplicate };
        ErrorType errorType;
        dupeTokenSet->clear();

        const TfTokenVector& children = val.UncheckedGet<TfTokenVector>();
        auto invalidChild = std::find_if(children.begin(), children.end(),
            [&](const TfToken& childName) {
                // Check that the child has a valid identifier and that the
                // child path exists in the data.
                if (!SdfPath::IsValidIdentifier(childName) ||
                    _data.find(path.AppendChild(childName)) == _data.end()) {
                    errorType = ErrorType::Invalid;
                    return true;
                }

                // Check that the child does not duplicate another child.
                if (!dupeTokenSet->insert(childName).second) {
                    errorType = ErrorType::Duplicate;
                    return true;
                }

                return false;
            });
        if (ARCH_UNLIKELY(invalidChild != children.end())) {
            TF_RUNTIME_ERROR(
                "%s child identifier '%s' found on parent '%s'",
                (errorType == ErrorType::Duplicate ? 
                    "Duplicate" : "Invalid"),
                invalidChild->GetText(), path.GetAsString().c_str());
            return false;
        }

        return true;
    }

    inline bool _ValidateSpecChildren(const CrateFile::Spec& spec, 
                                      const _SpecData &specData,
                                      TokenSet* dupeTokenSet) const {
        if (specData.specType == SdfSpecTypePrim ||
            specData.specType == SdfSpecTypePseudoRoot) {
            // Check for invalid children in primChildren field
            _FieldValuePairVector const &fields = specData.fields.Get();
            auto field = std::find_if(fields.begin(), fields.end(),
                [](_FieldValuePair const &fieldValue) {
                    return fieldValue.first == SdfChildrenKeys->PrimChildren;
                });
            if (field != fields.end()) {
                SdfPath const &path = _crateFile->GetPath(spec.pathIndex);
                VtValue const &value = field->second;
                if (!_HasValidChildren(path, value, dupeTokenSet)) {
                    TF_RUNTIME_ERROR(
                        "Invalid children found in primChildren field for path "
                        "'%s'", path.GetAsString().c_str());
                    return false;
                }
            }
        }

        return true;
    }

    inline std::vector<double> const &
    _ListTimeSamplesForPath(const SdfPath &path) const {
        TF_DESCRIBE_SCOPE(GetAssetPath().c_str());
        if (const VtValue* fieldValue =
            _GetFieldValue(path, SdfDataTokens->TimeSamples)) {
            if (fieldValue->IsHolding<TimeSamples>()) {
                return fieldValue->UncheckedGet<TimeSamples>().times.Get();
            }
        }
        static std::vector<double> empty;
        return empty;
    }

    inline vector<double> _ListAllTimeSamples() const {
        vector<double> allTimes, tmp; 
        for (auto const &p: _data) {
            tmp.swap(allTimes);
            allTimes.clear();
            auto const &times = _ListTimeSamplesForPath(p.first);
            set_union(tmp.begin(), tmp.end(), times.begin(), times.end(),
                      back_inserter(allTimes));
        }
        return allTimes;
    }

    inline VtValue _MakeTimeSampleMap(VtValue const &val) const {
        if (val.IsHolding<TimeSamples>()) {
            SdfTimeSampleMap result;
            auto const &ts = val.UncheckedGet<TimeSamples>();
            for (size_t i = 0; i != ts.times.Get().size(); ++i) {
                result.emplace(
                    ts.times.Get()[i],
                    _DetachValue(_crateFile->GetTimeSampleValue(ts, i)));
            }
            return VtValue::Take(result);
        }
        return val;
    }

    inline VtValue _Make_TimeSamples(VtValue const &val) const {
        if (val.IsHolding<SdfTimeSampleMap>()) {
            TimeSamples result;
            auto const &tsm = val.UncheckedGet<SdfTimeSampleMap>();
            result.times.GetMutable().reserve(tsm.size());
            result.values.reserve(tsm.size());
            for (auto const &p: tsm) {
                result.times.GetMutable().push_back(p.first);
                result.values.push_back(p.second);
            }
            return VtValue::Take(result);
        }
        return val;
    }

    // Converts the value to a SdfPayloadListOp value if possible.
    inline VtValue _ToPayloadListOpValue(VtValue const &val) const {
        // Can convert if the value holds an SdfPayload. 
        if (val.IsHolding<SdfPayload>()) {
            const SdfPayload &payload = val.UncheckedGet<SdfPayload>();
            SdfPayloadListOp result;
            // Support for payload list ops and internal payloads were added 
            // at the same time. So semantically, a single SdfPayload with an
            // empty asset path was equivalent to setting the payload to be
            // explicitly none. We maintain this semantic meaning so that we
            // can continue to read older versions of crate files correctly.
            if (payload.GetAssetPath().empty()) {
                // Explicitly empty payload list
                result.ClearAndMakeExplicit();
            } else {
                // Explicit payload list containing the single payload.
                result.SetExplicitItems(SdfPayloadVector(1, payload));
            }
            return VtValue::Take(result);
        }    
        // Value is returned as is if it's already a payload list op or if it's
        // any other type.
        return val;
    }

    // Converts the value from a SdfPayloadListOp value to an SdfPayload only
    // if it can be semantically represented as a single SdfPayload
    inline VtValue _FromPayloadListOpValue(VtValue const &val) const {
        if (val.IsHolding<SdfPayloadListOp>()) {
            const SdfPayloadListOp &listOp = val.UncheckedGet<SdfPayloadListOp>();
            // The list must be explicit to be represented as a single 
            // SdfPayload.
            if (listOp.IsExplicit()) {
                if (listOp.GetExplicitItems().size() == 0) {
                    // If the list is explicitly empty, it is equivalent to a
                    // default SdfPayload.
                    return VtValue(SdfPayload());
                } else if (listOp.GetExplicitItems().size() == 1) {
                    // Otherwise an explicit list of one payload may be 
                    // convertible. Even if we have a single explicit payload, 
                    // we must check whether it is internal as an SdfPayload 
                    // with no asset path was used to represent "payload = none"
                    // in older versions and we need keep those semantics.
                    const SdfPayload &payload = listOp.GetExplicitItems().front();
                    if (!payload.GetAssetPath().empty()) {
                        return VtValue(payload);
                    }
                }
            }
        }
        // Fall through to the original value if no SdfPayload conversion is
        // possible.
        return val;
    }

    inline _SpecData const *
    _GetSpecData(SdfPath const &path) const {
        _SpecData const *specData = nullptr;
        auto i = _data.find(path);
        if (i != _data.end()) {
            specData = &i.value();
        }
        return specData;
    }

    inline VtValue const *
    _GetFieldValue(SdfPath const &path,
                   TfToken const &field,
                   SdfSpecType *specType=nullptr) const {
        if (_SpecData const *specData = _GetSpecData(path)) {
            if (specType) {
                *specType = specData->specType;
            }
            auto const &fields = specData->fields.Get();
            for (size_t j=0, jEnd = fields.size(); j != jEnd; ++j) {
                if (fields[j].first == field) {
                    return &fields[j].second;
                }
            }
        } else if (specType) {
            *specType = SdfSpecTypeUnknown;
        }
        return nullptr;
    }

    inline VtValue *
    _GetMutableFieldValue(const SdfPath& path,
                          const TfToken& field) {
        auto i = _lastSet != _data.end() && _lastSet->first == path ?
            _lastSet : _data.find(path);
        if (i != _data.end()) {
            auto &spec = i.value();
            auto const &fields = spec.fields.Get();
            for (size_t j=0, jEnd = fields.size(); j != jEnd; ++j) {
                if (fields[j].first == field) {
                    spec.DetachIfNotUnique();
                    return &spec.fields.GetMutable()[j].second;
                }
            }
        }
        return nullptr;
    }

    inline VtValue _DetachValue(VtValue const &val) const {
        return val.IsHolding<ValueRep>() ?
            _crateFile->UnpackValue(val.UncheckedGet<ValueRep>()) : val;
    }

    inline void _ClearSpecData() {
        TfReset(_data);
        _lastSet = _data.end();
    }

    // In-memory storage for a single "spec" -- prim, property, etc.
    typedef std::pair<TfToken, VtValue> _FieldValuePair;
    typedef std::vector<_FieldValuePair> _FieldValuePairVector;

    struct _SpecData {
        _SpecData() = default;
        explicit _SpecData(Sdf_EmptySharedTagType) noexcept
            : fields(Sdf_EmptySharedTag) {}
        inline void DetachIfNotUnique() { fields.MakeUnique(); }

        friend inline void swap(_SpecData &l, _SpecData &r) {
            std::swap(l.specType, r.specType);
            l.fields.swap(r.fields);
        }
        
        Sdf_Shared<_FieldValuePairVector> fields;
        SdfSpecType specType = SdfSpecTypeUnknown;
    };

    using _HashMap = pxr_tsl::robin_map<
        SdfPath, _SpecData, SdfPath::Hash, std::equal_to<SdfPath>,
        std::allocator<std::pair<SdfPath, _SpecData>>,
        /*StoreHash=*/false>;

    // In-memory data for specs.
    _HashMap _data;
    _HashMap::iterator _lastSet; // cached last authored spec.

    // Underlying file.
    std::unique_ptr<CrateFile> _crateFile;
};



////////////////////////////////////////////////////////////////////////
// Sdf_CrateData

Sdf_CrateData::Sdf_CrateData(bool detached) 
    : _impl(new Sdf_CrateDataImpl(detached))
{
}

Sdf_CrateData::~Sdf_CrateData()
{
}

/* static */
TfToken const &
Sdf_CrateData::GetSoftwareVersionToken()
{
    return CrateFile::GetSoftwareVersionToken();
}

/* static */
bool
Sdf_CrateData::CanRead(string const &assetPath)
{
    return CrateFile::CanRead(assetPath);
}

/* static */
bool
Sdf_CrateData::CanRead(string const &assetPath,
                       std::shared_ptr<ArAsset> const &asset)
{
    return CrateFile::CanRead(assetPath, asset);
}

string const &
Sdf_CrateData::GetAssetPath() const
{
    // Truthful by construction: the only writes to CrateFile::_assetPath are in
    // CrateFile::Open and Packer::Close, which set it to the asset just read or
    // just written.  CopyFrom resolves to SdfAbstractData::CopyFrom, a VisitSpecs
    // copy that never touches _crateFile.
    return _impl->GetAssetPath();
}

bool
Sdf_CrateData::SaveToBackingAsset(string const &fileName)
{
    if (fileName.empty()) {
        TF_CODING_ERROR("Tried to save to empty fileName");
        return false;
    }

    // SaveInPlace checks its own precondition that fileName names the asset we
    // are backed by.  SaveToNewAsset is the entry point for the other case.
    return _impl->SaveInPlace(fileName);
}

bool
Sdf_CrateData::SaveToNewAsset(string const &fileName)
{
    if (fileName.empty()) {
        TF_CODING_ERROR("Tried to save to empty fileName");
        return false;
    }

    // With no backing asset, writing directly produces a complete file.  This
    // is the common create-then-save case; materializing a copy first would
    // only add a full CopyFrom of content nothing depends on.
    string const &assetPath = _impl->GetAssetPath();
    if (assetPath.empty()) {
        return _impl->SaveInPlace(fileName);
    }

    // Copy our content into a fresh crate and write a complete new file, as
    // Export() does, then adopt it as our backing store.  Unlike Export() we
    // preserve our detachedness so StreamsData() / IsDetached() are stable
    // across the save.
    //
    // Reading our own values can fail, so guard with an error mark and leave
    // this object untouched and still backed by its old asset if anything goes
    // wrong.  Our old backing store stays alive until the new file has been
    // written: the old _impl, its CrateFile / mmap / ArAsset are released by
    // the assignment below, which only happens on success.
    TfErrorMark m;
    Sdf_CrateData tmp(/* detached = */ _impl->IsDetached());
    tmp.CopyFrom(SdfAbstractDataConstPtr(this));
    if (!m.IsClean() || !tmp._impl->SaveInPlace(fileName)) {
        // We failed to materialize our content or failed to save.
        return false;
    }

    // tmp's SaveInPlace ends in _PopulateFromCrateFile(), so tmp is properly
    // backed by the new file.  Swapping only _impl leaves this Sdf_CrateData
    // object -- and so SdfLayer's _data refptr -- valid, and requires no
    // layer-level change notification: the content is identical, only the
    // backing store moved.
    _impl = std::move(tmp._impl);
    return true;
}

bool
Sdf_CrateData::Export(string const &fileName)
{
    if (fileName.empty()) {
        TF_CODING_ERROR("Tried to save to empty fileName");
        return false;
    }

    // To Export, we copy to a temporary data and save that, since we need this
    // CrateData object to stay associated with its existing backing store.
    //
    // Sdf_CrateData currently reloads the underlying asset to reinitialize its
    // internal members after a save. We use a non-detached Sdf_CrateData here
    // to avoid any expense associated with detaching from the asset.
    Sdf_CrateData tmp(/* detached = */ false);
    tmp.CopyFrom(SdfAbstractDataConstPtr(this));
    return tmp.SaveToNewAsset(fileName);
}

bool
Sdf_CrateData::Open(const std::string &assetPath,
                    bool detached)
{
    return _impl->Open(assetPath, detached);
}

bool
Sdf_CrateData::Open(const std::string &assetPath,
                    const std::shared_ptr<ArAsset> &asset,
                    bool detached)
{
    return _impl->Open(assetPath, asset, detached);
}

// ------------------------------------------------------------------------- //
// Abstract Data Implementation.
//

bool
Sdf_CrateData::StreamsData() const
{
    return _impl->StreamsData();
}

bool
Sdf_CrateData::HasSpec(const SdfPath &path) const
{
    return _impl->HasSpec(path);
}

void
Sdf_CrateData::EraseSpec(const SdfPath &path)
{
    _impl->EraseSpec(path);
}

void
Sdf_CrateData::MoveSpec(const SdfPath& oldPath,
                        const SdfPath& newPath)
{
    return _impl->MoveSpec(oldPath, newPath);
}

SdfSpecType
Sdf_CrateData::GetSpecType(const SdfPath &path) const
{
    return _impl->GetSpecType(path);
}

void
Sdf_CrateData::CreateSpec(const SdfPath &path, SdfSpecType specType)
{
    _impl->CreateSpec(path, specType);
}

void
Sdf_CrateData::_VisitSpecs(SdfAbstractDataSpecVisitor* visitor) const
{
    _impl->_VisitSpecs(*this, visitor);
}

bool
Sdf_CrateData::Has(const SdfPath& path,
                   const TfToken & field,
                   SdfAbstractDataValue* value) const
{
    return _impl->Has(path, field, value);
}

bool
Sdf_CrateData::Has(const SdfPath& path,
                   const TfToken & field,
                   VtValue *value) const
{
    return _impl->Has(path, field, value);
}

bool
Sdf_CrateData
::HasSpecAndField(const SdfPath &path, const TfToken &field,
                  SdfAbstractDataValue *value, SdfSpecType *specType) const
{
    return _impl->Has(path, field, value, specType);
}

bool
Sdf_CrateData
::HasSpecAndField(const SdfPath &path, const TfToken &field,
                  VtValue *value, SdfSpecType *specType) const
{
    return _impl->Has(path, field, value, specType);
}

VtValue
Sdf_CrateData::Get(const SdfPath& path, const TfToken & field) const
{
    return _impl->Get(path, field);
}

std::type_info const &
Sdf_CrateData::GetTypeid(const SdfPath& path, const TfToken& field) const
{
    return _impl->GetTypeid(path, field);
}

std::vector<TfToken>
Sdf_CrateData::List(const SdfPath& path) const
{
    return _impl->List(path);
}

void
Sdf_CrateData::Set(const SdfPath& path, const TfToken& fieldName,
                   const VtValue& value)
{
    return _impl->Set(path, fieldName, value);
}

void
Sdf_CrateData::Set(const SdfPath& path, const TfToken& field,
                   const SdfAbstractDataConstValue& value)
{
    return _impl->Set(path, field, value);
}

void
Sdf_CrateData::Erase(const SdfPath& path, const TfToken & field)
{
    return _impl->Erase(path, field);
}

// ------------------------------------------------------------------------- //
// Time Sample API.
//
std::set<double>
Sdf_CrateData::ListAllTimeSamples() const
{
    return _impl->ListAllTimeSamples();
}

std::set<double>
Sdf_CrateData::ListTimeSamplesForPath(const SdfPath& path) const
{
    return _impl->ListTimeSamplesForPath(path);
}

bool
Sdf_CrateData::GetBracketingTimeSamples(
    double time, double* tLower, double* tUpper) const
{
    return _impl->GetBracketingTimeSamples(time, tLower, tUpper);
}

size_t
Sdf_CrateData::GetNumTimeSamplesForPath(const SdfPath& path) const
{
    return _impl->GetNumTimeSamplesForPath(path);
}

bool
Sdf_CrateData::GetBracketingTimeSamplesForPath(
    const SdfPath& path,
    double time, double* tLower, double* tUpper) const
{
    return _impl->GetBracketingTimeSamplesForPath(path, time, tLower, tUpper);
}

bool
Sdf_CrateData::GetPreviousTimeSampleForPath(
    const SdfPath& path, double time, double* tPrevious) const
{
    vector<double> const &times = _impl->_ListTimeSamplesForPath(path);
    if (times.empty() || time <= times.front()) {
        // no samples, or 
        // can't get previous sample for time before first sample.
        return false;
    } else if (time > times.back()) {
        // last sample is the previous time sample, as time is greater than
        // the last sample time.
        *tPrevious = times.back();
    } else {
        auto i = lower_bound(times.begin(), times.end(), time);
        // We need to back up one sample to get the previous sample from
        // the lower_bound. If the lower_bound is the first sample, we would
        // have returned false above.
        TF_VERIFY(i != times.begin());
        *tPrevious = i[-1];
    }
    return true;
}

bool
Sdf_CrateData::QueryTimeSample(const SdfPath& path,
                               double time, VtValue *value) const
{
    return _impl->QueryTimeSample(path, time, value);
}

bool
Sdf_CrateData::QueryTimeSample(const SdfPath& path,
                               double time, SdfAbstractDataValue* value) const
{
    return _impl->QueryTimeSample(path, time, value);
}

const std::type_info &
Sdf_CrateData::QueryTimeSampleTypeid(const SdfPath &path, double time) const
{
    return _impl->QueryTimeSampleTypeid(path, time);
}

void
Sdf_CrateData::SetTimeSample(const SdfPath& path,
                             double time, const VtValue &value)
{
    return _impl->SetTimeSample(path, time, value);
}

void
Sdf_CrateData::EraseTimeSample(const SdfPath& path, double time)
{
    return _impl->EraseTimeSample(path, time);
}

PXR_NAMESPACE_CLOSE_SCOPE

