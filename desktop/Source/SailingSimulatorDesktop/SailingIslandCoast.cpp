#include "SailingIslandCoast.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace Sailing::Meridian
{
TConstArrayView<FFloat16Color> CoastTexels()
{
    static const TArray<FFloat16Color> Stored=[] {
        TArray<uint8> Bytes;
        TArray<FFloat16Color> Field;
        const FString Path = FPaths::ProjectContentDir()/TEXT("MegaIsland/Data/CoastField.rgba16");
        constexpr int32 Count = FieldWidth*FieldWidth;
        if (FFileHelper::LoadFileToArray(Bytes,*Path) && Bytes.Num() == Count*sizeof(FFloat16Color))
        {
            Field.SetNumUninitialized(Count);
            FMemory::Memcpy(Field.GetData(),Bytes.GetData(),Bytes.Num());
        }
        else UE_LOG(LogTemp, Error, TEXT("Meridian Island coastal field is missing or corrupt: %s"),*Path);
        return Field;
    }();
    return Stored;
}

FCoastSample SampleCoast(FVector2D WorldM)
{
    const FVector2D Cell=(WorldM-OriginM-FVector2D(FieldFirstM))/FieldCellM;
    if (Cell.X<0 || Cell.Y<0 || Cell.X>=FieldWidth-1 || Cell.Y>=FieldWidth-1) return {};
    const auto Field=CoastTexels();
    if (Field.IsEmpty()) return {};
    const int32 X=int32(Cell.X), Y=int32(Cell.Y);
    const double U=Cell.X-X, V=Cell.Y-Y;
    const auto* Corner=Field.GetData()+Y*FieldWidth+X;
    const FLinearColor A=Corner[0].GetFloats(), B=Corner[1].GetFloats();
    const FLinearColor C=Corner[FieldWidth].GetFloats(), D=Corner[FieldWidth+1].GetFloats();
    const auto Value=[&](float FLinearColor::*Channel) {
        return FMath::Lerp(FMath::Lerp(double(A.*Channel),double(B.*Channel),U),
                           FMath::Lerp(double(C.*Channel),double(D.*Channel),U),V);
    };
    const auto Slope=[&](float FLinearColor::*Channel) {
        return FVector2D(FMath::Lerp(double(B.*Channel-A.*Channel),double(D.*Channel-C.*Channel),V),
                         FMath::Lerp(double(C.*Channel-A.*Channel),double(D.*Channel-B.*Channel),U))/FieldCellM;
    };
    return {Value(&FLinearColor::R),Value(&FLinearColor::G),Slope(&FLinearColor::G),
        Value(&FLinearColor::B),Slope(&FLinearColor::B),Value(&FLinearColor::A)};
}

TArray<FVector2D> BreakwaterRim(const FBreakwater& Part)
{
    const FVector2D D=(Part.End-Part.Start).GetSafeNormal();
    const FVector2D Offset(-D.Y*Part.Width*.5,D.X*Part.Width*.5);
    return {OriginM+Part.Start+Offset,OriginM+Part.Start-Offset,
            OriginM+Part.End-Offset,OriginM+Part.End+Offset};
}
}
