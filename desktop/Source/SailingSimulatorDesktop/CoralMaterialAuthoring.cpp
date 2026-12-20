#include "CoralMaterialAuthoring.h"

#if WITH_EDITOR
#include "Engine/VolumeTexture.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshAttributes.h"
#include "PhysicsEngine/BodySetup.h"
#include "Misc/FileHelper.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "SailingPhysics.h"

TArray<FVector2D> UCoralMaterialAuthoring::GetSeaWaveVectors()
{
    TArray<FVector2D> Vectors;
    for (int32 I=0; I<Sailing::SeaWaveCount; ++I)
    {
        const FLinearColor Mode=Sailing::SeaWaveParameter(I,{});
        Vectors.Emplace(Mode.R,Mode.G);
    }
    return Vectors;
}

bool UCoralMaterialAuthoring::ImportWaveVolume(UVolumeTexture* Texture, const FString& Filename, int32 Size, int32 Frames)
{
    TArray64<uint8> Bytes;
    if (!Texture || Size<=0 || Size>512 || Frames<=0 || Frames>256 ||
        !FFileHelper::LoadFileToArray(Bytes,*Filename) || Bytes.Num()!=int64(Size)*Size*Frames*4) return false;
    Texture->Modify();
    Texture->Source.Init(Size,Size,Frames,1,TSF_BGRA8,Bytes.GetData());
    Texture->SRGB=false;
    Texture->CompressionSettings=TC_VectorDisplacementmap;
    Texture->MipGenSettings=TMGS_SimpleAverage;
    // The material samples world coordinates in a custom expression on a procedural ocean.
    // Its mesh UVs encode cell size, so they cannot tell the streamer which mips are visible.
    Texture->NeverStream=true;
    Texture->Filter=TF_Trilinear;
    Texture->AddressMode=TA_Wrap;
    Texture->PostEditChange();
    Texture->MarkPackageDirty();
    return true;
}

bool UCoralMaterialAuthoring::BuildSkylineMesh(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Finishes, float DistanceFieldScale)
{
    if (!Mesh || !Mesh->GetBodySetup() || !Mesh->IsSourceModelValid(0) || Finishes.IsEmpty() ||
        Finishes.Num()!=Mesh->GetStaticMaterials().Num() || Finishes.Contains(nullptr)) return false;
    // Apply every slot in one build. A separate edit per material would regenerate
    // the same building-sized distance field and Nanite fallback for each slot.
    Mesh->Modify();
    for (int32 I=0; I<Finishes.Num(); ++I) Mesh->GetStaticMaterials()[I].MaterialInterface=Finishes[I];
    auto& Build=Mesh->GetSourceModel(0).BuildSettings;
    Build.bUseFullPrecisionUVs=true;
    Build.bUseHighPrecisionTangentBasis=true;
    Build.MaxLumenMeshCards=32;
    Build.DistanceFieldResolutionScale=DistanceFieldScale;
    auto& Nanite=Mesh->GetNaniteSettings();
    Nanite.bEnabled=true;
    Nanite.bExplicitTangents=true;
    Nanite.GenerateFallback=ENaniteGenerateFallback::Enabled;
    Nanite.FallbackTarget=ENaniteFallbackTarget::PercentTriangles;
    Nanite.FallbackPercentTriangles=1.f;
    Mesh->GetBodySetup()->CollisionTraceFlag=CTF_UseComplexAsSimple;
    Mesh->PostEditChange();
    Mesh->MarkPackageDirty();
    return true;
}

bool UCoralMaterialAuthoring::BuildHouseShadow(UStaticMesh* Source, UStaticMesh* Shadow)
{
    FMeshDescription Geometry;
    if (!Source || !Shadow || Source==Shadow || !Source->CloneMeshDescription(0,Geometry)) return false;
    // A point light inside the building covers all six shadow faces. Give it
    // one opaque section per part, leaving the actual openings in the mesh.
    auto Names=FStaticMeshAttributes(Geometry).GetPolygonGroupMaterialSlotNames();
    TArray<FPolygonID> Panes;
    TMap<FPolygonGroupID,FPolygonGroupID> Opaque;
    const FPolygonGroupID Solid(0);
    for (const FPolygonGroupID Group : Geometry.PolygonGroups().GetElementIDs())
    {
        const int32 Slot=Source->GetMaterialIndexFromImportedMaterialSlotName(Names[Group]);
        const auto* Material=Source->GetMaterial(Slot);
        if (!Material) return false;
        if (Material->GetFName()==TEXT("Glass") || IsTranslucentBlendMode(Material->GetBlendMode()))
            Panes.Append(Geometry.GetPolygonGroupPolygonIDs(Group));
        else if (Material->GetBlendMode()==BLEND_Opaque) Opaque.Add(Group,Solid);
        else return false; // A cutout would need its own opacity mask.
    }
    if (Opaque.IsEmpty()) return false;
    Geometry.DeletePolygons(Panes);
    Geometry.RemapPolygonGroups(Opaque);
    if (Geometry.PolygonGroups().Num()!=1) return false;
    const FName SlotName(TEXT("Solid"));
    Names[Solid]=SlotName;
    FElementIDRemappings Mapping;
    Geometry.Compact(Mapping);

    Shadow->Modify();
    Shadow->SetNumSourceModels(1);
    Shadow->GetSectionInfoMap().Clear();
    Shadow->GetOriginalSectionInfoMap().Clear();
    Shadow->GetStaticMaterials().Reset();
    Shadow->GetStaticMaterials().Emplace(UMaterial::GetDefaultMaterial(MD_Surface),SlotName,SlotName);
    auto& Settings=Shadow->GetSourceModel(0).BuildSettings;
    Settings=Source->GetSourceModel(0).BuildSettings;
    Settings.bGenerateLightmapUVs=false;
    Settings.DistanceFieldResolutionScale=0.f;
    Settings.MaxLumenMeshCards=0;
    Shadow->GetNaniteSettings().bEnabled=true;
    Shadow->CreateMeshDescription(0,MoveTemp(Geometry));
    Shadow->CommitMeshDescription(0);
    Shadow->PostEditChange();
    Shadow->MarkPackageDirty();
    return true;
}

void UCoralMaterialAuthoring::ResetGraph(UMaterial* Material)
{
    if (!Material) return;
    Material->Modify();
    // Startup assets can root their expression objects. Detach the authored graph
    // without marking rooted UObjects as garbage or replacing the material package.
    for (UMaterialExpression* Expression : Material->GetExpressions())
    {
        Material->RemoveExpressionParameter(Expression);
    }
    for (int32 Index = 0; Index < MP_MAX; ++Index)
    {
        if (FExpressionInput* Input = Material->GetExpressionInputForProperty(static_cast<EMaterialProperty>(Index)))
        {
            Input->Expression = nullptr;
        }
    }
    Material->GetExpressionCollection().Empty();
    Material->MarkPackageDirty();
}

void UCoralMaterialAuthoring::SetCoatFinish(UMaterial* Material, UMaterialExpression* Finish)
{
    if (!Material || !Finish) return;
    // Clear coat and coat roughness are hidden properties in the Python editor API.
    const EMaterialProperty Pins[] = {MP_Roughness,MP_CustomData0,MP_CustomData1};
    for (int32 Channel=0; Channel<3; ++Channel)
    {
        FExpressionInput* Pin = Material->GetExpressionInputForProperty(Pins[Channel]);
        Pin->Connect(0,Finish);
        Pin->SetMask(1,Channel==0,Channel==1,Channel==2,0);
    }
}

void UCoralMaterialAuthoring::SetDisplacementHeight(UMaterial* Material, UMaterialExpression* Height)
{
    if (!Material || !Height) return;
    // The displacement input is hidden from the Python material editor API.
    FExpressionInput* Pin = Material->GetExpressionInputForProperty(MP_Displacement);
    Pin->Connect(0, Height);
    Pin->SetMask(1, 1, 0, 0, 0);
}

void UCoralMaterialAuthoring::SetPixelDepthOffset(UMaterial* Material, UMaterialExpression* Offset)
{
    if (!Material || !Offset) return;
    // MP_PixelDepthOffset is hidden in the editor's Python enum.
    FExpressionInput* Pin=Material->GetExpressionInputForProperty(MP_PixelDepthOffset);
    Pin->Connect(0,Offset);
    Pin->SetMask(1,1,0,0,0);
}
#endif
