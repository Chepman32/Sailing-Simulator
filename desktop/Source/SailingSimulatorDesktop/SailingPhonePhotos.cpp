#include "SailingPhonePhotos.h"
#include "Engine/GameViewportClient.h"
#include "UnrealClient.h"
#include "ImageUtils.h"
#include "SailingExplorer.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingWallet.h"
#include "Engine/GameInstance.h"

using namespace Sailing::Phone;

FPhonePhotos::FPhonePhotos()
{
    Folder=FPaths::ProjectSavedDir()/TEXT("PhonePhotos");
    if (FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))
        Folder=FPaths::ProjectSavedDir()/TEXT("PhoneReview/Albums")/FGuid::NewGuid().ToString();
    IFileManager::Get().FindFiles(Files,*(Folder/TEXT("Coral_*.jpg")),true,false);
    Files.Sort(TGreater<FString>());
}

bool FPhonePhotos::Submerged(const ASailingPlayerController& Player,const ASailingYachtPawn& Yacht)
{
    FVector Eye;
    FRotator Rotation;
    Player.GetPlayerViewPoint(Eye,Rotation);
    const auto& Diver=Yacht.Explorer();
    if (Diver.Mode()==ESkipperMode::Swim) Eye=Diver.GetComponentLocation();
    return Diver.DepthM()>0.f || Eye.Z<100.*Yacht.RenderedSurfaceHeightM(FVector2D(Eye)*.01);
}

void FPhonePhotos::Unbind()
{
    if (!Capturing()) return;
    UGameViewportClient::OnScreenshotCaptured().Remove(Captured);
    UGameViewportClient::OnHDRScreenshotCaptured().Remove(HDRCaptured);
    FScreenshotRequest::OnScreenshotRequestProcessed().Remove(Processed);
    Captured.Reset();
}

void FPhonePhotos::Stop()
{
    Unbind();
    Album.Reset();
    Result.Reset();
    LoadedPage=INDEX_NONE;
}

void FPhonePhotos::Update(ASailingPlayerController& Player,ASailingYachtPawn& Yacht,FState& State)
{
    if (State.App==EApp::Gallery)
    {
        if (LoadedPage==State.Page) return;
        LoadedPage=State.Page;
        Album.Reset();
        for (int32 I=0; I<PageSize; ++I)
        {
            const int32 Index=LoadedPage*PageSize+I;
            if (Files.IsValidIndex(Index))
                Album.Emplace(FImageUtils::ImportFileAsTexture2D(Folder/Files[Index]));
        }
        return;
    }
    if (LoadedPage!=INDEX_NONE) Stop();
    const auto Time=Player.GetWorld()->GetTimeSeconds();
    if (!Result.IsEmpty() && !Capturing())
    {
        State.Feedback=MoveTemp(Result);
        if (bPhotoStored && State.Practice.Active==Sailing::Missions::ETrial::Photo)
            State.Feedback=State.Practice.Finish(Yacht,*Player.GetGameInstance()->GetSubsystem<USailingWallet>());
        ClearFeedback=Time+2.8;
    }
    if (Time>=ClearFeedback) State.Feedback.Reset();
}

void FPhonePhotos::Shoot(ASailingPlayerController& Player,ASailingYachtPawn& Yacht,FState& State)
{
    if (Submerged(Player,Yacht)) { State.Feedback=TEXT("Phone unavailable underwater"); return; }
    if (Capturing()) return;
    const auto Stamp=FDateTime::Now();
    const FString Name=FString::Printf(TEXT("Coral_%s_%03d_%s.jpg"),*Stamp.ToString(TEXT("%Y%m%d_%H%M%S")),
        Stamp.GetMillisecond(),*FGuid::NewGuid().ToString().Left(8));
    // Capture the actual first-person render, with the HUD hidden just for this frame.
    // The viewport already knows which parts of the player's body to hide.
    bPhotoStored=false;
    Result=TEXT("Could not save photo");
    const auto Save=[this,Name](int32 W,int32 H,const auto& Pixels)
    {
        if (IFileManager::Get().MakeDirectory(*Folder,true) &&
            FImageUtils::SaveImageByExtension(*(Folder/Name),FImageView(Pixels.GetData(),W,H),94))
        {
            Files.Insert(Name,0);
            bPhotoStored=true;
            Result=TEXT("Photo saved");
            LoadedPage=INDEX_NONE;
        }
    };
    Captured=UGameViewportClient::OnScreenshotCaptured().AddLambda(Save);
    HDRCaptured=UGameViewportClient::OnHDRScreenshotCaptured().AddLambda(Save);
    Processed=FScreenshotRequest::OnScreenshotRequestProcessed().AddRaw(this,&FPhonePhotos::Unbind);
    FScreenshotRequest::RequestScreenshot(false);
}

UTexture2D* FPhonePhotos::Image(int32 Index) const
{
    const int32 Slot=Index-LoadedPage*PageSize;
    return Album.IsValidIndex(Slot) ? Album[Slot].Get() : nullptr;
}
