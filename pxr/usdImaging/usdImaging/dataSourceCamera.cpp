//
// Copyright 2022 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/usdImaging/usdImaging/dataSourceCamera.h"
#include "pxr/usdImaging/usdImaging/dataSourceAttribute.h"

#include "pxr/imaging/hd/cameraSchema.h"
#include "pxr/imaging/hd/conversionTypedSampledDataSource.h"

PXR_NAMESPACE_OPEN_SCOPE

namespace
{

// Conversions to Hydra units, passed to
// HdConvertTypedSampledDataSource.
float
_ScaleByApertureUnit(const float &v)
{
    return v * float(GfCamera::APERTURE_UNIT);
}

float
_ScaleByFocalLengthUnit(const float &v)
{
    return v * float(GfCamera::FOCAL_LENGTH_UNIT);
}

VtArray<GfVec4d>
_ConvertVec4fArrayToVec4dArray(const VtArray<GfVec4f> &data)
{
    return VtArray<GfVec4d>(data.begin(), data.end());
}

class _CameraLinearExposureScaleDataSource
    : public HdTypedSampledDataSource<float>
{
public:
    HD_DECLARE_DATASOURCE(_CameraLinearExposureScaleDataSource);

    _CameraLinearExposureScaleDataSource(
        const SdfPath &sceneIndexPath,
        UsdGeomCamera usdCamera,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
    : _sceneIndexPath(sceneIndexPath)
    , _usdCamera(usdCamera)
    , _stageGlobals(stageGlobals)
    {
        static const HdDataSourceLocator linearExposureScaleLocator = 
            HdCameraSchema::GetLinearExposureScaleLocator();

        static const std::vector<TfToken> inputNames = {
            UsdGeomTokens->exposure,
            UsdGeomTokens->exposureTime,
            UsdGeomTokens->exposureIso,
            UsdGeomTokens->exposureFStop,
            UsdGeomTokens->exposureResponsivity
        };

        _inputs.resize(inputNames.size());
        UsdPrim prim = _usdCamera.GetPrim();
        for (const TfToken& inputName : inputNames) {
            _inputs.push_back(UsdImagingDataSourceAttributeNew(
                prim.GetAttribute(inputName),
                _stageGlobals,
                _sceneIndexPath,
                linearExposureScaleLocator));
        }
    }

    VtValue GetValue(Time shutterOffset) override
    {
        return VtValue(GetTypedValue(shutterOffset));
    }

    float GetTypedValue(Time shutterOffset) override
    {
        UsdTimeCode time = _stageGlobals.GetTime();
        if (time.IsNumeric()) {
            time = UsdTimeCode(time.GetValue() + shutterOffset);
        }
        return _usdCamera.ComputeLinearExposureScale(time);
    }

    bool GetContributingSampleTimesForInterval(
        Time startTime,
        Time endTime,
        std::vector<Time> *outSampleTimes) override
    {
        return HdGetMergedContributingSampleTimesForInterval(
            _inputs.size(),
            _inputs.data(),
            startTime,
            endTime,
            outSampleTimes);
    }

private:
    const SdfPath _sceneIndexPath;
    UsdGeomCamera _usdCamera;
    const UsdImagingDataSourceStageGlobals & _stageGlobals;

    // Copies of the input attributes, for time-varyingness and time samples.
    std::vector<HdSampledDataSourceHandle> _inputs;
};

} // namespace anonymous

UsdImagingDataSourceCamera::UsdImagingDataSourceCamera(
        const SdfPath &sceneIndexPath,
        UsdGeomCamera usdCamera,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
    : _sceneIndexPath(sceneIndexPath)
    , _usdCamera(usdCamera)
    , _stageGlobals(stageGlobals)
{
}

TfTokenVector
UsdImagingDataSourceCamera::GetNames()
{
    TfTokenVector result;

    // XXX Currently Get() will retrieve any attribute on the camera prim,
    // mapping certain camera attributes to Hydra camera schema equivalents.
    //
    // To ensure the Hydra Scene Debugger reflects an accurate view
    // of the data source, we match this behavior here.  If in the future
    // we restrict this data source to only UsdGeomCamera schema attributes,
    // we should revise this back to
    //
    // UsdGeomCamera::GetSchemaAttributeNames(
    //     /* includeInherited = */ false);
    //
    // ... along with the remapping to HdCameraSchema equivalents.
    //
    // For now, we pull in all USD attributes.
    const std::vector<UsdAttribute> attrs =
        _usdCamera.GetPrim().GetAttributes();
    result.reserve(attrs.size() + 1 /* linearExposureScale */);
    for (UsdAttribute const& attr: attrs) {
        TfToken name = attr.GetName();
        if (name == UsdGeomTokens->shutterOpen) {
            name = HdCameraSchemaTokens->shutterOpen;
        } else if (name == UsdGeomTokens->shutterClose) {
            name = HdCameraSchemaTokens->shutterClose;
        } else if (name == UsdGeomTokens->exposureTime) {
            name = HdCameraSchemaTokens->exposureTime;
        } else if (name == UsdGeomTokens->exposureIso) {
            name = HdCameraSchemaTokens->exposureIso;
        } else if (name == UsdGeomTokens->exposureFStop) {
            name = HdCameraSchemaTokens->exposureFStop;
        } else if (name == UsdGeomTokens->exposureResponsivity) {
            name = HdCameraSchemaTokens->exposureResponsivity;
        }
        result.push_back(name);
    }

    // linearExposureScale is synthesized by Get() and has no corresponding
    // USD attribute in the camera schema.
    result.push_back(HdCameraSchemaTokens->linearExposureScale);

    return result;
}

HdDataSourceBaseHandle
UsdImagingDataSourceCamera::Get(const TfToken &name)
{
    if (name == HdCameraSchemaTokens->linearExposureScale) {
        return _CameraLinearExposureScaleDataSource::New(
            _sceneIndexPath, _usdCamera, _stageGlobals);
    }

    // Handle necessary schema name conversions.
    TfToken usdName = name;
    // UsdGeomTokens->shutterOpen is "shutter:open" and thus different
    // from the camera schema.
    if (name == HdCameraSchemaTokens->shutterOpen) {
        usdName = UsdGeomTokens->shutterOpen;
    }
    // Similar to shutterOpen.
    else if (name == HdCameraSchemaTokens->shutterClose) {
        usdName = UsdGeomTokens->shutterClose;
    }
    // Hydra "exposure" attribute maps unchanged to USD "exposure".
    // Other Hydra "exposure" attributes need to be mapped due to e.g.
    // "exposure:time" vs "exposureTime"
    else if (name == HdCameraSchemaTokens->exposureTime) {
        usdName = UsdGeomTokens->exposureTime;
    }
    else if (name == HdCameraSchemaTokens->exposureIso) {
        usdName = UsdGeomTokens->exposureIso;
    }
    else if (name == HdCameraSchemaTokens->exposureFStop) {
        usdName = UsdGeomTokens->exposureFStop;
    }
    else if (name == HdCameraSchemaTokens->exposureResponsivity) {
        usdName = UsdGeomTokens->exposureResponsivity;
    }

    // Grab the attribute
    UsdAttribute attr = _usdCamera.GetPrim().GetAttribute(usdName);
    if (!attr) {
        return nullptr;
    }
    HdSampledDataSourceHandle const dataSource =
        UsdImagingDataSourceAttributeNew(
            attr,
            _stageGlobals,
            _sceneIndexPath,
            HdCameraSchema::GetDefaultLocator().Append(name));

    // Handle necessary type/scale conversions.
    if ( name == UsdGeomTokens->horizontalAperture ||
         name == UsdGeomTokens->verticalAperture ||
         name == UsdGeomTokens->horizontalApertureOffset ||
         name == UsdGeomTokens->verticalApertureOffset) {        
        return HdConvertTypedSampledDataSource<
                float, float,
                &_ScaleByApertureUnit>(
            HdTypedSampledDataSource<float>::Cast(dataSource));
    } else if (name == UsdGeomTokens->focalLength) {
        return HdConvertTypedSampledDataSource<
                float, float,
                &_ScaleByFocalLengthUnit>(
            HdTypedSampledDataSource<float>::Cast(dataSource));
    } else if (name == UsdGeomTokens->clippingPlanes) {
        return HdConvertTypedSampledDataSource<
                VtArray<GfVec4f>, VtArray<GfVec4d>,
                &_ConvertVec4fArrayToVec4dArray>(
            HdTypedSampledDataSource<VtArray<GfVec4f>>::Cast(dataSource));
    }
    
    return dataSource;
}

// ----------------------------------------------------------------------------

UsdImagingDataSourceCameraPrim::UsdImagingDataSourceCameraPrim(
        const SdfPath &sceneIndexPath,
        UsdPrim usdPrim,
        const UsdImagingDataSourceStageGlobals &stageGlobals)
    : UsdImagingDataSourcePrim(sceneIndexPath, usdPrim, stageGlobals)
{
}

TfTokenVector 
UsdImagingDataSourceCameraPrim::GetNames()
{
    TfTokenVector result = UsdImagingDataSourcePrim::GetNames();
    result.push_back(HdCameraSchema::GetSchemaToken());
    return result;
}

HdDataSourceBaseHandle 
UsdImagingDataSourceCameraPrim::Get(const TfToken & name)
{
    if (name == HdCameraSchema::GetSchemaToken()) {
        return UsdImagingDataSourceCamera::New(
                _GetSceneIndexPath(),
                UsdGeomCamera(_GetUsdPrim()),
                _GetStageGlobals());
    } 

    return UsdImagingDataSourcePrim::Get(name);
}

HdDataSourceLocatorSet
UsdImagingDataSourceCameraPrim::Invalidate(
    UsdPrim const& prim,
    const TfToken &subprim,
    const TfTokenVector &properties,
    const UsdImagingPropertyInvalidationType invalidationType)
{
    TRACE_FUNCTION();

    HdDataSourceLocatorSet locators =
        UsdImagingDataSourcePrim::Invalidate(
            prim, subprim, properties, invalidationType);

    static TfTokenVector usdNames = 
        UsdGeomCamera::GetSchemaAttributeNames(/* includeInherited = */ false);

    for (const TfToken &propertyName : properties) {
        for (const TfToken &usdName : usdNames) {
            if (propertyName == usdName) {
                if (usdName == UsdGeomTokens->shutterOpen) {
                    // UsdGeomTokens->shutterOpen is "shutter:open" and thus
                    // different from camera schema.
                    locators.insert(
                        HdCameraSchema::GetShutterOpenLocator());
                } else if (usdName == UsdGeomTokens->shutterClose) {
                    // Similar to shutterOpen.
                    locators.insert(
                        HdCameraSchema::GetShutterCloseLocator());
                } else if (usdName == UsdGeomTokens->exposure) {
                    // "exposure" maps unchanged to "exposure", and is an input
                    // to the computed value stored at "linearExposureScale"
                    locators.insert(
                        HdCameraSchema::GetExposureLocator());
                    locators.insert(
                        HdCameraSchema::GetLinearExposureScaleLocator());
                } else if (usdName == UsdGeomTokens->exposureTime) {
                    // "exposure:time" maps to "exposureTime", and is an input
                    // to the computed value stored at "linearExposureScale"
                    locators.insert(
                        HdCameraSchema::GetExposureTimeLocator());
                    locators.insert(
                        HdCameraSchema::GetLinearExposureScaleLocator());
                } else if (usdName == UsdGeomTokens->exposureIso) {
                    // similar to exposureTime
                    locators.insert(
                        HdCameraSchema::GetExposureIsoLocator());
                    locators.insert(
                        HdCameraSchema::GetLinearExposureScaleLocator());
                } else if (usdName == UsdGeomTokens->exposureFStop) {
                    // similar to exposureTime
                    locators.insert(
                        HdCameraSchema::GetExposureFStopLocator());
                    locators.insert(
                        HdCameraSchema::GetLinearExposureScaleLocator());
                } else if (usdName == UsdGeomTokens->exposureResponsivity) {
                    // similar to exposureTime
                    locators.insert(
                        HdCameraSchema::GetExposureResponsivityLocator());
                    locators.insert(
                        HdCameraSchema::GetLinearExposureScaleLocator());
                } else {
                    locators.insert(
                        HdCameraSchema::GetDefaultLocator().Append(
                            propertyName));
                }
            }
        }
    }

    return locators;
}

PXR_NAMESPACE_CLOSE_SCOPE
