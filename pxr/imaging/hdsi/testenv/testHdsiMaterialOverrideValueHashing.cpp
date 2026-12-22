//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/imaging/hd/materialBindingSchema.h"
#include "pxr/imaging/hd/materialBindingsSchema.h"
#include "pxr/imaging/hd/materialNetworkSchema.h"
#include "pxr/imaging/hd/materialNodeParameterSchema.h"
#include "pxr/imaging/hd/materialNodeSchema.h"
#include "pxr/imaging/hd/materialOverrideSchema.h"
#include "pxr/imaging/hd/materialSchema.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/retainedSceneIndex.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/imaging/hdsi/materialOverrideResolvingSceneIndex.h"
#include "pxr/imaging/hdsi/utils.h"

#include "pxr/usd/sdf/assetPath.h"

#include "pxr/base/tf/errorMark.h"

#include <iostream>
#include <string>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

// Returns a newly constructed value on every call, as a computed scene index
// does. Each value is freed once the caller is done with it, so the next
// one is often allocated at the same address.
template <typename T>
class _FreshDataSource : public HdSampledDataSource
{
public:
    HD_DECLARE_DATASOURCE(_FreshDataSource<T>);

    VtValue GetValue(Time) override { return VtValue(T(_value)); }

    bool GetContributingSampleTimesForInterval(
        Time, Time, std::vector<Time> *) override { return false; }

private:
    _FreshDataSource(const T &value) : _value(value) {}
    T _value;
};

HdContainerDataSourceHandle
_Container(const TfToken &name, const HdDataSourceBaseHandle &ds)
{
    return HdRetainedContainerDataSource::New(name, ds);
}

const TfToken _tex("tex");
const TfToken _file("file");

// A material with one node, "tex", that has a "file" parameter.
HdContainerDataSourceHandle
_Material()
{
    return
        _Container(HdMaterialSchema::GetSchemaToken(),
        _Container(HdMaterialSchemaTokens->universalRenderContext,
        _Container(HdMaterialNetworkSchemaTokens->nodes,
        _Container(_tex,
        HdMaterialNodeSchema::Builder()
            .SetNodeIdentifier(
                HdRetainedTypedSampledDataSource<TfToken>::New(
                    TfToken("UsdUVTexture")))
            .SetParameters(
                _Container(_file,
                _Container(HdMaterialNodeParameterSchemaTokens->value,
                    HdRetainedTypedSampledDataSource<std::string>::New(
                        "fallback.png"))))
            .Build()))));
}

// A mesh bound to /Mat that overrides tex.file.
HdContainerDataSourceHandle
_Mesh(const HdDataSourceBaseHandle &file)
{
    return HdRetainedContainerDataSource::New(
        HdMaterialOverrideSchema::GetSchemaToken(),
        _Container(HdMaterialOverrideSchemaTokens->parameterValues,
        _Container(_tex,
        _Container(_file,
        _Container(HdMaterialNodeParameterSchemaTokens->value, file)))),
        HdMaterialBindingsSchema::GetSchemaToken(),
        _Container(HdMaterialBindingsSchemaTokens->allPurpose,
        _Container(HdMaterialBindingSchemaTokens->path,
            HdRetainedTypedSampledDataSource<SdfPath>::New(
                SdfPath("/Mat")))));
}

// The tex.file value of the material bound to prim.
VtValue
_BoundFile(const HdSceneIndexBaseRefPtr &si, const SdfPath &prim)
{
    const SdfPath material = HdsiUtilsGetBoundMaterial(si->GetPrim(prim));
    HdSampledDataSourceHandle const value =
        HdMaterialSchema::GetFromParent(si->GetPrim(material).dataSource)
            .GetMaterialNetwork().GetNodes().Get(_tex)
            .GetParameters().Get(_file).GetValue();
    return value ? value->GetValue(0) : VtValue();
}

// /A and /B override tex.file with fileA and fileB. They must share a
// generated material exactly when the two values are equal, and each must
// see its own value.
bool
_TestOverrides(
    const std::string &name,
    const HdSampledDataSourceHandle &fileA,
    const HdSampledDataSourceHandle &fileB)
{
    const SdfPath a("/A"), b("/B");

    HdRetainedSceneIndexRefPtr const input = HdRetainedSceneIndex::New();
    HdSceneIndexBaseRefPtr const resolver =
        HdsiMaterialOverrideResolvingSceneIndex::New(input);
    input->AddPrims({
        { SdfPath("/Mat"), HdPrimTypeTokens->material, _Material() },
        { a, HdPrimTypeTokens->mesh, _Mesh(fileA) },
        { b, HdPrimTypeTokens->mesh, _Mesh(fileB) },
    });

    const VtValue valueA = fileA->GetValue(0);
    const VtValue valueB = fileB->GetValue(0);
    const SdfPath materialA = HdsiUtilsGetBoundMaterial(resolver->GetPrim(a));
    const SdfPath materialB = HdsiUtilsGetBoundMaterial(resolver->GetPrim(b));
    const VtValue fileOnA = _BoundFile(resolver, a);
    const VtValue fileOnB = _BoundFile(resolver, b);
    std::cout << name << ":\n"
              << "  /A -> " << materialA << " file=" << fileOnA << "\n"
              << "  /B -> " << materialB << " file=" << fileOnB << "\n";

    const bool shouldShare = (valueA == valueB);
    return TF_VERIFY((materialA == materialB) == shouldShare,
                     "%s: /A and /B should %sshare a generated material",
                     name.c_str(), shouldShare ? "" : "not ")
        && TF_VERIFY(fileOnA == valueA, "%s", name.c_str())
        && TF_VERIFY(fileOnB == valueB, "%s", name.c_str());
}

template <typename T>
HdSampledDataSourceHandle
_Retained(const T &value)
{
    return HdRetainedTypedSampledDataSource<T>::New(value);
}

template <typename T>
HdSampledDataSourceHandle
_Fresh(const T &value)
{
    return _FreshDataSource<T>::New(value);
}

bool
TestOverrideValueHashing()
{
    const std::string red = "/textures/assets/red_0001.png";
    const std::string blu = "/textures/assets/blu_0001.png";

    bool success = true;

    // Different values that are freed after hashing, so the second may reuse
    // the address of the first, must not share a material. Whether the
    // address is reused depends on the allocator, so these run first, while
    // the heap is in a predictable state; the equal-value cases below fail
    // deterministically if values are hashed by address.
    success &= _TestOverrides("different fresh strings",
        _Fresh(red), _Fresh(blu));
    success &= _TestOverrides("different fresh asset paths",
        _Fresh(SdfAssetPath(red)), _Fresh(SdfAssetPath(blu)));

    // Equal values held at different addresses must share a material.
    success &= _TestOverrides("equal strings",
        _Retained(red), _Retained(red));
    success &= _TestOverrides("equal asset paths",
        _Retained(SdfAssetPath(red)), _Retained(SdfAssetPath(red)));

    // Equal values that are freed after hashing must still share.
    success &= _TestOverrides("equal fresh strings",
        _Fresh(red), _Fresh(red));

    return success;
}

} // anonymous namespace

int main(int argc, char ** argv)
{
    TfErrorMark mark;

    bool success = true;
    success &= TestOverrideValueHashing();

    TF_VERIFY(mark.IsClean());

    if (success && mark.IsClean()) {
        std::cout << "OK" << std::endl;
        return EXIT_SUCCESS;
    } else {
        std::cout << "FAILED" << std::endl;
        return EXIT_FAILURE;
    }
}
