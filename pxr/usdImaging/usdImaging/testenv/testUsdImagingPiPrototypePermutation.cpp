//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

// Tests the per-instance prototype permutation of
// UsdImagingPiPrototypePropagatingSceneIndex (non-deferred skinning). The
// override schema is passed as instancerDataSourceNames, so no scene index
// plugin is needed.
//
// HD_ENABLE_DEFERRED_SKINNING is read once per process, so this test is
// registered twice: without it (the permute path) and with it set to 1 (no
// permutation).

#include "pxr/usdImaging/usdImaging/piPrototypePropagatingSceneIndex.h"
#include "pxr/usdImaging/usdImaging/usdPrimInfoSchema.h"

#include "pxr/imaging/hd/instancedBySchema.h"
#include "pxr/imaging/hd/instancerTopologySchema.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/retainedSceneIndex.h"
#include "pxr/imaging/hd/skinningSettings.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/base/tf/errorMark.h"
#include "pxr/base/tf/stringUtils.h"

#include <iostream>
#include <set>
#include <vector>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

using _Indices = std::vector<VtIntArray>;
using _PathArray = VtArray<SdfPath>;

const TfToken _overridesToken("testOverrides");
const TfToken _fooToken("foo");
const TfToken _srcToken("src");
const TfTokenVector _overrideNames = { _overridesToken };

const SdfPath _instancer("/Instancer");
const SdfPath _protos("/Instancer/Protos");
const SdfPath _protoA("/Instancer/Protos/A");
const SdfPath _protoB("/Instancer/Protos/B");

// Tracks the prims of the scene index and the removed entries.
class _Listener : public HdSceneIndexObserver
{
public:
    void PrimsAdded(
        const HdSceneIndexBase &, const AddedPrimEntries &entries) override
    {
        for (const AddedPrimEntry &entry : entries) {
            prims.insert(entry.primPath);
        }
    }

    void PrimsRemoved(
        const HdSceneIndexBase &, const RemovedPrimEntries &entries) override
    {
        for (const RemovedPrimEntry &entry : entries) {
            removed.insert(entry.primPath);
            for (auto it = prims.begin(); it != prims.end(); ) {
                it = it->HasPrefix(entry.primPath) ? prims.erase(it) : ++it;
            }
        }
    }

    void PrimsDirtied(
        const HdSceneIndexBase &, const DirtiedPrimEntries &) override {}

    void PrimsRenamed(
        const HdSceneIndexBase &sender,
        const RenamedPrimEntries &entries) override
    {
        ConvertPrimsRenamedToRemovedAndAdded(sender, entries, this);
    }

    bool WasRemoved(const SdfPath &path) const
    {
        for (const SdfPath &r : removed) {
            if (path.HasPrefix(r) || r.HasPrefix(path)) {
                return true;
            }
        }
        return false;
    }

    SdfPathSet prims;
    SdfPathSet removed;
};

// A sampled data source whose value can be changed, so that tests can send
// PrimsDirtied rather than re-adding the prim.
template <typename T>
class _MutableDataSource : public HdTypedSampledDataSource<T>
{
public:
    HD_DECLARE_DATASOURCE(_MutableDataSource<T>);

    using Time = HdSampledDataSource::Time;

    VtValue GetValue(const Time) override { return VtValue(_value); }
    T GetTypedValue(const Time) override { return _value; }
    bool GetContributingSampleTimesForInterval(
        const Time, const Time, std::vector<Time> *) override
    {
        return false;
    }

    void Set(const T &value) { _value = value; }

private:
    explicit _MutableDataSource(const T &value) : _value(value) {}

    T _value;
};

using _MutableIntArray = _MutableDataSource<VtIntArray>;

template <typename T>
HdDataSourceBaseHandle
_Retained(const T &value)
{
    return HdRetainedTypedSampledDataSource<T>::New(value);
}

HdContainerDataSourceHandle
_Topology(
    const _PathArray &prototypes,
    const std::vector<HdDataSourceBaseHandle> &indices)
{
    return HdInstancerTopologySchema::Builder()
        .SetPrototypes(
            HdRetainedTypedSampledDataSource<_PathArray>::New(prototypes))
        .SetInstanceIndices(
            HdRetainedSmallVectorDataSource::New(
                indices.size(), indices.data()))
        .Build();
}

HdContainerDataSourceHandle
_Topology(const _PathArray &prototypes, const _Indices &indices)
{
    std::vector<HdDataSourceBaseHandle> ds;
    for (const VtIntArray &i : indices) {
        ds.push_back(_Retained(i));
    }
    return _Topology(prototypes, ds);
}

// The overrides schema with a single foo attribute.
HdContainerDataSourceHandle
_Foo(const HdDataSourceBaseHandle &foo)
{
    return HdRetainedContainerDataSource::New(_fooToken, foo);
}

HdRetainedSceneIndex::AddedPrimEntry
_InstancerEntry(
    const SdfPath &path,
    const HdContainerDataSourceHandle &topology,
    const HdContainerDataSourceHandle &overrides)
{
    return { path, HdPrimTypeTokens->instancer,
             overrides
                 ? HdRetainedContainerDataSource::New(
                     HdInstancerTopologySchema::GetSchemaToken(), topology,
                     _overridesToken, overrides)
                 : HdRetainedContainerDataSource::New(
                     HdInstancerTopologySchema::GetSchemaToken(), topology) };
}

// A mesh prototype with a mesh child.
void
_AppendPrototype(
    const SdfPath &prototype,
    HdRetainedSceneIndex::AddedPrimEntries * const entries)
{
    for (const SdfPath &path :
             { prototype, prototype.AppendChild(TfToken("Child")) }) {
        entries->push_back({ path, HdPrimTypeTokens->mesh,
                             HdRetainedContainerDataSource::New() });
    }
}

// /Instancer with the given prototypes under /Instancer/Protos.
HdRetainedSceneIndex::AddedPrimEntries
_Scene(
    const SdfPathVector &prototypes,
    const HdContainerDataSourceHandle &topology,
    const HdContainerDataSourceHandle &overrides)
{
    HdRetainedSceneIndex::AddedPrimEntries entries = {
        _InstancerEntry(_instancer, topology, overrides),
        { _protos, TfToken(), HdRetainedContainerDataSource::New() } };
    for (const SdfPath &prototype : prototypes) {
        if (prototype.HasPrefix(_protos)) {
            _AppendPrototype(prototype, &entries);
        }
    }
    return entries;
}

struct _Fixture
{
    explicit _Fixture(const TfTokenVector &names = _overrideNames)
      : input(HdRetainedSceneIndex::New())
      , si(UsdImagingPiPrototypePropagatingSceneIndex::New(input, names))
    {
        si->AddObserver(HdSceneIndexObserverPtr(&listener));
    }

    _Listener listener;
    HdRetainedSceneIndexRefPtr const input;
    UsdImagingPiPrototypePropagatingSceneIndexRefPtr const si;
};

_PathArray
_GetPrototypes(const HdSceneIndexBaseRefPtr &si, const SdfPath &instancer)
{
    HdPathArrayDataSourceHandle const ds =
        HdInstancerTopologySchema::GetFromParent(
            si->GetPrim(instancer).dataSource).GetPrototypes();
    return ds ? ds->GetTypedValue(0.0f) : _PathArray();
}

_Indices
_GetIndices(const HdSceneIndexBaseRefPtr &si, const SdfPath &instancer)
{
    _Indices result;
    const HdIntArrayVectorSchema schema =
        HdInstancerTopologySchema::GetFromParent(
            si->GetPrim(instancer).dataSource).GetInstanceIndices();
    for (size_t i = 0; i < schema.GetNumElements(); ++i) {
        HdIntArrayDataSourceHandle const ds = schema.GetElement(i);
        result.push_back(ds ? ds->GetTypedValue(0.0f) : VtIntArray());
    }
    return result;
}

bool
_IsOverrideCopy(const SdfPath &path)
{
    return TfStringStartsWith(path.GetName(), "ForInstancer") &&
        path.GetName().find("_Override") != std::string::npos;
}

bool
_IsPlainCopy(const SdfPath &path)
{
    return TfStringStartsWith(path.GetName(), "ForInstancer") &&
        path.GetName().find("_Override") == std::string::npos;
}

// The children of prototype that are copies made for an instancer.
SdfPathSet
_GetCopies(const HdSceneIndexBaseRefPtr &si, const SdfPath &prototype)
{
    SdfPathSet result;
    for (const SdfPath &child : si->GetChildPrimPaths(prototype)) {
        if (_IsOverrideCopy(child) || _IsPlainCopy(child)) {
            result.insert(child);
        }
    }
    return result;
}

// All __usdPrimInfo:piPropagatedPrototypes entries of prototype.
_PathArray
_GetPropagated(const HdSceneIndexBaseRefPtr &si, const SdfPath &prototype)
{
    _PathArray result;
    HdContainerDataSourceHandle const ds =
        UsdImagingUsdPrimInfoSchema::GetFromParent(
            si->GetPrim(prototype).dataSource).GetPiPropagatedPrototypes();
    if (!ds) {
        return result;
    }
    for (const TfToken &name : ds->GetNames()) {
        auto const typed =
            HdTypedSampledDataSource<_PathArray>::Cast(ds->Get(name));
        if (TF_VERIFY(typed, "piPropagatedPrototypes must be SdfPath[]")) {
            for (const SdfPath &p : typed->GetTypedValue(0.0f)) {
                result.push_back(p);
            }
        }
    }
    return result;
}

// Checks that each prototype of the instancer is a copy of a prototype root
// with its child, instanced by the instancer.
void
_CheckCopies(const HdSceneIndexBaseRefPtr &si, const SdfPath &instancer)
{
    for (const SdfPath &copy : _GetPrototypes(si, instancer)) {
        const HdSceneIndexPrim prim = si->GetPrim(copy);
        TF_VERIFY(prim.primType == HdPrimTypeTokens->mesh, "%s",
                  copy.GetText());
        const HdInstancedBySchema instancedBy =
            HdInstancedBySchema::GetFromParent(prim.dataSource);
        TF_VERIFY(instancedBy.GetPaths() &&
                  instancedBy.GetPaths()->GetTypedValue(0.0f) ==
                      _PathArray{ instancer }, "%s", copy.GetText());
        TF_VERIFY(si->GetPrim(copy.AppendChild(TfToken("Child"))).primType ==
                  HdPrimTypeTokens->mesh, "%s", copy.GetText());
    }
}

HdDataSourceLocator
_TopologyLocator(const TfToken &name)
{
    return HdInstancerTopologySchema::GetDefaultLocator().Append(name);
}

void
_Begin(const char *name)
{
    std::cout << "--- " << name << std::endl;
}

// ----------------------------------------------------------------------------
// Tests

// Instances are grouped per prototype by all their override values (int and
// SdfPath here). Names are stable: building the same scene again gives the
// same paths.
void
TestPermutation()
{
    _Begin("TestPermutation");

    const SdfPath s0("/S0");
    const SdfPath s1("/S1");
    auto populate = [&](_Fixture *f) {
        f->input->AddPrims(_Scene(
            { _protoA, _protoB },
            _Topology({ _protoA, _protoB }, _Indices{ { 0, 2, 4, 5 },
                                                      { 1, 3 } }),
            HdRetainedContainerDataSource::New(
                _fooToken, _Retained(VtIntArray{ 0, 0, 1, 1, 0, 0 }),
                _srcToken, _Retained(_PathArray{ s0, s0, s0, s0, s1, s0 }))));
    };
    _Fixture f;
    populate(&f);

    // A: 0:(0,S0) 2:(1,S0) 4:(0,S1) 5:(0,S0), B: 1:(0,S0) 3:(1,S0)
    // Groups are discovered in instance order.
    const _PathArray prototypes = _GetPrototypes(f.si, _instancer);
    TF_AXIOM(prototypes.size() == 5);
    TF_VERIFY(_GetIndices(f.si, _instancer) ==
              (_Indices{ { 0, 5 }, { 2 }, { 4 }, { 1 }, { 3 } }));
    const SdfPathVector parents = { _protoA, _protoA, _protoA,
                                    _protoB, _protoB };
    for (size_t i = 0; i < prototypes.size(); ++i) {
        TF_VERIFY(_IsOverrideCopy(prototypes[i]), "%s",
                  prototypes[i].GetText());
        TF_VERIFY(prototypes[i].GetParentPath() == parents[i]);
    }
    // Names depend on the override values, not on the prototype.
    TF_VERIFY(prototypes[0].GetName() == prototypes[3].GetName());
    TF_VERIFY(prototypes[1].GetName() == prototypes[4].GetName());
    TF_VERIFY(prototypes[0].GetName() != prototypes[1].GetName());
    _CheckCopies(f.si, _instancer);

    // piPropagatedPrototypes lists all copies of a prototype.
    TF_VERIFY(_GetPropagated(f.si, _protoA) ==
              (_PathArray{ prototypes[0], prototypes[1], prototypes[2] }));
    TF_VERIFY(_GetPropagated(f.si, _protoB) ==
              (_PathArray{ prototypes[3], prototypes[4] }));

    // The original prototype is not drawn.
    TF_VERIFY(f.si->GetPrim(_protoA).primType.IsEmpty());

    _Fixture f2;
    populate(&f2);
    TF_VERIFY(_GetPrototypes(f2.si, _instancer) == prototypes);
}

// Dirtying the prototypes or re-adding the instancer with unchanged data
// keeps the same copies, without duplicates.
void
TestRepeatedUpdates()
{
    _Begin("TestRepeatedUpdates");

    const HdContainerDataSourceHandle topology =
        _Topology({ _protoA, _protoB }, _Indices{ { 0, 1 }, { 2, 3 } });
    const HdContainerDataSourceHandle overrides =
        _Foo(_Retained(VtIntArray{ 0, 1, 0, 1 }));
    _Fixture f;
    f.input->AddPrims(_Scene({ _protoA, _protoB }, topology, overrides));

    const SdfPathSet prims = f.listener.prims;
    const _PathArray prototypes = _GetPrototypes(f.si, _instancer);
    TF_AXIOM(prototypes.size() == 4);

    for (int i = 0; i < 3; ++i) {
        f.input->DirtyPrims(
            { { _instancer,
                _TopologyLocator(HdInstancerTopologySchemaTokens->prototypes)
              } });
        f.input->AddPrims({ _InstancerEntry(_instancer, topology, overrides) });
    }

    TF_VERIFY(f.listener.prims == prims);
    TF_VERIFY(!f.listener.WasRemoved(_protos));
    TF_VERIFY(_GetPrototypes(f.si, _instancer) == prototypes);
    for (const SdfPath &proto : { _protoA, _protoB }) {
        TF_VERIFY(_GetCopies(f.si, proto).size() == 2, "%s", proto.GetText());
        TF_VERIFY(_GetPropagated(f.si, proto).size() == 2, "%s",
                  proto.GetText());
    }
}

// Editing the override values or the upstream instance indices (animated
// protoIndices) and dirtying them regroups the instances. Groups that did not
// change keep their copy. Unrelated dirties are ignored.
void
TestEdits()
{
    _Begin("TestEdits");

    auto const foo = _MutableIntArray::New(VtIntArray{ 0, 1, 0, 1 });
    auto const indicesA = _MutableIntArray::New(VtIntArray{ 0, 1, 2, 3 });
    auto const indicesB = _MutableIntArray::New(VtIntArray{});
    _Fixture f;
    f.input->AddPrims(_Scene(
        { _protoA, _protoB },
        _Topology({ _protoA, _protoB }, { indicesA, indicesB }), _Foo(foo)));

    const _PathArray initial = _GetPrototypes(f.si, _instancer);
    TF_AXIOM(initial.size() == 2);

    std::cout << "  unrelated dirty" << std::endl;
    f.listener.removed.clear();
    const SdfPathSet prims = f.listener.prims;
    f.input->DirtyPrims(
        { { _instancer, HdDataSourceLocator(TfToken("primvars")) } });
    TF_VERIFY(f.listener.prims == prims);
    TF_VERIFY(f.listener.removed.empty());

    std::cout << "  override edit" << std::endl;
    foo->Set(VtIntArray{ 0, 2, 0, 2 });
    f.input->DirtyPrims(
        { { _instancer, HdDataSourceLocator(_overridesToken, _fooToken) } });
    {
        const _PathArray prototypes = _GetPrototypes(f.si, _instancer);
        TF_AXIOM(prototypes.size() == 2);
        TF_VERIFY(prototypes[0] == initial[0]);
        TF_VERIFY(prototypes[1] != initial[1]);
        TF_VERIFY(!f.listener.WasRemoved(initial[0]));
        TF_VERIFY(f.listener.WasRemoved(initial[1]));
        TF_VERIFY(_GetCopies(f.si, _protoA) ==
                  SdfPathSet(prototypes.begin(), prototypes.end()));
        _CheckCopies(f.si, _instancer);
    }

    std::cout << "  instance indices edit" << std::endl;
    indicesA->Set(VtIntArray{ 0, 1 });
    indicesB->Set(VtIntArray{ 2, 3 });
    f.input->DirtyPrims(
        { { _instancer,
            _TopologyLocator(HdInstancerTopologySchemaTokens->instanceIndices)
          } });
    {
        // A: 0:(0) 1:(2), B: 2:(0) 3:(2)
        const _PathArray prototypes = _GetPrototypes(f.si, _instancer);
        TF_AXIOM(prototypes.size() == 4);
        TF_VERIFY(_GetIndices(f.si, _instancer) ==
                  (_Indices{ { 0 }, { 1 }, { 2 }, { 3 } }));
        TF_VERIFY(prototypes[0] == initial[0]);
        TF_VERIFY(prototypes[2].GetParentPath() == _protoB);
        TF_VERIFY(_GetCopies(f.si, _protoA).size() == 2);
        TF_VERIFY(_GetCopies(f.si, _protoB).size() == 2);
    }

    std::cout << "  collapse to one group" << std::endl;
    foo->Set(VtIntArray{ 0, 0, 0, 0 });
    indicesA->Set(VtIntArray{ 0, 1, 2, 3 });
    indicesB->Set(VtIntArray{});
    f.input->DirtyPrims({ { _instancer, HdDataSourceLocator(_overridesToken) },
                          { _instancer,
                            HdInstancerTopologySchema::GetDefaultLocator() } });
    TF_VERIFY(_GetPrototypes(f.si, _instancer) == _PathArray{ initial[0] });
    TF_VERIFY(_GetCopies(f.si, _protoA) == SdfPathSet{ initial[0] });
    TF_VERIFY(_GetCopies(f.si, _protoB).empty());
    TF_VERIFY(_GetPropagated(f.si, _protoA) == _PathArray{ initial[0] });
}

// Without valid overrides, the prototypes are not permuted. Removing the
// overrides falls back to one plain copy with the upstream instance indices,
// adding them back restores the permutation.
void
TestFallback()
{
    _Begin("TestFallback");

    const HdContainerDataSourceHandle topology =
        _Topology({ _protoA }, _Indices{ { 0, 1, 2, 3 } });
    const HdContainerDataSourceHandle overrides =
        _Foo(_Retained(VtIntArray{ 0, 1, 0, 1 }));
    _Fixture f;
    f.input->AddPrims(_Scene({ _protoA }, topology, overrides));
    const _PathArray permuted = _GetPrototypes(f.si, _instancer);
    TF_AXIOM(permuted.size() == 2);

    // A wrong number of values is ignored (with a warning), as is having no
    // overrides at all.
    for (const HdContainerDataSourceHandle &invalid :
             { _Foo(_Retained(VtIntArray{ 0, 1, 0 })),
               HdContainerDataSourceHandle() }) {
        f.input->AddPrims({ _InstancerEntry(_instancer, topology, invalid) });
        const _PathArray prototypes = _GetPrototypes(f.si, _instancer);
        TF_VERIFY(prototypes.size() == 1 && _IsPlainCopy(prototypes[0]));
        // Our instance indices are gone, upstream's show through.
        TF_VERIFY(_GetIndices(f.si, _instancer) ==
                  (_Indices{ { 0, 1, 2, 3 } }));
        TF_VERIFY(_GetCopies(f.si, _protoA) ==
                  SdfPathSet(prototypes.begin(), prototypes.end()));
        TF_VERIFY(f.listener.WasRemoved(permuted[0]));
        TF_VERIFY(f.listener.WasRemoved(permuted[1]));
        _CheckCopies(f.si, _instancer);
    }

    f.input->AddPrims({ _InstancerEntry(_instancer, topology, overrides) });
    TF_VERIFY(_GetPrototypes(f.si, _instancer) == permuted);
    TF_VERIFY(_GetIndices(f.si, _instancer) ==
              (_Indices{ { 0, 2 }, { 1, 3 } }));
}

// A prototype containing its instancer is skipped together with its
// instances, so the remaining prototypes and instance indices stay aligned.
// Expect a "Cycle detected" warning.
void
TestCycle()
{
    _Begin("TestCycle");

    _Fixture f;
    f.input->AddPrims(_Scene(
        { _protoA, _instancer, _protoB },
        _Topology({ _protoA, _instancer, _protoB },
                  _Indices{ { 0, 1 }, { 2 }, { 3 } }),
        _Foo(_Retained(VtIntArray{ 0, 1, 0, 0 }))));

    const _PathArray prototypes = _GetPrototypes(f.si, _instancer);
    TF_AXIOM(prototypes.size() == 3);
    TF_VERIFY(prototypes[0].GetParentPath() == _protoA);
    TF_VERIFY(prototypes[1].GetParentPath() == _protoA);
    TF_VERIFY(prototypes[2].GetParentPath() == _protoB);
    TF_VERIFY(_GetIndices(f.si, _instancer) ==
              (_Indices{ { 0 }, { 1 }, { 3 } }));
}

// A permuted instancer inside a permuted prototype: each copy of the outer
// prototype permutes its own copy of the inner instancer.
void
TestNested()
{
    _Begin("TestNested");

    const SdfPath outer("/Instancer/Protos/Outer");
    const SdfPath inner("/Instancer/Protos/Outer/Inner");
    const SdfPath innerA("/Instancer/Protos/Outer/Inner/A");

    HdRetainedSceneIndex::AddedPrimEntries entries = _Scene(
        {}, _Topology({ outer }, _Indices{ { 0, 1 } }),
        _Foo(_Retained(VtIntArray{ 0, 1 })));
    entries.push_back(
        { outer, TfToken(), HdRetainedContainerDataSource::New() });
    entries.push_back(_InstancerEntry(
        inner, _Topology({ innerA }, _Indices{ { 0, 1, 2 } }),
        _Foo(_Retained(VtIntArray{ 0, 1, 0 }))));
    _AppendPrototype(innerA, &entries);
    _Fixture f;
    f.input->AddPrims(entries);

    const _PathArray outerCopies = _GetPrototypes(f.si, _instancer);
    TF_AXIOM(outerCopies.size() == 2);
    std::set<SdfPath> innerCopies;
    for (const SdfPath &outerCopy : outerCopies) {
        const SdfPath rerootedInner = inner.ReplacePrefix(outer, outerCopy);
        TF_VERIFY(_GetIndices(f.si, rerootedInner) ==
                  (_Indices{ { 0, 2 }, { 1 } }), "%s", rerootedInner.GetText());
        _CheckCopies(f.si, rerootedInner);
        for (const SdfPath &copy : _GetPrototypes(f.si, rerootedInner)) {
            innerCopies.insert(copy);
        }
    }
    // Two rerooted inner instancers with two groups each, all distinct.
    TF_VERIFY(innerCopies.size() == 4);
    TF_VERIFY(_GetCopies(f.si, innerA) ==
              SdfPathSet(innerCopies.begin(), innerCopies.end()));
}

// With deferred skinning, or without instancerDataSourceNames, the overrides
// neither permute the prototypes nor are watched.
void
TestNoPermutation(const TfTokenVector &names)
{
    _Begin("TestNoPermutation");

    _Fixture f(names);
    f.input->AddPrims(_Scene(
        { _protoA, _protoB },
        _Topology({ _protoA, _protoB }, _Indices{ { 0, 2 }, { 1, 3 } }),
        _Foo(_Retained(VtIntArray{ 0, 1, 0, 1 }))));

    const _PathArray prototypes = _GetPrototypes(f.si, _instancer);
    TF_AXIOM(prototypes.size() == 2);
    TF_VERIFY(_IsPlainCopy(prototypes[0]) && _IsPlainCopy(prototypes[1]));
    TF_VERIFY(prototypes[0].GetParentPath() == _protoA);
    TF_VERIFY(prototypes[1].GetParentPath() == _protoB);
    TF_VERIFY(_GetIndices(f.si, _instancer) ==
              (_Indices{ { 0, 2 }, { 1, 3 } }));
    _CheckCopies(f.si, _instancer);

    const SdfPathSet prims = f.listener.prims;
    f.input->DirtyPrims(
        { { _instancer, HdDataSourceLocator(_overridesToken) },
          { _instancer,
            _TopologyLocator(HdInstancerTopologySchemaTokens->instanceIndices)
          } });
    TF_VERIFY(f.listener.prims == prims);
    TF_VERIFY(f.listener.removed.empty());
}

} // anonymous namespace

int
main()
{
    TfErrorMark mark;

    if (HdSkinningSettings::IsSkinningDeferred()) {
        std::cout << "Deferred skinning: expecting no permutation."
                  << std::endl;
        TestNoPermutation(_overrideNames);
    } else {
        TestPermutation();
        TestRepeatedUpdates();
        TestEdits();
        TestFallback();
        TestCycle();
        TestNested();
        TestNoPermutation({});
    }

    if (TF_VERIFY(mark.IsClean())) {
        std::cout << "OK" << std::endl;
        return 0;
    }
    std::cout << "FAILED" << std::endl;
    return 1;
}
