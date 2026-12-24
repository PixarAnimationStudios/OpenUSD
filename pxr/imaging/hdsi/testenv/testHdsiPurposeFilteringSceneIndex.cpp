//
// Copyright 2026 Pixar
//
// Licensed under the terms set forth in the LICENSE.txt file available at
// https://openusd.org/license.
//
#include <iostream>
#include <utility>

#include "pxr/imaging/hdsi/purposeFilteringSceneIndex.h"

#include "pxr/imaging/hd/purposeSchema.h"
#include "pxr/imaging/hd/retainedDataSource.h"
#include "pxr/imaging/hd/retainedSceneIndex.h"
#include "pxr/imaging/hd/sceneIndexCreateArgsSchema.h"
#include "pxr/imaging/hd/sceneIndexObserver.h"
#include "pxr/imaging/hd/tokens.h"

#include "pxr/base/tf/diagnostic.h"
#include "pxr/base/vt/array.h"

PXR_NAMESPACE_USING_DIRECTIVE

namespace {

// Records PrimsAdded entries forwarded by an observed scene index.
class _AddedRecordingObserver : public HdSceneIndexObserver
{
public:
    void PrimsAdded(
        const HdSceneIndexBase &,
        const AddedPrimEntries &entries) override
    {
        for (const AddedPrimEntry &entry : entries) {
            _addedEntries.push_back(entry);
        }
    }

    void PrimsDirtied(const HdSceneIndexBase &,
                      const DirtiedPrimEntries &entries) override
    {
        for (const DirtiedPrimEntry &entry : entries) {
            _dirtiedEntries.push_back(entry);
        }
    }

    // HdsiPurposeFilteringSceneIndex does not manufacture removed or renamed
    // entries, so we don't need to record them.
    void PrimsRemoved(const HdSceneIndexBase &,
                      const RemovedPrimEntries &) override {}
    void PrimsRenamed(const HdSceneIndexBase &,
                      const RenamedPrimEntries &) override {}


    // Returns recorded entries and clears the internal buffer.
    AddedPrimEntries TakeAddedEntries()
    {
        return std::exchange(_addedEntries, {});
    }

    DirtiedPrimEntries TakeDirtiedEntries()
    {
        return std::exchange(_dirtiedEntries, {});
    }

private:
    AddedPrimEntries _addedEntries;
    DirtiedPrimEntries _dirtiedEntries;
};

class _PrimDataSource : public HdContainerDataSource
{
public:
    HD_DECLARE_DATASOURCE(_PrimDataSource);

    TfTokenVector GetNames() override
    {
        return { HdPurposeSchemaTokens->purpose };
    }

    HdDataSourceBaseHandle Get(const TfToken &name) override
    {
        if (name == HdPurposeSchemaTokens->purpose) {
            return HdPurposeSchema::Builder()
                .SetPurpose(
                    HdRetainedTypedSampledDataSource<TfToken>::New(_purpose))
                .Build();
        }
        return nullptr;
    }

    void SetPurpose(const TfToken &purpose)
    {
        _purpose = purpose;
    }

private:
    _PrimDataSource(const TfToken &purpose)
        : _purpose(purpose) {}

    TfToken _purpose;
};
HD_DECLARE_DATASOURCE_HANDLES(_PrimDataSource);

class _ScopedLogger
{
public:
    _ScopedLogger(const std::string &message)
        : _message(message)
    {
        std::cout << "Starting \'" << message << "\'" << std::endl;
    }

    ~_ScopedLogger()
    {
        std::cout << "Done.\n" << std::endl;
    }
private:
    std::string _message;
};

#define TEST(X) \
    std::cout << "  " << #X << std::endl; \
    if (!(X)) { \
        std::cout << "  FAILED: " << #X << std::endl; \
        return -1; \
    }

} // anonymous namespace

int
main(const int argc, const char * const * const argv)
{
    std::cout << "STARTING testHdsiPurposeFilteringSceneIndex" << std::endl;

    // Seed the purpose filter to exclude "proxy" and "guide".
    // (this would typically be the configuration with a final frame renderer)
    const HdContainerDataSourceHandle inputArgs =
        HdSceneIndexCreateArgsSchema::Builder()
            .SetExcludedPurposesHint(
                HdRetainedTypedSampledDataSource<VtArray<TfToken>>::New(
                    VtArray<TfToken>{
                        HdRenderTagTokens->proxy,
                        HdRenderTagTokens->guide}))
            .Build();

    // Graph is simply: retainedSi -> purposeFilterSi
    HdRetainedSceneIndexRefPtr const retainedSi =
        HdRetainedSceneIndex::New();

    HdsiPurposeFilteringSceneIndexRefPtr const purposeFilterSi =
        HdsiPurposeFilteringSceneIndex::New(retainedSi, inputArgs);

    _AddedRecordingObserver observer;
    purposeFilterSi->AddObserver(HdSceneIndexObserverPtr(&observer));

    // -------------------------------------------------------------------------
    // 1) Add prims that cover each purpose category and one with no purpose.
    // -------------------------------------------------------------------------

    retainedSi->AddPrims({
        // geometry — not excluded; primType must be preserved.
        { SdfPath("/geo"),
        HdPrimTypeTokens->mesh,
        _PrimDataSource::New(HdRenderTagTokens->geometry) },
        // proxy — excluded; primType must be cleared.
        { SdfPath("/proxy"),
        HdPrimTypeTokens->mesh,
        _PrimDataSource::New(HdRenderTagTokens->proxy) },
        // guide — excluded; primType must be cleared.
        { SdfPath("/guide"),
        HdPrimTypeTokens->mesh,
        _PrimDataSource::New(HdRenderTagTokens->guide) },
        // render — not excluded; primType must be preserved.
        { SdfPath("/render"),
        HdPrimTypeTokens->mesh,
        _PrimDataSource::New(HdRenderTagTokens->render) },
        // no purpose — prims without a purpose data source are never pruned.
        { SdfPath("/nopurpose"),
        HdPrimTypeTokens->mesh,
        _PrimDataSource::New(TfToken()) },
    });

    auto findEntry =
        [](const HdSceneIndexObserver::AddedPrimEntries &addedEntries,
            const SdfPath &path) -> const HdSceneIndexObserver::AddedPrimEntry *
    {
        for (const auto &e : addedEntries) {
            if (e.primPath == path) {
                return &e;
            }
        }
        return nullptr;
    };
    
    {
       _ScopedLogger logger("1. Validate added notices.");

        const HdSceneIndexObserver::AddedPrimEntries addedEntries =
            observer.TakeAddedEntries();

        // All five prims must appear in the notification.
        // For excluded purposes, we don't filter out the notices; we only clear
        // the primType.
        TEST(addedEntries.size() == 5);

        // geometry — not excluded; primType preserved.
        {
            const auto *e = findEntry(addedEntries, SdfPath("/geo"));
            TEST(e != nullptr);
            TEST(e->primType == HdPrimTypeTokens->mesh);
        }

        // proxy — excluded; primType cleared.
        {
            const auto *e = findEntry(addedEntries, SdfPath("/proxy"));
            TEST(e != nullptr);
            TEST(e->primType.IsEmpty());
        }

        // guide — excluded; primType cleared.
        {
            const auto *e = findEntry(addedEntries, SdfPath("/guide"));
            TEST(e != nullptr);
            TEST(e->primType.IsEmpty());
        }

        // render — not excluded; primType preserved.
        {
            const auto *e = findEntry(addedEntries, SdfPath("/render"));
            TEST(e != nullptr);
            TEST(e->primType == HdPrimTypeTokens->mesh);
        }

        // no purpose — not pruned; primType preserved.
        {
            const auto *e = findEntry(addedEntries, SdfPath("/nopurpose"));
            TEST(e != nullptr);
            TEST(e->primType == HdPrimTypeTokens->mesh);
        }
    }

    // -------------------------------------------------------------------------
    // 2) Verify GetPrim reflects the primType of the added notices sent down.
    // -------------------------------------------------------------------------
    {
        _ScopedLogger logger("2. Validate GetPrim.");

        TEST(purposeFilterSi->GetPrim(SdfPath("/geo")).primType
            == HdPrimTypeTokens->mesh);
        TEST(purposeFilterSi->GetPrim(SdfPath("/proxy")).primType.IsEmpty());
        TEST(purposeFilterSi->GetPrim(SdfPath("/guide")).primType.IsEmpty());
        TEST(purposeFilterSi->GetPrim(SdfPath("/render")).primType
            == HdPrimTypeTokens->mesh);
        TEST(purposeFilterSi->GetPrim(SdfPath("/nopurpose")).primType
            == HdPrimTypeTokens->mesh);

        std::cout << "(2) : Success" << std::endl;
    }

    // -------------------------------------------------------------------------
    // 3) Switch to explicit mode by invoking SetPurposes. Accept only geometry.
    //    The added notice for /render was previously passed through as-is. 
    //    The "prune-only-on-add" semantics of the scene index means that we
    //    won't retroactively prune (resync) /render. So, there should be no
    //    added notice for /render.
    // -------------------------------------------------------------------------

    {
        _ScopedLogger logger("3. Switch to explicit mode.");
        purposeFilterSi->SetPurposes(
            VtArray<TfToken>{HdRenderTagTokens->geometry});

        const HdSceneIndexObserver::AddedPrimEntries addedEntries =
            observer.TakeAddedEntries();
        const HdSceneIndexObserver::DirtiedPrimEntries dirtiedEntries =
            observer.TakeDirtiedEntries();

        TEST(addedEntries.empty());
        TEST(dirtiedEntries.empty());

        // Verify that GetPrim is consistent in that /render's primType is not
        // empty (i.e. it is not pruned).
        TEST(purposeFilterSi->GetPrim(SdfPath("/render")).primType
            == HdPrimTypeTokens->mesh);
        std::cout << "(3) : Success" << std::endl;
    }

    //-------------------------------------------------------------------------
    // 4) Include "proxy" in the set of accepted purposes.
    // This should result in an added notice for /proxy, since it was pruned
    // before and is now included in the set of accepted purposes.
    // -------------------------------------------------------------------------

    {
        _ScopedLogger logger("4. Include proxy purpose.");
        purposeFilterSi->SetPurposes(
            VtArray<TfToken>{HdRenderTagTokens->geometry,
                             HdRenderTagTokens->proxy});
        
        const HdSceneIndexObserver::AddedPrimEntries addedEntries =
            observer.TakeAddedEntries();
        const HdSceneIndexObserver::DirtiedPrimEntries dirtiedEntries =
            observer.TakeDirtiedEntries();

        TEST(addedEntries.size() == 1);
        TEST(addedEntries[0].primPath == SdfPath("/proxy"));
        TEST(dirtiedEntries.empty());
        std::cout << "(4) : Success" << std::endl;
    }

    //-------------------------------------------------------------------------
    // 5a) Change the purpose of "/nopurpose" to "proxy" (which is in the
    // set of accepted purposes).
    // It wasn't pruned before, so the dirty purpose notice should flow down
    // as-is. We don't expect an added notice for /nopurpose.

    {
        _ScopedLogger logger("5a. Change /nopurpose to proxy.");
        _PrimDataSourceHandle const ds =
            _PrimDataSource::Cast(
                retainedSi->GetPrim(SdfPath("/nopurpose")).dataSource);
        TF_VERIFY(ds);
        ds->SetPurpose(HdRenderTagTokens->proxy);
        // ^ This won't trigger invalidation; do that explicitly.
        retainedSi->DirtyPrims(
            {{SdfPath("/nopurpose"), HdPurposeSchema::GetDefaultLocator()}});

        const HdSceneIndexObserver::AddedPrimEntries nopurposeAddedEntries =
            observer.TakeAddedEntries();
        const HdSceneIndexObserver::DirtiedPrimEntries nopurposeDirtiedEntries =
            observer.TakeDirtiedEntries();

        TEST(nopurposeAddedEntries.empty());
        TEST(nopurposeDirtiedEntries.size() == 1);
        TEST(nopurposeDirtiedEntries[0].primPath == SdfPath("/nopurpose"));
        std::cout << "(5a) : Success" << std::endl;
    }

    // 5b) Same as above, but for "/guide". Because its added notice had the
    // primType cleared, it'll be re-added.
    {
        _ScopedLogger logger("5b. Change /guide to proxy.");
        _PrimDataSourceHandle const ds =
            _PrimDataSource::Cast(
                retainedSi->GetPrim(SdfPath("/guide")).dataSource);
        TF_VERIFY(ds);
        ds->SetPurpose(HdRenderTagTokens->proxy);
        retainedSi->DirtyPrims(
            {{SdfPath("/guide"), HdPurposeSchema::GetDefaultLocator()}});

        const HdSceneIndexObserver::AddedPrimEntries guideAddedEntries =
            observer.TakeAddedEntries();
        const HdSceneIndexObserver::DirtiedPrimEntries guideDirtiedEntries =
            observer.TakeDirtiedEntries();

        TEST(guideAddedEntries.size() == 1);
        TEST(guideAddedEntries[0].primPath == SdfPath("/guide"));
        TEST(guideAddedEntries[0].primType == HdPrimTypeTokens->mesh);
        TEST(guideDirtiedEntries.empty());
        std::cout << "(5b) : Success" << std::endl;
    }

    // 5c) Changing the purpose "/guide" back to "guide" shouldn't trigger a
    // re-add.
    {
        _ScopedLogger logger("5c. Change /guide back to guide.");
        _PrimDataSourceHandle const ds =
            _PrimDataSource::Cast(
                retainedSi->GetPrim(SdfPath("/guide")).dataSource);
        TEST(ds);
        ds->SetPurpose(HdRenderTagTokens->guide);
        retainedSi->DirtyPrims(
            {{SdfPath("/guide"), HdPurposeSchema::GetDefaultLocator()}});

        const HdSceneIndexObserver::AddedPrimEntries guideAddedEntries =
            observer.TakeAddedEntries();
        const HdSceneIndexObserver::DirtiedPrimEntries guideDirtiedEntries =
            observer.TakeDirtiedEntries();

        TEST(guideAddedEntries.empty());
        TEST(guideDirtiedEntries.size() == 1);
        TEST(guideDirtiedEntries[0].primPath == SdfPath("/guide"));
        std::cout << "(5c) : Success" << std::endl;
    }

    // -------------------------------------------------------------------------
    // 6) Remove existing prims, change accepted purposes and add a set of new
    // prims with each of the different purposes.
    {
        _ScopedLogger logger("6. Remove existing prims, change accepted "
            "purposes and add new prims.");
        // Remove all prims.
        retainedSi->RemovePrims({SdfPath::AbsoluteRootPath()});
        
        {
            // Change accepted purpose set to include geometry and guide.
            purposeFilterSi->SetPurposes(
                VtArray<TfToken>{HdRenderTagTokens->geometry,
                                HdRenderTagTokens->guide});

            // Internal tables should be empty, so no notices should be
            // generated.
            TEST(observer.TakeAddedEntries().empty());
            TEST(observer.TakeDirtiedEntries().empty());
        }

        retainedSi->AddPrims({
            // geometry — not excluded; primType must be preserved.
            { SdfPath("/geo2"),
            HdPrimTypeTokens->mesh,
            _PrimDataSource::New(HdRenderTagTokens->geometry) },
            // proxy — excluded; primType must be cleared.
            { SdfPath("/proxy2"),
            HdPrimTypeTokens->mesh,
            _PrimDataSource::New(HdRenderTagTokens->proxy) },
            // guide — not excluded; primType must be preserved.
            { SdfPath("/guide2"),
            HdPrimTypeTokens->mesh,
            _PrimDataSource::New(HdRenderTagTokens->guide) },
            // render — excluded; primType must be cleared.
            { SdfPath("/render2"),
            HdPrimTypeTokens->mesh,
            _PrimDataSource::New(HdRenderTagTokens->render) },
            // no purpose — prims without a purpose data source are never pruned.
            { SdfPath("/nopurpose2"),
            HdPrimTypeTokens->mesh,
            _PrimDataSource::New(TfToken()) },
        });

        const HdSceneIndexObserver::AddedPrimEntries addedEntries =
            observer.TakeAddedEntries();
        const HdSceneIndexObserver::DirtiedPrimEntries dirtiedEntries =
            observer.TakeDirtiedEntries();

        TEST(addedEntries.size() == 5);
        TEST(dirtiedEntries.empty());

        // geometry — not excluded; primType preserved.
        {
            const auto *e = findEntry(addedEntries, SdfPath("/geo2"));
            TEST(e != nullptr);
            TEST(e->primType == HdPrimTypeTokens->mesh);
        }

        // proxy — excluded; primType cleared.
        {
            const auto *e = findEntry(addedEntries, SdfPath("/proxy2"));
            TEST(e != nullptr);
            TEST(e->primType.IsEmpty());
        }

        // guide — not excluded; primType preserved.
        {
            const auto *e = findEntry(addedEntries, SdfPath("/guide2"));
            TEST(e != nullptr);
            TEST(e->primType == HdPrimTypeTokens->mesh);
        }

        // render — excluded; primType cleared.
        {
            const auto *e = findEntry(addedEntries, SdfPath("/render2"));
            TEST(e != nullptr);
            TEST(e->primType.IsEmpty());
        }

        // no purpose — not pruned; primType preserved.
        {
            const auto *e = findEntry(addedEntries, SdfPath("/nopurpose2"));
            TEST(e != nullptr);
            TEST(e->primType == HdPrimTypeTokens->mesh);
        }

         std::cout << "(6) : Success" << std::endl;
    }
    // -------------------------------------------------------------------------

    purposeFilterSi->RemoveObserver(HdSceneIndexObserverPtr(&observer));

    std::cout << "DONE testHdsiPurposeFilteringSceneIndex" << std::endl;
    return 0;
}
