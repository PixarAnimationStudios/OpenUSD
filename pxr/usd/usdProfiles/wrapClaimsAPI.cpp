//
// Copyright 2016 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usd/usdProfiles/claimsAPI.h"
#include "pxr/usd/usd/schemaBase.h"

#include "pxr/usd/sdf/primSpec.h"

#include "pxr/usd/usd/pyConversions.h"
#include "pxr/base/tf/pyAnnotatedBoolResult.h"
#include "pxr/base/tf/pyContainerConversions.h"
#include "pxr/base/tf/pyResultConversions.h"
#include "pxr/base/tf/pyUtils.h"
#include "pxr/base/tf/wrapTypeHelpers.h"

#include "pxr/external/boost/python.hpp"

#include <string>

PXR_NAMESPACE_USING_DIRECTIVE

using namespace pxr_boost::python;

namespace {

#define WRAP_CUSTOM                                                     \
    template <class Cls> static void _CustomWrapCode(Cls &_class)

// fwd decl.
WRAP_CUSTOM;


static std::string
_Repr(const UsdProfilesClaimsAPI &self)
{
    std::string primRepr = TfPyRepr(self.GetPrim());
    return TfStringPrintf(
        "UsdProfiles.ClaimsAPI(%s)",
        primRepr.c_str());
}

struct UsdProfilesClaimsAPI_CanApplyResult : 
    public TfPyAnnotatedBoolResult<std::string>
{
    UsdProfilesClaimsAPI_CanApplyResult(bool val, std::string const &msg) :
        TfPyAnnotatedBoolResult<std::string>(val, msg) {}
};

static UsdProfilesClaimsAPI_CanApplyResult
_WrapCanApply(const UsdPrim& prim)
{
    std::string whyNot;
    bool result = UsdProfilesClaimsAPI::CanApply(prim, &whyNot);
    return UsdProfilesClaimsAPI_CanApplyResult(result, whyNot);
}

} // anonymous namespace

void wrapUsdProfilesClaimsAPI()
{
    typedef UsdProfilesClaimsAPI This;

    UsdProfilesClaimsAPI_CanApplyResult::Wrap<UsdProfilesClaimsAPI_CanApplyResult>(
        "_CanApplyResult", "whyNot");

    class_<This, bases<UsdAPISchemaBase> >
        cls("ClaimsAPI");

    cls
        .def(init<UsdPrim>(arg("prim")))
        .def(init<UsdSchemaBase const&>(arg("schemaObj")))
        .def(TfTypePythonClass())

        .def("Get", &This::Get, (arg("stage"), arg("path")))
        .staticmethod("Get")

        .def("CanApply", &_WrapCanApply, (arg("prim")))
        .staticmethod("CanApply")

        .def("Apply", &This::Apply, (arg("prim")))
        .staticmethod("Apply")

        .def("GetSchemaAttributeNames",
             &This::GetSchemaAttributeNames,
             arg("includeInherited")=true,
             return_value_policy<TfPySequenceToList>())
        .staticmethod("GetSchemaAttributeNames")

        .def("_GetStaticTfType", (TfType const &(*)()) TfType::Find<This>,
             return_value_policy<return_by_value>())
        .staticmethod("_GetStaticTfType")

        .def(!self)


        .def("__repr__", ::_Repr)
    ;

    _CustomWrapCode(cls);
}

// ===================================================================== //
// Feel free to add custom code below this line, it will be preserved by 
// the code generator.  The entry point for your custom code should look
// minimally like the following:
//
// WRAP_CUSTOM {
//     _class
//         .def("MyCustomMethod", ...)
//     ;
// }
//
// Of course any other ancillary or support code may be provided.
// 
// Just remember to wrap code in the appropriate delimiters:
// 'namespace {', '}'.
//
// ===================================================================== //
// --(BEGIN CUSTOM CODE)--

namespace {

static object
_IsCompatibleWith(const UsdProfilesClaimsAPI& self, const TfToken& profile,
                  bool allowExceptions)
{
    std::set<UsdProfileRegistry::CapabilityResult> results;
    UsdProfileRegistry::QueryStatus status =
        self.IsCompatibleWith(profile, &results, allowExceptions);
    list pyResults;
    for (const auto& r : results)
        pyResults.append(r);
    return make_tuple(status, pyResults);
}

static object
_IsSupportedBy(const UsdProfilesClaimsAPI& self, const TfToken& profile)
{
    std::set<UsdProfileRegistry::CapabilityResult> results;
    UsdProfileRegistry::QueryStatus status =
        self.IsSupportedBy(profile, &results);
    list pyResults;
    for (const auto& r : results)
        pyResults.append(r);
    return make_tuple(status, pyResults);
}

static object
_Satisfies(const UsdProfilesClaimsAPI& self, const TfToken& capability)
{
    std::set<UsdProfileRegistry::CapabilityResult> results;
    UsdProfileRegistry::QueryStatus status =
        self.Satisfies(capability, &results);
    list pyResults;
    for (const auto& r : results)
        pyResults.append(r);
    return make_tuple(status, pyResults);
}

WRAP_CUSTOM {
    _class
        .def("GetProfilesInfo",    &UsdProfilesClaimsAPI::GetProfilesInfo)
        .def("SetProfilesInfo",    &UsdProfilesClaimsAPI::SetProfilesInfo,
             arg("info"))

        .def("GetCapabilityUsages",  &UsdProfilesClaimsAPI::GetCapabilityUsages)
        .def("SetCapabilityUsages",  &UsdProfilesClaimsAPI::SetCapabilityUsages,
             arg("usages"))
        .def("SetCapabilityUsage",   &UsdProfilesClaimsAPI::SetCapabilityUsage,
             (arg("capability"), arg("degradationClass")))
        .def("GetCapabilityUsage",   &UsdProfilesClaimsAPI::GetCapabilityUsage,
             arg("capability"))

        .def("GetCompatibleProfiles",
             &UsdProfilesClaimsAPI::GetCompatibleProfiles,
             return_value_policy<TfPySequenceToList>())
        .def("SetProfileCompatible",
             &UsdProfilesClaimsAPI::SetProfileCompatible,
             arg("profile"))
        .def("SetProfileCompatibleWithExceptions",
             &UsdProfilesClaimsAPI::SetProfileCompatibleWithExceptions,
             (arg("profile"), arg("exceptions")))
        .def("GetProfileExceptions",
             &UsdProfilesClaimsAPI::GetProfileExceptions,
             arg("profile"),
             return_value_policy<TfPySequenceToList>())
        .def("ClearProfileCompatibility",
             &UsdProfilesClaimsAPI::ClearProfileCompatibility,
             arg("profile"))

        .def("IsCompatibleWith", &_IsCompatibleWith,
             (arg("profile"), arg("allowExceptions")=false))
        .def("IsSupportedBy", &_IsSupportedBy,
             arg("profile"))
        .def("Satisfies", &_Satisfies,
             arg("capability"))

        .def("PopulateCapabilityUsages",
             &UsdProfilesClaimsAPI::PopulateCapabilityUsages)
    ;
}

}
