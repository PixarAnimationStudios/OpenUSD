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
#include "pxr/imaging/hd/primvarsSchema.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/retainedSceneIndex.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/imaging/hdsi/materialOverrideResolvingSceneIndex.h"
#include "pxr/imaging/hdsi/utils.h"

#include "pxr/base/tf/errorMark.h"

#include <iostream>
#include <string>

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

// A value that can change in place, as a live edit would upstream.
class _MutableDataSource : public HdSampledDataSource
{
public:
    HD_DECLARE_DATASOURCE(_MutableDataSource);

    VtValue GetValue(Time) override { return value; }

    bool GetContributingSampleTimesForInterval(
        Time, Time, std::vector<Time> *) override { return false; }

    VtValue value;

private:
    _MutableDataSource(const VtValue &v) : value(v) {}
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

// /A and /B start with equal overrides and so share a generated material.
// /A's override then changes and /A is dirtied with the given entries.
// /A must get its own material with the new value, and /B must keep the old
// value.
bool
_TestDirty(
    const std::string &name,
    const HdSceneIndexObserver::DirtiedPrimEntries &entries)
{
    const SdfPath a("/A"), b("/B");
    const VtValue red(std::string("red.png"));
    const VtValue green(std::string("green.png"));
    _MutableDataSource::Handle const fileA = _MutableDataSource::New(red);

    HdRetainedSceneIndexRefPtr const input = HdRetainedSceneIndex::New();
    HdSceneIndexBaseRefPtr const resolver =
        HdsiMaterialOverrideResolvingSceneIndex::New(input);
    input->AddPrims({
        { SdfPath("/Mat"), HdPrimTypeTokens->material, _Material() },
        { a, HdPrimTypeTokens->mesh, _Mesh(fileA) },
        { b, HdPrimTypeTokens->mesh, _Mesh(_MutableDataSource::New(red)) },
    });

    if (!TF_VERIFY(HdsiUtilsGetBoundMaterial(resolver->GetPrim(a)) ==
                   HdsiUtilsGetBoundMaterial(resolver->GetPrim(b)),
                   "%s: /A and /B should share a generated material",
                   name.c_str())) {
        return false;
    }

    fileA->value = green;
    input->DirtyPrims(entries);

    const VtValue fileOnA = _BoundFile(resolver, a);
    const VtValue fileOnB = _BoundFile(resolver, b);
    std::cout << name << ": /A file=" << fileOnA
              << ", /B file=" << fileOnB << "\n";

    return TF_VERIFY(fileOnA == green, "%s", name.c_str())
        && TF_VERIFY(fileOnB == red, "%s", name.c_str());
}

bool
TestDirtyMaterialOverride()
{
    const SdfPath a("/A");
    const HdDataSourceLocator &primvars =
        HdPrimvarsSchema::GetDefaultLocator();
    const HdDataSourceLocator &materialOverride =
        HdMaterialOverrideSchema::GetDefaultLocator();

    bool success = true;
    success &= _TestDirty("one entry",
        { { a, HdDataSourceLocatorSet{ primvars, materialOverride } } });
    success &= _TestDirty("materialOverride entry first",
        { { a, materialOverride }, { a, primvars } });
    // Regression test for a later materialOverride entry being skipped
    // because an earlier entry had already marked the prim as processed.
    success &= _TestDirty("materialOverride entry second",
        { { a, primvars }, { a, materialOverride } });
    return success;
}

} // anonymous namespace

int main(int argc, char ** argv)
{
    TfErrorMark mark;

    bool success = true;
    success &= TestDirtyMaterialOverride();

    TF_VERIFY(mark.IsClean());

    if (success && mark.IsClean()) {
        std::cout << "OK" << std::endl;
        return EXIT_SUCCESS;
    } else {
        std::cout << "FAILED" << std::endl;
        return EXIT_FAILURE;
    }
}
