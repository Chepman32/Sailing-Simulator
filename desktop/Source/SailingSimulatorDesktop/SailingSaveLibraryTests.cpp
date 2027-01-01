#if WITH_DEV_AUTOMATION_TESTS
#include "SailingSaveLibrary.h"

#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSaveLibraryTest,"Sailing.Controls.SaveLibrary",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSailingSaveLibraryTest::RunTest(const FString&)
{
    const FString Root=FPaths::ProjectSavedDir()/TEXT("Automation/Voyages")/FGuid::NewGuid().ToString();
    const auto Reopen=[&]()
    {
        auto* Library=NewObject<USailingSaveLibrary>(NewObject<UGameInstance>());
        Library->Directory=Root;
        Library->Refresh();
        return Library;
    };
    auto* Library=Reopen();
    ON_SCOPE_EXIT
    {
        if (Library->WriteTask.IsValid()) Library->WriteTask.Wait();
        IFileManager::Get().DeleteDirectory(*Root,false,true);
    };
    const auto Card=[](int32 Minute)
    {
        FSailingSlot Meta;
        Meta.SavedUtc=FDateTime(2026,1,1)+FTimespan::FromMinutes(Minute);
        Meta.PlaySeconds=Minute*60.+.75;
        Meta.Location=TEXT("Skipper Cay");
        return Meta;
    };
    const auto Finish=[&](bool bStarted)
    {
        if (!TestTrue(TEXT("A worker owns the pending write"),bStarted && Library->WriteTask.IsValid())) return false;
        Library->WriteTask.Wait();
        return TestTrue(TEXT("Write reached disk"),!Library->IsBusy() && Library->LastWriteSucceeded());
    };
    TestTrue(TEXT("Empty library has no Continue"),Library->Slots().IsEmpty() && Library->LatestIndex()==INDEX_NONE);
    TestFalse(TEXT("Manual writes cannot create autosaves"),Library->WriteManual(0,true,Card(1),{1}));
    TestFalse(TEXT("Upper limit is enforced"),Library->WriteManual(51,false,Card(1),{1}));
    auto Auto=Card(0);
    Auto.Thumbnail.Init(FColor(23,85,129),320*180);
    if (!Finish(Library->WriteAuto(MoveTemp(Auto),{42}))) return false;
    for (int32 Index=1; Index<=50; ++Index)
    {
        TestEqual(TEXT("First free manual slot"),Library->FreeIndex(),Index);
        if (!Finish(Library->WriteManual(Index,false,Card(Index),{uint8(Index)}))) return false;
    }
    Library=Reopen();
    const auto& Cards=Library->Slots();
    if (!TestEqual(TEXT("Full library plus autosave survives a new instance"),Cards.Num(),51)) return false;
    TestTrue(TEXT("Auto pinned, manual saves newest first"),Cards[0].Index==0 && Cards[1].Index==50 && Cards.Last().Index==1);
    TestTrue(TEXT("Thumbnail survives"),Cards[0].Thumbnail.Num()==320*180 && Cards[0].Thumbnail.Last()==FColor(23,85,129));
    TestTrue(TEXT("Place, elapsed time and timestamp survive"),Cards[1].Location==TEXT("Skipper Cay") &&
        Cards[1].PlaySeconds==Card(50).PlaySeconds && Cards[1].SavedUtc==Card(50).SavedUtc);
    TestEqual(TEXT("Continue uses newest manual save despite pinned auto"),Library->LatestIndex(),50);
    TestEqual(TEXT("Full catalog needs overwrite or deletion"),Library->FreeIndex(),INDEX_NONE);
    TestFalse(TEXT("No unconfirmed overwrite"),Library->WriteManual(50,false,Card(51),{51}));
    TestFalse(TEXT("No manual deletion of auto"),Library->DeleteManual(0));
    if (!Finish(Library->WriteAuto(Card(52),{52}))) return false;
    TestEqual(TEXT("A newer auto wins"),Library->LatestIndex(),0);
    if (!Finish(Library->WriteManual(50,true,Card(53),{53}))) return false;
    TArray<uint8> Data;
    TestTrue(TEXT("Confirmed overwrite"),Library->Read(50,Data) && Data==TArray<uint8>{53});

    // Damage both the engine header and the redundant copy in separate steps.
    const FString Primary=Library->Path(50);
    if (!TestTrue(TEXT("Test slot exists"),FFileHelper::LoadFileToArray(Data,*Primary) && Data.Num()>20)) return false;
    Data[0]^=0xff;
    if (!TestTrue(TEXT("Inject bit flip"),FFileHelper::SaveArrayToFile(Data,*Primary))) return false;
    Library=Reopen();
    TestTrue(TEXT("Valid previous revision used"),Library->Read(50,Data) && Data==TArray<uint8>{50});
    TestTrue(TEXT("Recovered slot is labelled"),Library->Slots().ContainsByPredicate(
        [](const FSailingSlot& Meta){ return Meta.Index==50 && Meta.bRecovered && !Meta.bDamaged; }));
    if (!Finish(Library->WriteManual(50,true,Card(55),{55}))) return false;
    if (!TestTrue(TEXT("Read replacement"),FFileHelper::LoadFileToArray(Data,*Primary) && Data.Num()>16)) return false;
    Data[Data.Num()-12]^=1; // Unsupported trailer version, with the original payload CRC.
    if (!TestTrue(TEXT("Change format version"),FFileHelper::SaveArrayToFile(Data,*Primary))) return false;
    TestTrue(TEXT("Rewriting a recovered slot preserves its good backup"),
        Library->Read(50,Data) && Data==TArray<uint8>{50});
    const TArray<uint8> Truncated={0xff,0xff};
    if (!TestTrue(TEXT("Truncate backup"),FFileHelper::SaveArrayToFile(Truncated,*(Primary+TEXT(".bak"))))) return false;
    Library=Reopen();
    TestFalse(TEXT("Damaged slot is not loaded"),Library->Read(50,Data));
    TestTrue(TEXT("Damaged slot remains manageable"),Data.IsEmpty() && Library->FreeIndex()==INDEX_NONE &&
        Library->Slots().Last().bDamaged && Library->LatestIndex()==0);
    TestTrue(TEXT("Delete a broken slot"),Library->DeleteManual(50));
    TestTrue(TEXT("Delete a healthy slot with backup"),Library->DeleteManual(1));
    Library=Reopen();
    TestTrue(TEXT("Deleted backups stay gone"),Library->Slots().Num()==49 && Library->FreeIndex()==1 && !Library->Read(1,Data));
    if (!Finish(Library->WriteManual(1,false,Card(54),{54}))) return false;
    if (!TestTrue(TEXT("Remove primary after first save"),IFileManager::Get().Delete(*Library->Path(1),true))) return false;
    Library=Reopen();
    TestTrue(TEXT("Even first save has a backup"),Library->LatestIndex()==1 && Library->Read(1,Data) && Data==TArray<uint8>{54});
    return true;
}
#endif
