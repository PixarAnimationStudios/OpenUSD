//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include "pxr/pxr.h"

#include "pxr/usd/usdGeom/pointInstancerComputeExtent.h"
#include "pxr/usd/usdGeom/pointInstancer.h"

#include "pxr/usd/usd/schemaRegistry.h"

#include "pxr/base/js/value.h"
#include "pxr/base/plug/notice.h"
#include "pxr/base/plug/plugin.h"
#include "pxr/base/plug/registry.h"
#include "pxr/base/tf/instantiateSingleton.h"
#include "pxr/base/tf/singleton.h"
#include "pxr/base/tf/weakBase.h"

#include <tbb/queuing_rw_mutex.h>

#include <unordered_map>

PXR_NAMESPACE_OPEN_SCOPE

namespace
{

// Plugin metadata key, authored in a schema's extraPlugInfo, that says the
// API schema has a registered extent override function. The plugin that
// defines the schema is loaded on demand when it is set.
//
// The key used with TfRegistryManager to run TF_REGISTRY_FUNCTION blocks is
// UsdGeomPointInstancer.
const char* const _implementsExtentOverrideKey =
    "implementsPointInstancerComputeExtent";

// NOTE: This is intentionally a close copy of _FunctionRegistry in
// boundableComputeExtent.cpp (singleton + lazy plugin load + cache
// invalidation). The shared pieces (Register, find-or-load for one TfType,
// init wait, DidRegisterPlugins invalidation) could be consolidated into a
// private header-only template parameterized on the function type, the
// TfRegistryManager subscribe key and the metadata key, with each client
// keeping its own lookup (Boundable: ancestor walk, first match; here:
// applied API schemas, union of all matches). That would touch Boundable's
// hot path, so it is left for a separate change.
class _ExtentOverrideRegistry
    : public TfWeakBase
{
public:
    static _ExtentOverrideRegistry& GetInstance()
    {
        return TfSingleton<_ExtentOverrideRegistry>::GetInstance();
    }

    _ExtentOverrideRegistry()
        : _initialized(false)
    {
        // Calling SubscribeTo may cause functions to be registered
        // while we're still in the c'tor, so make sure to call
        // SetInstanceConstructed to allow reentrancy.
        TfSingleton<_ExtentOverrideRegistry>::SetInstanceConstructed(*this);
        TfRegistryManager::GetInstance().SubscribeTo<UsdGeomPointInstancer>();

        // Mark initialization as completed for waiting consumers.
        _initialized.store(true, std::memory_order_release);

        // Register for new plugins being registered so we can invalidate
        // this registry.
        TfNotice::Register(
            TfCreateWeakPtr(this),
            &_ExtentOverrideRegistry::_DidRegisterPlugins);
    }

    void
    Register(
        const TfType& apiSchemaType,
        const UsdGeomPointInstancerExtentOverrideFunction& fn)
    {
        if (!fn) {
            TF_CODING_ERROR(
                "Null UsdGeomPointInstancerExtentOverrideFunction for API "
                "schema '%s'", apiSchemaType.GetTypeName().c_str());
            return;
        }

        bool didInsert = false;
        {
            _RWMutex::scoped_lock lock(_mutex, /* write = */ true);
            auto result = _registry.emplace(apiSchemaType, fn);
            didInsert = result.second;

            // A lookup that found nothing caches a null function; a
            // function registered afterwards replaces it.
            if (!didInsert && !result.first->second) {
                result.first->second = fn;
                didInsert = true;
            }
        }

        if (!didInsert) {
            TF_CODING_ERROR(
                "UsdGeomPointInstancerExtentOverrideFunction already "
                "registered for API schema '%s'",
                apiSchemaType.GetTypeName().c_str());
        }
    }

    // Returns the registered functions for all of the API schemas applied to
    // \p prim, loading plugins that provide them if needed.
    std::vector<UsdGeomPointInstancerExtentOverrideFunction>
    GetExtentOverrideFunctions(const UsdPrim& prim)
    {
        _WaitUntilInitialized();

        std::vector<UsdGeomPointInstancerExtentOverrideFunction> result;
        for (const TfToken& appliedSchema : prim.GetAppliedSchemas()) {
            // Strip the instance name of a multiple-apply schema.
            const TfToken typeName =
                UsdSchemaRegistry::GetTypeNameAndInstance(appliedSchema).first;
            const TfType type =
                UsdSchemaRegistry::GetAPITypeFromSchemaTypeName(typeName);
            if (!type) {
                continue;
            }

            UsdGeomPointInstancerExtentOverrideFunction fn = nullptr;
            if (_FindOrLoadFunctionForType(type, &fn) && fn) {
                result.push_back(fn);
            }
        }
        return result;
    }

private:
    // Wait until initialization of the singleton is completed.
    void _WaitUntilInitialized()
    {
        while (ARCH_UNLIKELY(
                   !_initialized.load(std::memory_order_acquire))) {
            std::this_thread::yield();
        }
    }

    // Load the plugin for the given type if it supplies an extent override
    // function.
    bool _LoadPluginForType(const TfType& type) const
    {
        PlugRegistry& plugReg = PlugRegistry::GetInstance();

        const JsValue implementsExtentOverride =
            plugReg.GetDataFromPluginMetaData(type,
                                              _implementsExtentOverrideKey);
        if (!implementsExtentOverride.Is<bool>() ||
            !implementsExtentOverride.Get<bool>()) {
            return false;
        }

        const PlugPluginPtr pluginForType = plugReg.GetPluginForType(type);
        if (!pluginForType) {
            TF_CODING_ERROR(
                "Could not find plugin for '%s'", type.GetTypeName().c_str());
            return false;
        }

        return pluginForType->Load();
    }

    void _DidRegisterPlugins(const PlugNotice::DidRegisterPlugins& n)
    {
        // Erase the entries in _registry which have a null function, since
        // newly-registered plugins may provide a valid function for these
        // types. Note that we retain entries which have a valid function.
        _RWMutex::scoped_lock lock(_mutex, /* write = */ true);
        _Registry::iterator itr = _registry.begin(),
            end = _registry.end();
        while (itr != end) {
            if (!itr->second) {
                itr = _registry.erase(itr);
                end = _registry.end();
                continue;
            }
            itr++;
        }
    }

    bool _FindFunctionForType(
        const TfType& type,
        UsdGeomPointInstancerExtentOverrideFunction* fn) const
    {
        _RWMutex::scoped_lock lock(_mutex, /* write = */ false);
        return TfMapLookup(_registry, type, fn);
    }

    // Find the function for \p type, loading its plugin if it supplies one.
    // Returns true if \p type has an entry in the registry, which holds a
    // null function if none was found; that is cached to avoid looking it up
    // again.
    bool _FindOrLoadFunctionForType(
        const TfType& type,
        UsdGeomPointInstancerExtentOverrideFunction* fn)
    {
        if (_FindFunctionForType(type, fn)) {
            return true;
        }

        if (_LoadPluginForType(type)) {
            // If we loaded the plugin for this type, a new function may
            // have been registered so look again.
            if (_FindFunctionForType(type, fn)) {
                return true;
            }
        }

        _RWMutex::scoped_lock lock(_mutex, /* write = */ true);
        *fn = _registry.emplace(type, nullptr).first->second;
        return true;
    }

private:
    using _RWMutex = tbb::queuing_rw_mutex;
    mutable _RWMutex _mutex;

    using _Registry =
        std::unordered_map<TfType,
                           UsdGeomPointInstancerExtentOverrideFunction,
                           TfHash>;
    _Registry _registry;

    std::atomic<bool> _initialized;
};

}

TF_INSTANTIATE_SINGLETON(_ExtentOverrideRegistry);

void
UsdGeomRegisterPointInstancerExtentOverride(
    const TfType& apiSchemaType,
    const UsdGeomPointInstancerExtentOverrideFunction& fn)
{
    _ExtentOverrideRegistry::GetInstance().Register(apiSchemaType, fn);
}

bool
UsdGeomPointInstancer::_ComputeExtentFromOverrides(
    const VtIntArray& protoIndices,
    const std::vector<bool>& mask,
    const SdfPathVector& protoPaths,
    const VtMatrix4dArray& instanceTransforms,
    UsdTimeCode time,
    UsdTimeCode baseTime,
    const GfMatrix4d* transform,
    std::vector<bool>* protoHandled,
    GfRange3d* range) const
{
    TRACE_FUNCTION();

    protoHandled->assign(protoPaths.size(), false);

    const std::vector<UsdGeomPointInstancerExtentOverrideFunction> fns =
        _ExtentOverrideRegistry::GetInstance().GetExtentOverrideFunctions(
            GetPrim());
    if (fns.empty()) {
        return false;
    }

    // Prototypes that have at least one unmasked instance.
    std::vector<bool> protoUsed(protoPaths.size(), false);
    for (size_t i = 0; i < protoIndices.size(); ++i) {
        if (mask.empty() || mask[i]) {
            protoUsed[protoIndices[i]] = true;
        }
    }

    // Offer each prototype to every function. The ranges from all the
    // functions that handle a prototype are unioned.
    UsdStageWeakPtr stage = GetPrim().GetStage();
    bool handledAny = false;
    for (size_t protoId = 0; protoId < protoPaths.size(); ++protoId) {
        if (!protoUsed[protoId]) {
            continue;
        }

        const UsdPrim protoPrim = stage->GetPrimAtPath(protoPaths[protoId]);
        for (const UsdGeomPointInstancerExtentOverrideFunction& fn : fns) {
            GfRange3d protoRange;
            if (fn(*this, protoPrim, static_cast<int>(protoId), protoIndices,
                   mask, instanceTransforms, time, baseTime, transform,
                   &protoRange)) {
                (*protoHandled)[protoId] = true;
                range->UnionWith(protoRange);
                handledAny = true;
            }
        }
    }
    return handledAny;
}

PXR_NAMESPACE_CLOSE_SCOPE
