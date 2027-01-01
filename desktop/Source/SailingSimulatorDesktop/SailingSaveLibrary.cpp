#include "SailingSaveLibrary.h"

#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace
{
constexpr int32 PixelCount=USailingSaveLibrary::ThumbnailWidth*USailingSaveLibrary::ThumbnailHeight;
constexpr int32 MaxFileBytes=32*1024*1024;
constexpr uint32 FormatVersion=1;
constexpr uint32 Magic=0x53535056; // SSPV

// Append a fixed-size trailer to the engine save. Bound the allocation, check
// the slot, version and integrity *before* letting UE parse any tagged data.
struct FTrailer
{
    uint32 Tag;
    uint32 Version;
    int32 Index;
    uint32 Crc;
};
static_assert(sizeof(FTrailer)==16);

bool ReadVerified(const FString& File,int32 Index,TArray<uint8>& Bytes)
{
    TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*File,FILEREAD_Silent));
    if (!Reader) return false;
    const int64 Size=Reader->TotalSize();
    if (Size<=int64(sizeof(FTrailer)) || Size>MaxFileBytes) return false;
    Bytes.SetNumUninitialized(int32(Size));
    Reader->Serialize(Bytes.GetData(),Size);
    if (Reader->IsError() || !Reader->Close()) return false;
    FTrailer Footer;
    const int32 BodySize=Bytes.Num()-int32(sizeof(Footer));
    FMemory::Memcpy(&Footer,Bytes.GetData()+BodySize,sizeof(Footer));
    return Footer.Tag==Magic && Footer.Version==FormatVersion && Footer.Index==Index &&
        Footer.Crc==FCrc::MemCrc32(Bytes.GetData(),BodySize);
}

bool ValidMeta(double PlaySeconds,const FString& Location)
{
    return FMath::IsFinite(PlaySeconds) && PlaySeconds>=0. && PlaySeconds<MAX_int32 && Location.Len()<=256;
}

USailingSaveGame* Decode(const FString& File,int32 Index)
{
    TArray<uint8> Bytes;
    if (!ReadVerified(File,Index,Bytes)) return nullptr;
    Bytes.SetNum(Bytes.Num()-int32(sizeof(FTrailer)),EAllowShrinking::No);
    auto* Save=Cast<USailingSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
    if (!Save || Save->Payload.IsEmpty() || !ValidMeta(Save->PlaySeconds,Save->Location) ||
        Save->SavedUtc<=FDateTime::MinValue() || Save->SavedUtc>FDateTime::MaxValue()) return nullptr;
    return Save;
}

bool Commit(const FString& File,int32 Index,bool bOverwrite,TArray<uint8>& Bytes)
{
    const FTrailer Footer{Magic,FormatVersion,Index,FCrc::MemCrc32(Bytes.GetData(),Bytes.Num())};
    Bytes.Append(reinterpret_cast<const uint8*>(&Footer),sizeof(Footer));
    auto& Files=IFileManager::Get();
    if (!Files.MakeDirectory(*FPaths::GetPath(File),true)) return false;
    const FString Backup=File+TEXT(".bak");
    if (!bOverwrite && (Files.FileExists(*File) || Files.FileExists(*Backup))) return false;
    const FString Temp=File+TEXT(".tmp");
    ON_SCOPE_EXIT { Files.Delete(*Temp,false,false,true); };
    if (!FFileHelper::SaveArrayToFile(Bytes,*Temp)) return false;

    // Never rotate a broken primary over a recoverable backup. On the first
    // save keep a second copy too, so a new voyage has immediate protection.
    TArray<uint8> Previous;
    if (ReadVerified(File,Index,Previous))
    {
        if (!Files.Move(*Backup,*File,true,false,false,true)) return false;
    }
    else if (!ReadVerified(Backup,Index,Previous) && !FFileHelper::SaveArrayToFile(Bytes,*Backup))
        return false;
    return Files.Move(*File,*Temp,true,false,false,true);
}

void SortCards(TArray<FSailingSlot>& Cards)
{
    Cards.Sort([](const FSailingSlot& A,const FSailingSlot& B)
    {
        if (A.Index==0 || B.Index==0) return A.Index<B.Index;
        if (A.SavedUtc!=B.SavedUtc) return A.SavedUtc>B.SavedUtc;
        return A.Index<B.Index;
    });
}
}

void USailingSaveGame::Serialize(FArchive& Ar)
{
    Super::Serialize(Ar);
    if (HasAnyFlags(RF_ClassDefaultObject) || !(Ar.IsLoading() || Ar.IsSaving())) return;
    // Tagged array properties serialize every element separately in a save
    // archive. Transfer the two large buffers in bulk under FormatVersion.
    int32 Pixels=Thumbnail.Num(), Length=Payload.Num();
    Ar << Pixels << Length;
    if (Ar.IsError() || (Pixels!=0 && Pixels!=PixelCount) || Length<0 || Length>MaxFileBytes)
    {
        Ar.SetError();
        return;
    }
    if (Ar.IsLoading())
    {
        Thumbnail.SetNumUninitialized(Pixels);
        Payload.SetNumUninitialized(Length);
    }
    if (Pixels) Ar.Serialize(Thumbnail.GetData(),Pixels*sizeof(FColor));
    if (Length) Ar.Serialize(Payload.GetData(),Length);
    if (Ar.IsError()) Payload.Empty();
}

void USailingSaveLibrary::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Directory=FPaths::ProjectSavedDir()/TEXT("SaveGames/Voyages");
    const TCHAR* Args=FCommandLine::Get();
    FString Profile,Commands;
    const bool bProfile=FParse::Value(Args,TEXT("SailingSaveProfile="),Profile);
    bool bValid=bProfile && !Profile.IsEmpty() && Profile.Len()<=64;
    for (TCHAR C : Profile) bValid &= FChar::IsAlnum(C);
    if (bValid)
        Directory=Directory/TEXT("Profiles")/Profile;
    else if (bProfile || GIsAutomationTesting || FParse::Param(Args,TEXT("SailingMeridianVolatile")) ||
        (FParse::Value(Args,TEXT("ExecCmds="),Commands) && Commands.Contains(TEXT("Automation"))))
    {
        bTemporary=true;
        Directory=FPaths::ProjectSavedDir()/TEXT("Automation/Voyages")/FGuid::NewGuid().ToString();
    }
    Refresh();
}

void USailingSaveLibrary::Deinitialize()
{
    if (WriteTask.IsValid()) WriteTask.Wait(); // Only shutdown may wait for an in-flight commit.
    if (bTemporary) IFileManager::Get().DeleteDirectory(*Directory,false,true);
    Super::Deinitialize();
}

FString USailingSaveLibrary::Path(int32 Index) const
{
    return Directory/FString::Printf(TEXT("Voyage%02d.sav"),Index);
}

void USailingSaveLibrary::Refresh()
{
    if (IsBusy() || Directory.IsEmpty()) return;
    Catalog.Reset();
    for (int32 Index=0; Index<=MaxManual; ++Index)
    {
        const FString File=Path(Index);
        const FString Backup=File+TEXT(".bak");
        if (!IFileManager::Get().FileExists(*File) && !IFileManager::Get().FileExists(*Backup)) continue;
        auto& Card=Catalog.AddDefaulted_GetRef();
        Card.Index=Index;
        auto* Save=Decode(File,Index);
        if (!Save)
        {
            Save=Decode(Backup,Index);
            Card.bRecovered=Save!=nullptr;
        }
        if (!Save)
        {
            Card.bDamaged=true;
            continue;
        }
        Card.SavedUtc=Save->SavedUtc;
        Card.PlaySeconds=Save->PlaySeconds;
        Card.Location=MoveTemp(Save->Location);
        Card.Thumbnail=MoveTemp(Save->Thumbnail);
        Save->Payload.Empty();
    }
    SortCards(Catalog);
}

bool USailingSaveLibrary::IsBusy() const
{
    if (!WriteTask.IsValid()) return false;
    if (!WriteTask.IsReady()) return true;
    bLastWriteSucceeded=WriteTask.Consume();
    if (bLastWriteSucceeded)
    {
        Catalog.RemoveAll([this](const FSailingSlot& Card){ return Card.Index==Pending.Index; });
        Catalog.Add(MoveTemp(Pending));
        SortCards(Catalog);
    }
    Pending={};
    return false;
}

bool USailingSaveLibrary::LastWriteSucceeded() const
{
    return !IsBusy() && bLastWriteSucceeded;
}

const TArray<FSailingSlot>& USailingSaveLibrary::Slots() const
{
    IsBusy();
    return Catalog;
}

int32 USailingSaveLibrary::LatestIndex() const
{
    const FSailingSlot* Latest=nullptr;
    for (const auto& Card : Slots())
        if (!Card.bDamaged && (!Latest || Card.SavedUtc>Latest->SavedUtc)) Latest=&Card;
    return Latest ? Latest->Index : INDEX_NONE;
}

int32 USailingSaveLibrary::FreeIndex() const
{
    const auto& Cards=Slots();
    for (int32 Index=1; Index<=MaxManual; ++Index)
        if (!Cards.ContainsByPredicate([Index](const FSailingSlot& Card){ return Card.Index==Index; }))
            return Index;
    return INDEX_NONE;
}

bool USailingSaveLibrary::Read(int32 Index,TArray<uint8>& OutPayload) const
{
    OutPayload.Reset();
    if (Directory.IsEmpty() || Index<0 || Index>MaxManual || (IsBusy() && Pending.Index==Index)) return false;
    const FString File=Path(Index);
    auto* Save=Decode(File,Index);
    if (!Save) Save=Decode(File+TEXT(".bak"),Index);
    if (!Save) return false;
    OutPayload=MoveTemp(Save->Payload);
    return true;
}

bool USailingSaveLibrary::WriteManual(int32 Index,bool bOverwrite,FSailingSlot&& Meta,TArray<uint8>&& Payload)
{
    return Index>=1 && Index<=MaxManual && StartWrite(Index,bOverwrite,MoveTemp(Meta),MoveTemp(Payload));
}

bool USailingSaveLibrary::WriteAuto(FSailingSlot&& Meta,TArray<uint8>&& Payload)
{
    return StartWrite(0,true,MoveTemp(Meta),MoveTemp(Payload));
}

bool USailingSaveLibrary::StartWrite(int32 Index,bool bOverwrite,FSailingSlot&& Meta,TArray<uint8>&& Payload)
{
    if (Directory.IsEmpty() || IsBusy() || Payload.IsEmpty() || Payload.Num()>MaxFileBytes ||
        !ValidMeta(Meta.PlaySeconds,Meta.Location) || (!Meta.Thumbnail.IsEmpty() && Meta.Thumbnail.Num()!=PixelCount) ||
        (!bOverwrite && Catalog.ContainsByPredicate([Index](const FSailingSlot& Card){ return Card.Index==Index; })))
        return false;
    Meta.Index=Index;
    Meta.bDamaged=false;
    Meta.bRecovered=false;
    if (Meta.SavedUtc==FDateTime::MinValue()) Meta.SavedUtc=FDateTime::UtcNow();
    if (Meta.SavedUtc<FDateTime::MinValue() || Meta.SavedUtc>FDateTime::MaxValue()) return false;

    // Match UGameplayStatics::AsyncSaveGameToSlot: serialize UObject fields on
    // the game thread, then hand only owned bytes and file names to the worker.
    auto* Save=NewObject<USailingSaveGame>();
    Save->Location=Meta.Location;
    Save->PlaySeconds=Meta.PlaySeconds;
    Save->SavedUtc=Meta.SavedUtc;
    Save->Payload=MoveTemp(Payload);
    Save->Thumbnail=MoveTemp(Meta.Thumbnail);
    TArray<uint8> Bytes;
    if (!UGameplayStatics::SaveGameToMemory(Save,Bytes) || Bytes.Num()>MaxFileBytes-int32(sizeof(FTrailer))) return false;
    Meta.Thumbnail=MoveTemp(Save->Thumbnail);
    Save->Payload.Empty();
    Pending=MoveTemp(Meta);
    WriteTask=Async(EAsyncExecution::ThreadPool,[File=Path(Index),Index,bOverwrite,Data=MoveTemp(Bytes)]() mutable
    {
        return Commit(File,Index,bOverwrite,Data);
    });
    return true;
}

bool USailingSaveLibrary::DeleteManual(int32 Index)
{
    if (Directory.IsEmpty() || Index<1 || Index>MaxManual || IsBusy()) return false;
    const FString File=Path(Index);
    auto& Files=IFileManager::Get();
    if (!Files.Delete(*(File+TEXT(".bak"))) || !Files.Delete(*File)) return false;
    return Catalog.RemoveAll([Index](const FSailingSlot& Card){ return Card.Index==Index; })!=0;
}
