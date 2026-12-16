//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.

#ifndef EXT_RMANPKG_PLUGIN_RENDERMAN_PLUGIN_HD_PRMAN_BACK_PLATE_SCENE_INDEX_PLUGIN_H
#define EXT_RMANPKG_PLUGIN_RENDERMAN_PLUGIN_HD_PRMAN_BACK_PLATE_SCENE_INDEX_PLUGIN_H

#include "pxr/pxr.h"
#include "pxr/imaging/hd/version.h"
#include "pxr/imaging/hd/sceneIndexPlugin.h"

// There was no hdsi/version.h before this HD_API_VERSION.
#if HD_API_VERSION >= 58
#include "pxr/imaging/hdsi/version.h"
#endif

PXR_NAMESPACE_OPEN_SCOPE

class HdPrman_BackPlateSceneIndexPlugin : public HdSceneIndexPlugin
{
public:
    HdPrman_BackPlateSceneIndexPlugin();

protected:
    HdSceneIndexBaseRefPtr _AppendSceneIndex(
        const HdSceneIndexBaseRefPtr& inputScene,
        const HdContainerDataSourceHandle& inputArgs) override;

#if HD_API_VERSION >= 94
    bool _IsEnabled(
        const HdContainerDataSourceHandle &inputArgs) const override
        {
#if HDSI_API_VERSION >= 23
            return true;
#else
            return false;
#endif
        }
#endif
};

PXR_NAMESPACE_CLOSE_SCOPE

#endif // EXT_RMANPKG_PLUGIN_RENDERMAN_PLUGIN_HD_PRMAN_BACK_PLATE_SCENE_INDEX_PLUGIN_H