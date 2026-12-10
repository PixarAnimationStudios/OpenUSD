//
// Copyright 2024 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//

#include "pxr/usdValidation/usdValidation/registry.h"
#include "pxr/usdValidation/usdValidation/notice.h"

#include "pxr/base/plug/plugin.h"
#include "pxr/base/plug/registry.h"
#include "pxr/base/tf/instantiateSingleton.h"
#include "pxr/base/tf/registryManager.h"
#include "pxr/base/tf/token.h"
#include "pxr/usd/usd/schemaRegistry.h"

#include <algorithm>
#include <memory>
#include <type_traits>
#include <unordered_set>
#include <utility>

PXR_NAMESPACE_OPEN_SCOPE

TF_INSTANTIATE_SINGLETON(UsdValidationRegistry);

TF_DEFINE_PRIVATE_TOKENS(
    _tokens,
    ((PluginValidatorsKey, "Validators"))
    ((Keywords, "keywords"))((Doc, "doc"))
    ((SchemaTypes, "schemaTypes"))
    ((IsTimeDependent, "isTimeDependent"))
    ((IsSuite, "isSuite"))
    ((PluginValidatorNameDelimiter, ":")));

UsdValidationRegistry::UsdValidationRegistry()
{
    // GetAllPlugins() may register plugins for the first time and send
    // PlugNotice::DidRegisterPlugins on this thread, re-entering
    // _DidRegisterPlugins, whose notice listeners may call GetInstance().
    // That only succeeds on this thread after SetInstanceConstructed().
    TfSingleton<UsdValidationRegistry>::SetInstanceConstructed(*this);

    // Listen for plugin registration before taking the snapshot of all
    // plugins, so a plugin registered while the registry initializes is seen
    // by the snapshot, the listener, or both; _PopulateMetadataFromPlugInfo
    // skips plugins it has already seen.
    TfNotice::Register(TfCreateWeakPtr(this),
                       &UsdValidationRegistry::_DidRegisterPlugins);
    _PopulateMetadataFromPlugInfo(PlugRegistry::GetInstance().GetAllPlugins());

    // Subscribe to TF_REGISTRY_FUNCTIONs after parsing plugInfo, as they
    // register validators whose metadata must already be present.
    TfRegistryManager::GetInstance().SubscribeTo<UsdValidationRegistry>();

    _initialized = true;
}

// Helper to return a TfTokenVector from a json string array
static TfTokenVector
_FillTokenVector(const JsValue &value)
{
    TfTokenVector tokens;
    const auto arr = value.GetArrayOf<std::string>();
    tokens.reserve(arr.size());
    for (const auto &a : arr) {
        tokens.emplace_back(a);
    }
    return tokens;
}

// schemaTypes metadata may name a schema by its TfType name (UsdGeomSphere) or
// by its schema identifier (Sphere). Returns the TfType name, which is used as
// the canonical key for schema types. If \p schemaType does not name a known
// schema type, it is returned unchanged.
static TfToken
_GetCanonicalSchemaTypeName(const TfToken &schemaType)
{
    const TfType type = UsdSchemaRegistry::GetTypeFromName(schemaType);
    return type ? TfToken(type.GetTypeName()) : schemaType;
}

// Helper to return common keywords associated with all validators in plugInfo
static TfTokenVector
_ParseStringArrayValue(const JsObject &object, const TfToken &token,
                       const TfToken &validatorName = TfToken())
{
    const std::string &errorStrTemplate
        = "Expected array of strings for " + token.GetString() + " metadata";
    const std::string &errorStr = validatorName.IsEmpty()
        ? errorStrTemplate
        : errorStrTemplate + " for validator " + validatorName.GetString();
    if (const JsValue *const value = TfMapLookupPtr(object, token)) {
        if (!value->IsArrayOf<std::string>()) {
            TF_RUNTIME_ERROR("%s", errorStr.c_str());
            return TfTokenVector {};
        }
        return _FillTokenVector(*value);
    }
    return TfTokenVector {};
}

TfTokenVector
UsdValidationRegistry::_PopulateMetadataFromPlugInfo(
    const PlugPluginPtrVector &plugins)
{
    auto _GetKey
        = [](const JsObject &dict, const std::string &key, JsObject *value) {
              const JsObject::const_iterator i = dict.find(key);
              if (i != dict.end() && i->second.IsObject()) {
                  *value = i->second.GetJsObject();
                  return true;
              }
              return false;
          };

    // Parse without holding _mutex, so that parsing errors are not posted
    // under the lock. Every plugin with a Validators dict is recorded, even
    // when none of its entries parse, so that it is skipped if seen again.
    struct _PluginMetadata {
        TfToken pluginName;
        std::vector<UsdValidationValidatorMetadata> metadata;
    };
    std::vector<_PluginMetadata> parsedPlugins;

    for (const PlugPluginPtr &plugin : plugins) {
        JsObject validators;
        const JsObject &plugMetadata = plugin->GetMetadata();

        // No Validators in plugInfo, continue
        if (!_GetKey(plugMetadata, _tokens->PluginValidatorsKey, &validators)) {
            continue;
        }

        const TfTokenVector keywords
            = _ParseStringArrayValue(validators, _tokens->Keywords);

        const TfToken pluginName = TfToken(plugin->GetName());
        std::vector<UsdValidationValidatorMetadata> &pluginMetadata
            = parsedPlugins.emplace_back(_PluginMetadata { pluginName, {} })
                  .metadata;
        // Parse all validator names and respective plugMetadata
        for (const auto &validatorEntry : validators) {
            // Skip keywords, move to validator entries
            if (validatorEntry.first == _tokens->Keywords) {
                continue;
            }
            const TfToken validatorName(validatorEntry.first);
            JsObject validatorDict;
            if (!_GetKey(validators, validatorName, &validatorDict)) {
                TF_RUNTIME_ERROR("Expected dict for validator '%s'",
                                 validatorName.GetText());
                continue;
            }

            const JsValue *const doc
                = TfMapLookupPtr(validatorDict, _tokens->Doc);
            if (!doc || !doc->IsString() || doc->GetString().empty()) {
                TF_RUNTIME_ERROR("Missing or invalid or empty doc string "
                                 "metadata for '%s' validator",
                                 validatorName.GetText());
                continue;
            }

            UsdValidationValidatorMetadata metadata;

            metadata.pluginPtr = plugin;
            // prefix pluginName to validatorName to make these plugin
            // validator's metadata.name unique
            metadata.name
                = TfToken(pluginName.GetString()
                          + _tokens->PluginValidatorNameDelimiter.GetString()
                          + validatorName.GetString());

            metadata.doc = doc->GetString();

            metadata.schemaTypes = _ParseStringArrayValue(
                validatorDict, _tokens->SchemaTypes, metadata.name);

            metadata.keywords = keywords;
            const TfTokenVector &localKeywords = _ParseStringArrayValue(
                validatorDict, _tokens->Keywords, metadata.name);
            metadata.keywords.reserve(metadata.keywords.size()
                                      + localKeywords.size());
            metadata.keywords.insert(metadata.keywords.end(),
                                     localKeywords.begin(),
                                     localKeywords.end());

            if (const JsValue *const isTimeDependent
                = TfMapLookupPtr(validatorDict, _tokens->IsTimeDependent)) {
                if (!isTimeDependent->IsBool()) {
                    TF_RUNTIME_ERROR("Expected bool for isTimeDependent for "
                                     "validator '%s'",
                                     metadata.name.GetText());
                } else {
                    metadata.isTimeDependent = isTimeDependent->GetBool();
                }
            } else {
                metadata.isTimeDependent = false;
            }

            if (const JsValue *const isSuite
                = TfMapLookupPtr(validatorDict, _tokens->IsSuite)) {
                if (!isSuite->IsBool()) {
                    TF_RUNTIME_ERROR("Expected bool for isSuite for validator "
                                     "'%s'",
                                     metadata.name.GetText());
                } else {
                    metadata.isSuite = isSuite->GetBool();
                }
            } else {
                metadata.isSuite = false;
            }

            // A suite is expanded into its contained validators when
            // validating, so only their schemaTypes are used. Skip a suite
            // which provides schemaTypes, as it can never be registered.
            if (metadata.isSuite && !metadata.schemaTypes.empty()) {
                TF_RUNTIME_ERROR("Cannot provide schemaTypes metadata for "
                                 "validator suite '%s'; provide it on the "
                                 "contained validators instead.",
                                 metadata.name.GetText());
                continue;
            }

            pluginMetadata.push_back(std::move(metadata));
        }
    }

    // Validator names whose plugInfo metadata was dropped because the name
    // was already taken, paired with the plugin declaring them. Errors are
    // posted after releasing _mutex.
    std::vector<std::pair<TfToken, TfToken>> collisions;
    TfTokenVector addedValidatorNames;
    {
        std::unique_lock lock(_mutex);
        for (_PluginMetadata &parsed : parsedPlugins) {
            // A plugin may be delivered more than once, by the initial parse
            // and by a DidRegisterPlugins notice; only the first is used.
            const auto [itr, inserted]
                = _pluginNameToValidatorNames.try_emplace(parsed.pluginName);
            if (!inserted) {
                continue;
            }
            TfTokenVector &pluginValidatorNames = itr->second;
            for (const UsdValidationValidatorMetadata &metadata :
                 parsed.metadata) {
                if (!_AddValidatorMetadata(metadata)) {
                    collisions.emplace_back(metadata.name, parsed.pluginName);
                    continue;
                }
                pluginValidatorNames.push_back(metadata.name);
                addedValidatorNames.push_back(metadata.name);
            }
        }
    }

    for (const auto &[validatorName, pluginName] : collisions) {
        TF_CODING_ERROR("Ignoring validator metadata for '%s' from plugin "
                        "'%s': a validator or suite with this name is already "
                        "registered (for example by RegisterValidator using "
                        "the plugin's namespace).",
                        validatorName.GetText(), pluginName.GetText());
    }

    return addedValidatorNames;
}

void
UsdValidationRegistry::_DidRegisterPlugins(
    const PlugNotice::DidRegisterPlugins &notice)
{
    TfTokenVector validatorNames
        = _PopulateMetadataFromPlugInfo(notice.GetNewPlugins());

    // Skip the notice for metadata added during registry initialization,
    // either re-entrantly from the constructor's GetAllPlugins() or by
    // another thread. If _initialized is still false here, the metadata was
    // added before the constructor finished, and so before GetInstance()
    // returns on any other thread. Checking after parsing, with sequentially
    // consistent ordering, ensures every added name is either present when
    // clients can first query the registry or reported by the notice.
    if (!validatorNames.empty() && _initialized) {
        UsdValidationNotice::DidRegisterPluginValidatorMetadata(
            std::move(validatorNames)).Send();
    }
}

void
UsdValidationRegistry::RegisterPluginValidator(
    const TfToken &validatorName, const UsdValidateLayerTaskFn &layerTaskFn,
    std::vector<UsdValidationFixer> fixers)
{
    _RegisterPluginValidator<UsdValidateLayerTaskFn>(
        validatorName, layerTaskFn, fixers);
}

void
UsdValidationRegistry::RegisterPluginValidator(
    const TfToken &validatorName, const UsdValidateStageTaskFn &stageTaskFn,
    std::vector<UsdValidationFixer> fixers)
{
    _RegisterPluginValidator<UsdValidateStageTaskFn>(
        validatorName, stageTaskFn, fixers);
}

void
UsdValidationRegistry::RegisterPluginValidator(
    const TfToken &validatorName, const UsdValidatePrimTaskFn &primTaskFn,
    std::vector<UsdValidationFixer> fixers)
{
    _RegisterPluginValidator<UsdValidatePrimTaskFn>(
        validatorName, primTaskFn, fixers);
}

template <typename ValidateTaskFn>
void
UsdValidationRegistry::_RegisterPluginValidator(
    const TfToken &validatorName, const ValidateTaskFn &taskFn,
    std::vector<UsdValidationFixer> fixers)
{
    static_assert(std::is_same_v<ValidateTaskFn, UsdValidateLayerTaskFn>
                      || std::is_same_v<ValidateTaskFn, UsdValidateStageTaskFn>
                      || std::is_same_v<ValidateTaskFn, UsdValidatePrimTaskFn>,
                  "template parameter must be UsdValidateLayerTaskFn,"
                  "UsdValidateStageTaskFn, or UsdValidatePrimTaskFn");

    UsdValidationValidatorMetadata metadata;
    if (!GetValidatorMetadata(validatorName, &metadata)) {
        // if this validatorName is from a plugin, which it should be since
        // this API is only for registering validators which are defined
        // in plugInfo, then we should have parsed its metadata already,
        // and if it's not found that means it's not coming from a plugInfo,
        // so bail out.
        TF_CODING_ERROR(
            "Validator metadata missing for '%s', validator registered "
            "using this API must be defined in the plugInfo.json",
            validatorName.GetText());
        return;
    }

    _RegisterValidator(
        metadata, taskFn, fixers, /* addMetadata */ false);
}

void
UsdValidationRegistry::RegisterValidator(
    const UsdValidationValidatorMetadata &metadata,
    const UsdValidateLayerTaskFn &layerTaskFn,
    std::vector<UsdValidationFixer> fixers)
{
    _RegisterValidator(metadata, layerTaskFn, fixers);
}

void
UsdValidationRegistry::RegisterValidator(
    const UsdValidationValidatorMetadata &metadata,
    const UsdValidateStageTaskFn &stageTaskFn,
    std::vector<UsdValidationFixer> fixers)
{
    _RegisterValidator(metadata, stageTaskFn, fixers);
}

void
UsdValidationRegistry::RegisterValidator(
    const UsdValidationValidatorMetadata &metadata,
    const UsdValidatePrimTaskFn &primTaskFn,
    std::vector<UsdValidationFixer> fixers)
{
    _RegisterValidator(metadata, primTaskFn, fixers);
}

template <typename ValidateTaskFn>
void
UsdValidationRegistry::_RegisterValidator(
    const UsdValidationValidatorMetadata &metadata,
    const ValidateTaskFn &taskFn, std::vector<UsdValidationFixer> fixers,
    bool addMetadata)
{
    static_assert(std::is_same_v<ValidateTaskFn, UsdValidateLayerTaskFn>
                      || std::is_same_v<ValidateTaskFn, UsdValidateStageTaskFn>
                      || std::is_same_v<ValidateTaskFn, UsdValidatePrimTaskFn>,
                  "template parameter must be UsdValidateLayerTaskFn,"
                  "UsdValidateStageTaskFn, or UsdValidatePrimTaskFn");

    static constexpr bool isPrimTaskFn
        = std::is_same<ValidateTaskFn, UsdValidatePrimTaskFn>::value;
    if (!_CheckMetadata(metadata, isPrimTaskFn)) {
        return;
    }

    // newValidator will be used to send notice after the lock is released on a
    // successful registration, to avoid sending notice while holding the unique
    // lock on the registry mutex.
    const UsdValidationValidator *newValidator = nullptr;
    {
        // Lock for writing validators.
        std::unique_lock lock(_mutex);
        if (_validators.find(metadata.name) != _validators.end()) {
            TF_CODING_ERROR("Validator '%s' already registered with the "
                            "UsdValidationRegistry",
                            metadata.name.GetText());
            return;
        }

        // Note in case validator metadata needs to be added and there is
        // contention only the first validator's (which is being added)
        // metadata will be added.
        if (addMetadata) {
            // Following call to _AddValidatorMetadata is protected by the lock
            // above.
            if (!_AddValidatorMetadata(metadata)) {
                TF_CODING_ERROR(
                    "Metadata already added for a UsdValidationValidatorSuite "
                    "with the same name '%s'.",
                    metadata.name.GetText());
                return;
            }
        }

        std::unique_ptr<UsdValidationValidator> validator
            = std::make_unique<UsdValidationValidator>(
                metadata, taskFn, fixers);
        auto [validatorItr, inserted] =
            _validators.emplace(metadata.name, std::move(validator));
        if (inserted) {
            newValidator = validatorItr->second.get();
        } else {
            TF_CODING_ERROR(
                "Validator with name '%s' already exists, failed to register "
                "it again.",
                metadata.name.GetText());
        }
    }

    // Since lock is released, it's safe to send notice now, with internal lock
    // held by the notice system on a call from Send().
    // Notice only needs to be sent for validator which are registered
    // dynamically, outside the plugin registration process. addMetadata is used 
    // to determine this, since for plugin registered validators, their metadata
    // is already added during plugin metadata parsing, and for dynamic
    // registration of validators, metadata needs to be added at the time of
    // registration, so if addMetadata is true, that means this validator is
    // dynamically registered.
    if (newValidator && addMetadata) {
        UsdValidationNotice::DidRegisterValidator(newValidator).Send();
    }
}

bool
UsdValidationRegistry::HasValidator(const TfToken &validatorName) const
{
    std::shared_lock lock(_mutex);
    return _validators.find(validatorName) != _validators.end();
}

std::vector<const UsdValidationValidator *>
UsdValidationRegistry::GetOrLoadAllValidators()
{
    const TfTokenVector &validatorNames = [&]() {
        TfTokenVector result;
        std::shared_lock lock(_mutex);
        result.reserve(_validatorNameToMetadata.size());

        // Ensure _validatorNameToMetadata is accessed as a const; This will
        // ensure multiple threads can safely read from
        // _validatorNameToMetadata without risking data races, as const
        // begin / end overloads will be invoked below.
        for (const auto &entry : std::as_const(_validatorNameToMetadata)) {
            if (!entry.second.isSuite) {
                result.push_back(entry.first);
            }
        }
        return result;
    }();

    return GetOrLoadValidatorsByName(validatorNames);
}

const UsdValidationValidator *
UsdValidationRegistry::GetOrLoadValidatorByName(const TfToken &validatorName)
{
    auto _GetValidator
        = [&](const TfToken &name) -> const UsdValidationValidator * {
        std::shared_lock lock(_mutex);
        // Ensure _validators is accessed as a const; This will ensure
        // multiple threads can safely read from _validators without risking
        // data races, as const find overload will be invoked below.
        const auto &validatorItr = std::as_const(_validators).find(name);
        if (validatorItr != _validators.cend()) {
            return validatorItr->second.get();
        }
        return nullptr;
    };

    if (const UsdValidationValidator *const validator
        = _GetValidator(validatorName)) {
        return validator;
    }

    UsdValidationValidatorMetadata metadata;
    if (!GetValidatorMetadata(validatorName, &metadata)) {
        // No validatorMetadata found corresponding to this validatorName
        return nullptr;
    }

    // If metadata was found but validator was not found / loaded, that implies
    // this validator must be plugin provided.
    TF_VERIFY(metadata.pluginPtr);

    if (metadata.pluginPtr->Load()) {
        // Plugin was loaded, lets look again.
        return _GetValidator(validatorName);
    }

    return nullptr;
}

std::vector<const UsdValidationValidator *>
UsdValidationRegistry::GetOrLoadValidatorsByName(
    const TfTokenVector &validatorNames)
{
    std::vector<const UsdValidationValidator *> validators;
    validators.reserve(validatorNames.size());

    for (const TfToken &validatorName : validatorNames) {
        const UsdValidationValidator *validator
            = GetOrLoadValidatorByName(validatorName);
        // If validator is nullptr, that means the validatorName was not found
        // in the registry and it failed to register, in which case appropriate
        // coding error would have been reported.
        if (validator) {
            validators.push_back(validator);
        }
    }
    return validators;
}

void
UsdValidationRegistry::RegisterPluginValidatorSuite(
    const TfToken &suiteName,
    const std::vector<const UsdValidationValidator *> &containedValidators)
{
    UsdValidationValidatorMetadata metadata;
    if (!GetValidatorMetadata(suiteName, &metadata)) {
        // if this suiteName is from a plugin, which it should be since
        // this API is only for registering validators which are defined
        // in plugInfo, then we should have parsed its metadata already,
        // and if it's not found that means it's not coming from a plugInfo,
        // so bail out.
        TF_CODING_ERROR(
            "Validator Suite metadata missing for '%s', validator registered "
            "using this API must be defined in the plugInfo.json",
            suiteName.GetText());
        return;
    }
    _RegisterValidatorSuite(metadata, containedValidators,
                            /* addMetadata */ false);
}

void
UsdValidationRegistry::RegisterValidatorSuite(
    const UsdValidationValidatorMetadata &metadata,
    const std::vector<const UsdValidationValidator *> &containedValidators)
{
    _RegisterValidatorSuite(metadata, containedValidators);
}

void
UsdValidationRegistry::_RegisterValidatorSuite(
    const UsdValidationValidatorMetadata &metadata,
    const std::vector<const UsdValidationValidator *> &containedValidators,
    bool addMetadata)
{
    if (!_CheckMetadata(metadata, /* checkForPrimTask */ false,
                        /* expectSuite */ true)) {
        return;
    }

    // Contained validators are dereferenced when a validation context expands
    // the suite, so do not register a suite which contains an invalid one.
    for (const UsdValidationValidator *const validator : containedValidators) {
        if (!validator) {
            TF_CODING_ERROR(
                "Validator Suite '%s' not registered, one of the contained "
                "validator is invalid.",
                metadata.name.GetText());
            return;
        }
    }

    // newValidatorSuite will be used to send notice after the lock is released
    // on a successful registration, to avoid sending notice while holding the
    // unique lock on the registry mutex.
    const UsdValidationValidatorSuite *newValidatorSuite = nullptr;
    {
        // Lock for writing validatorSuites
        std::unique_lock lock(_mutex);
        if (_validatorSuites.find(metadata.name) != _validatorSuites.end()) {
            TF_CODING_ERROR("ValidatorSuite '%s' already registered with the "
                            "UsdValidationRegistry",
                            metadata.name.GetText());
            return;
        }

        // Note in case validator metadata needs to be added and there is
        // contention, only the first validator's (which is being added)
        // metadata will be added.
        if (addMetadata) {
            // Following call to _AddValidatorMetadata is protected by the lock
            // above.
            if (!_AddValidatorMetadata(metadata)) {
                TF_CODING_ERROR(
                    "Metadata already added for a UsdValidationValidator with "
                    "the same name '%s'.",
                    metadata.name.GetText());
                return;
            }
        }

        std::unique_ptr<UsdValidationValidatorSuite> validatorSuite
            = std::make_unique<UsdValidationValidatorSuite>(
                metadata, containedValidators);
        auto [validatorSuiteItr, inserted] = _validatorSuites.emplace(
            metadata.name, std::move(validatorSuite));
        if (inserted) {
            newValidatorSuite = validatorSuiteItr->second.get();
        } else {
            TF_CODING_ERROR(
                "Suite with name '%s' already exists, failed to register it "
                "again.",
                metadata.name.GetText());
        }
    }

    // Since lock is released, it's safe to send notice now, with internal lock
    // held by the notice system on a call from Send().
    // Notice only needs to be sent for validator suites which are registered
    // dynamically, outside the plugin registration process. addMetadata is used
    // to determine this, since for plugin registered validator suites, their 
    // metadata is already added during plugin metadata parsing, and for dynamic
    // registration of validator suites, metadata needs to be added at the time
    // of registration, so if addMetadata is true, that means this validator
    // suite is dynamically registered.
    if (newValidatorSuite && addMetadata) {
        UsdValidationNotice::DidRegisterValidatorSuite(
            newValidatorSuite).Send();
    }
}

bool
UsdValidationRegistry::HasValidatorSuite(const TfToken &suiteName) const
{
    std::shared_lock lock(_mutex);
    return _validatorSuites.find(suiteName) != _validatorSuites.end();
}

std::vector<const UsdValidationValidatorSuite *>
UsdValidationRegistry::GetOrLoadAllValidatorSuites()
{

    const TfTokenVector suiteNames = [&]() {
        TfTokenVector result;
        std::shared_lock lock(_mutex);
        result.reserve(_validatorNameToMetadata.size());
        // Ensure _validatorNameToMetadata is accessed as a const; This will
        // ensure multiple threads can safely read from
        // _validatorNameToMetadata without risking data races, as const
        // begin / end overloads will be invoked below.
        for (const auto &entry : std::as_const(_validatorNameToMetadata)) {
            if (entry.second.isSuite) {
                result.push_back(entry.first);
            }
        }
        return result;
    }();

    std::vector<const UsdValidationValidatorSuite *> suites;
    suites.reserve(suiteNames.size());
    for (const auto &suiteName : suiteNames) {
        const UsdValidationValidatorSuite *suite
            = GetOrLoadValidatorSuiteByName(suiteName);
        if (suite) {
            suites.push_back(suite);
        }
    }
    return suites;
}

const UsdValidationValidatorSuite *
UsdValidationRegistry::GetOrLoadValidatorSuiteByName(const TfToken &suiteName)
{
    auto _GetValidatorSuite
        = [&](const TfToken &name) -> const UsdValidationValidatorSuite * {
        std::shared_lock lock(_mutex);
        // Ensure _validatorSuites is accessed as a const; This will ensure
        // multiple threads can safely read from _validatorSuites without
        // risking data races, as const find overload will be invoked below.
        const auto &validatorSuiteItr
            = std::as_const(_validatorSuites).find(name);
        if (validatorSuiteItr != _validatorSuites.cend()) {
            return validatorSuiteItr->second.get();
        }
        return nullptr;
    };

    if (const UsdValidationValidatorSuite *const suite
        = _GetValidatorSuite(suiteName)) {
        return suite;
    }

    UsdValidationValidatorMetadata metadata;
    if (!GetValidatorMetadata(suiteName, &metadata)) {
        // No validatorMetadata found corresponding to this suiteName
        return nullptr;
    }

    // If metadata was found but suite was not found / loaded, that implies
    // this suite must be plugin provided.
    TF_VERIFY(metadata.pluginPtr);

    if (metadata.pluginPtr->Load()) {
        return _GetValidatorSuite(suiteName);
        // Plugin was loaded, lets look again.
    }

    return nullptr;
}

std::vector<const UsdValidationValidatorSuite *>
UsdValidationRegistry::GetOrLoadValidatorSuitesByName(
    const TfTokenVector &suiteNames)
{
    std::vector<const UsdValidationValidatorSuite *> suites;
    suites.reserve(suiteNames.size());

    for (const TfToken &suiteName : suiteNames) {
        const UsdValidationValidatorSuite *suite
            = GetOrLoadValidatorSuiteByName(suiteName);
        // if suite is nullptr, that means suiteName was not found in the
        // registry and it failed to register, in which case appropriate coding
        // error would have been reported.
        if (suite) {
            suites.push_back(suite);
        }
    }
    return suites;
}

bool
UsdValidationRegistry::GetValidatorMetadata(
    const TfToken &name, UsdValidationValidatorMetadata *metadata) const
{
    std::shared_lock lock(_mutex);
    const auto &validatorNameToMetadataItr
        = _validatorNameToMetadata.find(name);
    if (validatorNameToMetadataItr == _validatorNameToMetadata.end()) {
        return false;
    }
    *metadata = validatorNameToMetadataItr->second;
    return true;
}

UsdValidationValidatorMetadataVector
UsdValidationRegistry::GetAllValidatorMetadata() const
{
    UsdValidationValidatorMetadataVector result;
    std::shared_lock lock(_mutex);
    result.reserve(_validatorNameToMetadata.size());
    for (const auto &entry : _validatorNameToMetadata) {
        result.push_back(entry.second);
    }
    return result;
}

UsdValidationValidatorMetadataVector
UsdValidationRegistry::GetValidatorMetadataForPlugin(
    const TfToken &pluginName) const
{
    return GetValidatorMetadataForPlugins({ pluginName });
}

UsdValidationValidatorMetadataVector
UsdValidationRegistry::GetValidatorMetadataForKeyword(
    const TfToken &keyword) const
{
    return GetValidatorMetadataForKeywords({ keyword });
}

UsdValidationValidatorMetadataVector
UsdValidationRegistry::GetValidatorMetadataForSchemaType(
    const TfToken &schemaType) const
{
    return GetValidatorMetadataForSchemaTypes({ schemaType });
}

UsdValidationValidatorMetadataVector
UsdValidationRegistry::GetValidatorMetadataForPlugins(
    const TfTokenVector &pluginNames) const
{
    // _pluginNameToValidatorNames and _validatorNameToMetadata are updated as
    // plugins and validators are registered, so hold a shared lock on _mutex.
    std::shared_lock lock(_mutex);
    return _GetValidatorMetadataForToken(_pluginNameToValidatorNames,
                                         pluginNames);
}

UsdValidationValidatorMetadataVector
UsdValidationRegistry::GetValidatorMetadataForKeywords(
    const TfTokenVector &keywords) const
{
    std::shared_lock lock(_mutex);
    return _GetValidatorMetadataForToken(_keywordToValidatorNames, keywords);
}

UsdValidationValidatorMetadataVector
UsdValidationRegistry::GetValidatorMetadataForSchemaTypes(
    const TfTokenVector &schemaTypes) const
{
    // Clients may query by TfType name or schema identifier, so look up by
    // the same canonical names used to key _schemaTypeToValidatorNames.
    const TfTokenVector canonicalizedSchemaTypes = [&]() {
        TfTokenVector result;
        result.reserve(schemaTypes.size());
        for (const TfToken &schemaType : schemaTypes) {
            result.push_back(_GetCanonicalSchemaTypeName(schemaType));
        }
        return result;
    }();

    std::shared_lock lock(_mutex);
    return _GetValidatorMetadataForToken(_schemaTypeToValidatorNames,
                                         canonicalizedSchemaTypes);
}

UsdValidationValidatorMetadataVector
UsdValidationRegistry::_GetValidatorMetadataForToken(
    const _TokenToValidatorNamesMap &tokenToValidatorNames,
    const TfTokenVector &tokens) const
{
    // Callers hold a shared lock on _mutex.
 
    // A validator may be found through more than one of the tokens, or more
    // than once through one token, so only add its metadata the first time it
    // is found.
    UsdValidationValidatorMetadataVector result;
    std::unordered_set<TfToken, TfToken::HashFunctor> addedValidatorNames;
    for (const TfToken &token : tokens) {
        const auto &itr = tokenToValidatorNames.find(token);
        if (itr == tokenToValidatorNames.end()) {
            continue;
        }
        for (const TfToken &validatorName : itr->second) {
            if (!addedValidatorNames.insert(validatorName).second) {
                continue;
            }
            // If we have a validatorName in tokenToValidatorNames, we
            // must have a validatorMetadata for this validatorName, because
            // that's how these are added in _AddValidatorMetadata
            const auto &nameToMetadataItr
                = _validatorNameToMetadata.find(validatorName);
            TF_VERIFY(nameToMetadataItr != _validatorNameToMetadata.end());
            result.push_back(nameToMetadataItr->second);
        }
    }
    return result;
}

bool
UsdValidationRegistry::_AddValidatorMetadata(
    const UsdValidationValidatorMetadata &metadata)
{
    const bool didAddValidatorMetadata = [&]() {
        return _validatorNameToMetadata.emplace(metadata.name, metadata).second;
    }();

    if (didAddValidatorMetadata) {
        // Callers are required to hold a lock on `_mutex`, so
        // _schemaTypeToValidatorNames and _keywordToValidatorNames are
        // protected here.
        //
        // schemaTypes are keyed by their canonical TfType name. Entries
        // naming the same schema collapse to a single key; a linear find
        // suffices as schemaTypes lists are small.
        // Entries that do not resolve are kept under their authored name, so
        // they can still be queried, but no context will match them to a prim.
        TfTokenVector schemaTypes;
        schemaTypes.reserve(metadata.schemaTypes.size());
        for (const TfToken &schemaType : metadata.schemaTypes) {
            const TfType type = UsdSchemaRegistry::GetTypeFromName(schemaType);
            if (!type) {
                TF_WARN("schemaType '%s' for validator '%s' is not a known "
                        "schema TfType name or schema identifier.",
                        schemaType.GetText(), metadata.name.GetText());
            }
            const TfToken canonicalName
                = type ? TfToken(type.GetTypeName()) : schemaType;
            if (std::find(schemaTypes.begin(), schemaTypes.end(),
                          canonicalName) == schemaTypes.end()) {
                schemaTypes.push_back(canonicalName);
            }
        }
        _UpdateValidatorNamesMappings(_schemaTypeToValidatorNames,
                                      metadata.name, schemaTypes);
        _UpdateValidatorNamesMappings(_keywordToValidatorNames, metadata.name,
                                      metadata.keywords);
    }
    return didAddValidatorMetadata;
}

/* static */
bool
UsdValidationRegistry::_CheckMetadata(
    const UsdValidationValidatorMetadata &metadata, bool checkForPrimTask,
    bool expectSuite)
{
    // return false if we are trying to register a suite which is associated
    // with schemaTypes. A suite is expanded into its contained validators when
    // validating, so only their schemaTypes are used.
    if (expectSuite && !metadata.schemaTypes.empty()) {
        TF_CODING_ERROR(
            "Invalid metadata for ('%s') validator suite. Cannot provide "
            "schemaTypes metadata for a validator suite; provide it on the "
            "contained validators instead.",
            metadata.name.GetText());
        return false;
    }

    // return false if we are trying to register a validator which is
    // associated with schemaTypes, and testing task is not
    // UsdValidatePrimTaskFn!
    if (!checkForPrimTask && !metadata.schemaTypes.empty()) {
        TF_CODING_ERROR(
            "Invalid metadata for ('%s') validator. Can not provide "
            "schemaTypes metadata when registering a "
            "UsdValidateLayerTaskFn or UsdValidateStageTaskFn validator.",
            metadata.name.GetText());
        return false;
    }

    // Return false if isSuite metadata is set, but we are dealing with a
    // UsdValidationValidator, similarly returns false if isSuite metadata is
    // not set, but we are dealing with a UsdValidationValidatorSuite.
    if (metadata.isSuite != expectSuite) {
        TF_CODING_ERROR(
            "Invalid metadata for '%s' validator. Incompatible isSuite "
            "metadata set. Expected '%d', but '%d' provided.",
            metadata.name.GetText(), expectSuite, metadata.isSuite);
        return false;
    }

    // return false if we are trying to register a timeDependent validator which
    // is not a UsdValidatePrimTaskFn!
    if (!checkForPrimTask && metadata.isTimeDependent) {
        TF_CODING_ERROR(
            "Invalid metadata for ('%s') validator. Cannot provide "
            "isTimeDependent metadata when registering a "
            "UsdValidateLayerTaskFn or UsdValidateStageTaskFn validator.",
            metadata.name.GetText());
        return false;
    }

    return true;
}

/* static */
void
UsdValidationRegistry::_UpdateValidatorNamesMappings(
    _TokenToValidatorNamesMap &tokenMap, const TfToken &validatorName,
    const TfTokenVector &tokens)
{
    for (const TfToken &token : tokens) {
        if (tokenMap.find(token) == tokenMap.end()) {
            tokenMap.emplace(token, TfTokenVector { validatorName });
        } else {
            // validatorName may already be in this vector, if \p tokens
            // contains the same token more than once, e.g. a keyword provided
            // both for all validators in a plugInfo and for this validator.
            // _GetValidatorMetadataForToken skips repeated validator names.
            tokenMap[token].push_back(validatorName);
        }
    }
}

PXR_NAMESPACE_CLOSE_SCOPE
