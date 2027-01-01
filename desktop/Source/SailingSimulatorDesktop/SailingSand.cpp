#include "SailingSand.h"
#include "SailingSandSpray.h"
#include "SailingTrial.h"
#include "SailingMegaIsland.h"
#include "SailingPortState.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/Material.h"
#include "Misc/Crc.h"
#include "ProceduralMeshComponent.h"
#include "StaticMeshResources.h"

namespace Sailing::Sand
{
namespace
{
constexpr double Reach = 285.;
constexpr double ScoopRadius = 32.;
constexpr double Throw = 60.;
constexpr double SettleRadius = 275.;
constexpr double MaxSettleRadius = 1200.;
constexpr double EdgeLength = 9.;

bool IsSand(const FProcMeshVertex& V,double Tide)
{
    // Match ground() in coastal_materials.py, including the tidal flats where
    // sand overrides rock and vegetation paint. Classify the original layer,
    // so building a heap or lowering a pit does not change its material.
    const double Z=V.Position.Z-V.UV3.X-Tide;
    if (Z < -420.) return false;
    const double Flat=FMath::SmoothStep(-420.,-140.,Z)*(1.-FMath::SmoothStep(52.,145.,Z));
    const double Rock=(1.-Flat)*V.Color.R/255.;
    const double Grass=(1.-Flat)*V.Color.G/255.;
    return (1.-.88*Rock)*(1.-FMath::SmoothStep(.06,.88,Grass))>.5;
}

// The six placed islands retain their Nanite fallback on the CPU. Copy only
// the touched island, preserving the painted vegetation, UVs and tangent basis.
// Generated islands already own a procedural section in exactly this format.
bool ReadIsland(const UStaticMesh* Mesh, FProcMeshSection& Beach, FProcMeshSection& Fixed)
{
    if (!Mesh || !Mesh->bAllowCPUAccess || !Mesh->GetRenderData() ||
        Mesh->GetRenderData()->LODResources.IsEmpty()) return false;
    const auto& LOD = Mesh->GetRenderData()->LODResources[0];
    if (LOD.Sections.Num()!=1) return false;
    const auto& Buffers = LOD.VertexBuffers;
    const auto& Basis = Buffers.StaticMeshVertexBuffer;
    const uint32 Count = Buffers.PositionVertexBuffer.GetNumVertices();
    const auto Indices = LOD.IndexBuffer.GetArrayView();
    if (!Count || !Indices.Num() || !Basis.GetNumTexCoords()) return false;

    // Weld duplicate vertices at imported tangent splits so the two sides of
    // every edge always share the same column of sand.
    TMap<FVector,uint32> Weld;
    Weld.Reserve(Count);
    TArray<uint32> Remap;
    Remap.Reserve(Count);
    auto& Verts=Fixed.ProcVertexBuffer;
    Verts.Reserve(Count);
    for (uint32 I=0; I<Count; ++I)
    {
        const FVector P(Buffers.PositionVertexBuffer.VertexPosition(I));
        if (const auto* Index=Weld.Find(P)) { Remap.Add(*Index); continue; }
        const uint32 Index=Verts.Num();
        Weld.Add(P,Index);
        Remap.Add(Index);
        auto& V=Verts.AddDefaulted_GetRef();
        V.Position=P;
        V.Normal=FVector(FVector4(Basis.VertexTangentZ(I)));
        V.Tangent=FProcMeshTangent(FVector(FVector4(Basis.VertexTangentX(I))),Basis.VertexTangentZ(I).W<0.f);
        V.UV0=FVector2D(Basis.GetVertexUV(I,0));
        if (Buffers.ColorVertexBuffer.GetNumVertices()==Count) V.Color=Buffers.ColorVertexBuffer.VertexColor(I);
        Fixed.SectionLocalBox+=P;
    }

    // Keep the deep shelf and uplands out of every subsequent Chaos update.
    // Split only on existing edges whose entire length is beyond the sand
    // mask. Both sections start from exactly the same boundary positions.
    TArray<int32> ShoreIndex;
    ShoreIndex.Init(INDEX_NONE,Verts.Num());
    Fixed.ProcIndexBuffer.Reserve(Indices.Num());
    for (int32 I=0; I<Indices.Num(); I+=3)
    {
        const uint32 A=Remap[Indices[I]], B=Remap[Indices[I+1]], C=Remap[Indices[I+2]];
        const auto& P=Verts[A];
        const auto& Q=Verts[B];
        const auto& R=Verts[C];
        const bool bShelf=FMath::Max3(P.Position.Z,Q.Position.Z,R.Position.Z)<-420.;
        const bool bUpland=FMath::Min3(P.Position.Z,Q.Position.Z,R.Position.Z)>145. &&
            (FMath::Min3(P.Color.R,Q.Color.R,R.Color.R)>150 || FMath::Min3(P.Color.G,Q.Color.G,R.Color.G)>125);
        if (bShelf || bUpland) Fixed.ProcIndexBuffer.Append({A,B,C});
        else for (uint32 J : {A,B,C})
        {
            if (ShoreIndex[J]==INDEX_NONE)
            {
                ShoreIndex[J]=Beach.ProcVertexBuffer.Add(Verts[J]);
                Beach.SectionLocalBox+=Verts[J].Position;
            }
            Beach.ProcIndexBuffer.Add(ShoreIndex[J]);
        }
    }
    Beach.bEnableCollision=Fixed.bEnableCollision=true;
    return !Beach.ProcIndexBuffer.IsEmpty();
}

struct FRefine
{
    TArray<FProcMeshVertex>& Vertices;
    TArray<uint32>& Faces;
    FVector2D Centre;
    double Radius;
    TMap<uint64,uint32> Midpoints;

    uint32 Midpoint(uint32 A, uint32 B)
    {
        const uint64 Key=(uint64(FMath::Min(A,B))<<32) | FMath::Max(A,B);
        if (const auto* Existing=Midpoints.Find(Key)) return *Existing;
        const auto& V=Vertices[A];
        const auto& W=Vertices[B];
        FProcMeshVertex M;
        M.Position=(V.Position+W.Position)*.5;
        M.Normal=(V.Normal+W.Normal).GetSafeNormal();
        M.Tangent=FProcMeshTangent((V.Tangent.TangentX+W.Tangent.TangentX).GetSafeNormal(),V.Tangent.bFlipTangentY);
        M.Color=FColor((V.Color.R+W.Color.R)/2,(V.Color.G+W.Color.G)/2,(V.Color.B+W.Color.B)/2,255);
        M.UV0=(V.UV0+W.UV0)*.5;
        M.UV3=(V.UV3+W.UV3)*.5;
        const uint32 Index=Vertices.Add(M);
        Midpoints.Add(Key,Index);
        return Index;
    }

    // Both incident faces make the same decision using just the edge, including
    // at the transition back to metre-scale triangles outside the working area.
    void Triangle(uint32 A, uint32 B, uint32 C)
    {
        const uint32 Indices[]={A,B,C,A,B};
        double Longest=EdgeLength*EdgeLength;
        int32 Split=INDEX_NONE;
        for (int32 I=0; I<3; ++I)
        {
            const FVector2D P(Vertices[Indices[I]].Position), Q(Vertices[Indices[I+1]].Position);
            const double D=(P-Q).SizeSquared();
            if (D<=Longest) continue;
            const double Distance=((P+Q)*.5-Centre).Size();
            // Preserve blade detail at the centre, coarsen the outer slopes
            // of deep pits. Only XY is used so the same splits replay on load.
            const double Step=EdgeLength+.14*FMath::Max(0.,Distance-95.);
            if (D>Step*Step && Distance<Radius+FMath::Sqrt(D))
            { Longest=D; Split=I; }
        }
        if (Split==INDEX_NONE)
        {
            Faces.Append({A,B,C});
            return;
        }
        const uint32 U=Indices[Split], V=Indices[Split+1], W=Indices[Split+2];
        const uint32 M=Midpoint(U,V);
        Triangle(U,M,W);
        Triangle(M,V,W);
    }
};

void Refine(FProcMeshSection& Section, FVector2D Centre, double Radius)
{
    TArray<uint32> Coarse=MoveTemp(Section.ProcIndexBuffer);
    Section.ProcIndexBuffer.Reserve(Coarse.Num()+4096);
    FRefine Brush{Section.ProcVertexBuffer,Section.ProcIndexBuffer,Centre,Radius,{}};
    for (int32 I=0; I<Coarse.Num(); I+=3)
        Brush.Triangle(Coarse[I],Coarse[I+1],Coarse[I+2]);
}

void UpdateSandNormals(FProcMeshSection& Section, const TArray<int32>& Cells)
{
    auto& V=Section.ProcVertexBuffer;
    const auto& F=Section.ProcIndexBuffer;
    TArray<uint8> Update;
    Update.Init(0,V.Num());
    for (int32 I : Cells) { Update[I]=1; V[I].Normal=FVector::ZeroVector; }
    for (int32 I=0; I<F.Num(); I+=3)
    {
        const auto A=F[I], B=F[I+1], C=F[I+2];
        if (!Update[A] && !Update[B] && !Update[C]) continue;
        const FVector N=FVector::CrossProduct(V[C].Position-V[A].Position,V[B].Position-V[A].Position);
        for (uint32 J : {A,B,C}) if (Update[J]) V[J].Normal+=N;
    }
    for (int32 I : Cells)
    {
        V[I].Normal=V[I].Normal.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
        V[I].Tangent.TangentX=FVector::VectorPlaneProject(FVector::ForwardVector,V[I].Normal).GetSafeNormal();
        V[I].UV3.Y=-16.; // distinguish edited beach UVs from a static mesh's fallback UV
        Section.SectionLocalBox+=V[I].Position;
    }
}

// Vertex height changes are integrated with one third of the projected area
// of each incident triangle. Equal centimetres on this irregular mesh would
// otherwise create or destroy sand as the triangle density changes.
bool Scoop(FProcMeshSection& Section, FVector2D Centre, FVector2D Right, double Tide, double Immersion,
           FVector2D& Heap, double& Radius, FTransfer* Transfer)
{
    auto& V=Section.ProcVertexBuffer;
    auto& F=Section.ProcIndexBuffer;

    // Measure the cut from its original surface. A fixed spoil position would
    // eventually avalanche back into the hole as fast as it was dug out.
    double Depth=0., Best=EdgeLength*EdgeLength;
    for (const auto& Vertex : V)
    {
        const double D=(FVector2D(Vertex.Position)-Centre).SizeSquared();
        if (D<Best) { Best=D; Depth=-Vertex.UV3.X; }
    }
    const double Extra=FMath::Max(0.,Depth-8.);
    const double Distance=FMath::Min(Throw+Extra*2.7,MaxSettleRadius*.65);
    const double CutRadius=FMath::Min(ScoopRadius+Extra*.4,90.);
    const double PileRadius=FMath::Min(ScoopRadius+Extra*.65,MaxSettleRadius*.16);
    // Bound the active neighbourhood, not the excavation depth. Enlarge it in
    // steps to avoid rebuilding collision on every stroke.
    const double Beyond=FMath::Max(0.,Distance+2.*PileRadius-SettleRadius);
    Radius=FMath::Min(MaxSettleRadius,SettleRadius+75.*FMath::CeilToInt(Beyond/75.));
    Refine(Section,Centre,Radius);

    TArray<double> Area;
    Area.Init(-1.,V.Num());
    TArray<int32> Cells;
    int32 Nearest=INDEX_NONE;
    double Closest=Radius*Radius;
    for (int32 I=0; I<V.Num(); ++I)
    {
        const double D=(FVector2D(V[I].Position)-Centre).SizeSquared();
        if (D>=Radius*Radius) continue;
        if (D<Closest) { Closest=D; Nearest=I; }
        if (!IsSand(V[I],Tide)) continue;
        Cells.Add(I);
        Area[I]=0.;
    }
    if (Nearest==INDEX_NONE || Area[Nearest]<0.) return false;

    struct FFace { uint32 A,B,C; double LimitSq; };
    TArray<FFace> Faces;
    Faces.Reserve(Cells.Num()*2);
    // UV3.x carries signed displacement so adjacent strokes share a datum.
    const auto Rest=[&](uint32 I) { return V[I].Position-FVector(0,0,V[I].UV3.X); };
    for (int32 I=0; I<F.Num(); I+=3)
    {
        const auto A=F[I], B=F[I+1], C=F[I+2];
        if (Area[A]<0. && Area[B]<0. && Area[C]<0.) continue;
        const double Share=FMath::Abs(FVector::CrossProduct(V[B].Position-V[A].Position,V[C].Position-V[A].Position).Z)/6.;
        for (uint32 J : {A,B,C}) if (Area[J]>=0.) Area[J]+=Share;
        if (Area[A]<0. || Area[B]<0. || Area[C]<0. || Share<UE_SMALL_NUMBER) continue;
        const FVector N=FVector::CrossProduct(Rest(B)-Rest(A),Rest(C)-Rest(A));
        const double Height=(V[A].Position.Z+V[B].Position.Z+V[C].Position.Z)/3.-Tide;
        const double Wet=1.-FMath::SmoothStep(30.,85.,Height);
        // Damp sand holds a steeper face by capillarity. A submerged
        // blade loses that support and leaves a wider, softer cut.
        const double NearBlade=1.-FMath::SmoothStep(CutRadius,2.*CutRadius,
            (FVector2D(V[A].Position)-Centre).Size());
        const double Slope=FMath::Lerp(FMath::Lerp(.64,.90,Wet),.59,Immersion*NearBlade);
        Faces.Add({A,B,C,FMath::Max(N.SizeSquared2D(),FMath::Square(N.Z*Slope))});
    }

    Heap=Centre+Right*Distance;
    const FVector2D Forward(Right.Y,-Right.X);
    const double Twist=FMath::Sin(Depth*.27+Centre.X*.037+Centre.Y*.039);
    // A broad, slightly asymmetric blade print. Keep its long axis along
    // the push, and soften the heel where the blade is levered out.
    const auto CutWeight=[&](FVector2D D)
    {
        const double U=(D|Right)/CutRadius, VAlong=(D|Forward)/CutRadius;
        const double Lateral=(U+.078*VAlong*Twist)*1.10;
        const double Longitudinal=VAlong*(.91+.065*FMath::Clamp(VAlong,-1.,1.));
        const double W=FMath::Max(0.,1.-Lateral*Lateral-Longitudinal*Longitudinal);
        return W*W*(1.+.055*FMath::Sin(10.*U+1.7*VAlong+Twist)+.045*Twist*U);
    };
    const auto PileWeight=[&](FVector2D D)
    {
        const double U=(D|Right)/PileRadius, A=(D|Forward)/PileRadius;
        const double W=FMath::Max(0.,1.-.86*U*U-1.10*A*A);
        return W*W*(1.+.105*FMath::Sin(8.*U+3.*A+Twist)*FMath::Cos(6.*A-Twist));
    };
    const auto Move=[&](int32 I,double Dz)
    {
        V[I].Position.Z+=Dz;
        V[I].UV3.X+=Dz;
    };
    double Volume=0., Capacity=0.;
    const double Bite=13.*FMath::Min(1.,FMath::Square(55./CutRadius))*(1.-.18*Immersion);
    for (int32 I : Cells)
    {
        const FVector2D P(V[I].Position);
        Volume+=Bite*CutWeight(P-Centre)*Area[I];
        Capacity+=PileWeight(P-Heap)*Area[I];
    }
    // At a rock or grass boundary there may be no sand to support a heap
    // on either side. Try the other directions, then take a smaller bite
    // instead of concentrating the entire scoop on one or two vertices.
    constexpr double MaxDeposit=20.;
    if (Capacity*MaxDeposit<Volume)
    {
        for (const FVector2D Candidate : {Centre-Right*Distance,Centre+Forward*Distance,Centre-Forward*Distance})
        {
            double Support=0.;
            for (int32 I : Cells)
                Support+=PileWeight(FVector2D(V[I].Position)-Candidate)*Area[I];
            if (Support>Capacity) { Heap=Candidate; Capacity=Support; }
        }
    }
    if (Volume<1. || Capacity<1.) return false;
    const double Deposit=FMath::Min(Volume/Capacity,MaxDeposit);
    const double Cut=Bite*Deposit*Capacity/Volume;
    if (Transfer)
    {
        auto& S=Transfer->Stroke;
        S.Damp=FMath::Max(Immersion,1.-FMath::SmoothStep(30.,85.,V[Nearest].Position.Z-Tide));
        S.Duration=.80+.22*FMath::SmoothStep(0.,80.,Depth)+.08*S.Damp;
        S.Side=((Heap-Centre)|Right)/Distance;
        S.Forward=((Heap-Centre)|Forward)/Distance;
        S.Twist=Twist;
        S.Load=FMath::Clamp(FMath::Sqrt(Deposit*Capacity/13500.),.18,1.);
        Transfer->PileRadius=PileRadius;
        Transfer->Columns.Reserve(Cells.Num());
    }
    for (int32 I : Cells)
    {
        const FVector2D P(V[I].Position);
        const double Dz=Deposit*PileWeight(P-Heap)-Cut*CutWeight(P-Centre);
        if (Transfer)
        {
            auto& C=Transfer->Columns.AddDefaulted_GetRef();
            C.Index=I;
            C.StartZ=V[I].Position.Z;
            C.StartOffset=V[I].UV3.X;
            C.StartNormal=V[I].Normal;
            C.RawDelta=Dz;
            C.bHeap=(P-Heap).SizeSquared()<(P-Centre).SizeSquared();
            C.Lag=C.bHeap ? FMath::Clamp((P-Heap).Size()/PileRadius,0.,1.) :
                FMath::Clamp(.5-.5*((P-Centre)|Forward)/CutRadius,0.,1.);
        }
        Move(I,Dz);
    }

    // Repose angle is approximately 33 degrees dry, 42 when damp. Relax the
    // disturbed neighbourhood to static friction before publishing collision.
    for (int32 Pass=0; Pass<32; ++Pass)
    {
        double Largest=0.;
        for (const FFace& Face : Faces)
        {
            // Limiting only the three edges misses the steep direction of
            // long, narrow faces on the six surveyed beaches. Test the actual
            // plane normal, then relax towards the area-weighted mean height.
            const uint32 A=Face.A, B=Face.B, C=Face.C;
            const FVector& P=V[A].Position;
            const FVector& Q=V[B].Position;
            const FVector& R=V[C].Position;
            const double RunSq=FVector::CrossProduct(Q-P,R-P).SizeSquared2D();
            if (RunSq<=Face.LimitSq) continue;
            const double Amount=1.-FMath::Sqrt(Face.LimitSq/RunSq);
            const double Mean=(P.Z*Area[A]+Q.Z*Area[B]+R.Z*Area[C])/(Area[A]+Area[B]+Area[C]);
            Largest=FMath::Max(Largest,Amount);
            for (uint32 I : {A,B,C}) Move(I,(Mean-V[I].Position.Z)*Amount);
        }
        if (Largest<.005) break;
    }

    UpdateSandNormals(Section,Cells);
    if (Transfer)
    {
        Transfer->Columns.RemoveAllSwap([&](FColumn& C)
        {
            const auto& Vertex=V[C.Index];
            C.EndZ=Vertex.Position.Z;
            C.EndOffset=Vertex.UV3.X;
            C.EndNormal=Vertex.Normal;
            return C.StartZ==C.EndZ && C.RawDelta==0. && C.StartNormal.Equals(C.EndNormal,.0001);
        },EAllowShrinking::No);
    }
    return true;
}

// The six imported meshes keep their asset names even after conversion.
// Generated components have transient object names. Identify them by the
// same surveyed centre used by ASailingMegaIsland::Build.
FName IslandName(const UMeshComponent* Surface)
{
    const auto* Placed=Cast<UStaticMeshComponent>(Surface);
    if (!Placed) Placed=Cast<UStaticMeshComponent>(Surface->GetAttachParent());
    if (Placed && Placed->GetStaticMesh()) return Placed->GetStaticMesh()->GetFName();
    if (Surface->ComponentHasTag(TEXT("IslandTerrain")))
        for (const auto& Cay : Islands::Cays())
            if (FVector2D(Surface->GetRelativeLocation()).Equals(Cay.Centre*100.,1.)) return FName(Cay.Name);
    return NAME_None;
}

bool ReadSurface(UMeshComponent* Surface,FProcMeshSection& Section,FProcMeshSection& Fixed)
{
    const auto* Finish=Surface ? Surface->GetMaterial(0) : nullptr;
    if (!Finish || !Finish->GetMaterial() || Finish->GetMaterial()->GetFName()!=TEXT("M_CoastalGround")) return false;
    auto* Terrain=Cast<UProceduralMeshComponent>(Surface);
    if (Terrain)
    {
        if (!Terrain->ComponentHasTag(TEXT("IslandTerrain")) || Terrain->ComponentHasTag(TEXT("FixedTerrain")) ||
            !Terrain->GetProcMeshSection(0)) return false;
        Section=*Terrain->GetProcMeshSection(0);
    }
    else
    {
        const auto* Placed=Cast<UStaticMeshComponent>(Surface);
        if (!Placed || !ReadIsland(Placed->GetStaticMesh(),Section,Fixed)) return false;
    }
    return true;
}

UProceduralMeshComponent* Publish(UMeshComponent* Surface,FProcMeshSection& Section,const FProcMeshSection& Fixed,
                                  const FTransfer* Stroke=nullptr,TConstArrayView<FIntVector> Saved={})
{
    auto* Terrain=Cast<UProceduralMeshComponent>(Surface);
    if (!Terrain)
    {
        const auto Install=[&](const FProcMeshSection& Part)
        {
            auto* Mesh=NewObject<UProceduralMeshComponent>(Surface->GetOwner());
            Mesh->SetupAttachment(Surface);
            Mesh->SetMobility(EComponentMobility::Static);
            Mesh->ComponentTags.Add(TEXT("IslandTerrain"));
            Mesh->SetCanEverAffectNavigation(false);
            Mesh->SetCollisionProfileName(TEXT("BlockAll"));
            Mesh->SetMaterial(0,Surface->GetMaterial(0));
            Mesh->SetProcMeshSection(0,Part);
            Mesh->RegisterComponent();
            return Mesh;
        };
        Terrain=Install(Section);
        if (!Fixed.ProcIndexBuffer.IsEmpty()) Install(Fixed)->ComponentTags.Add(TEXT("FixedTerrain"));
        Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Surface->SetVisibility(false);
    }
    else if (auto* Active=Terrain->GetProcMeshSection(0); Active->ProcVertexBuffer.Num()==Section.ProcVertexBuffer.Num())
    {
        // No new edges on another stroke in the same patch. Let Chaos update
        // positions without replacing the body or cooking another triangle soup.
        Active->ProcVertexBuffer=MoveTemp(Section.ProcVertexBuffer);
        TArray<FVector> Positions;
        Positions.Reserve(Active->ProcVertexBuffer.Num());
        for (const auto& Vertex : Active->ProcVertexBuffer) Positions.Add(Vertex.Position);
        Terrain->UpdateMeshSection(0,Positions,{},{},{},{});
    }
    else Terrain->SetProcMeshSection(0,Section);
    if (TActorIterator<ASailingSea> Sea(Terrain->GetWorld()); Sea)
        Sea->TrackBeach(*Terrain,Stroke,IslandName(Terrain),Saved);
    return Terrain;
}

// Reject offsets for a different island revision, even if it happens to
// have the same number of vertices. The height is deliberately excluded.
uint32 Layout(const FProcMeshSection& Section)
{
    const auto& F=Section.ProcIndexBuffer;
    uint32 Result=FCrc::MemCrc32(F.GetData(),F.Num()*sizeof(uint32));
    for (const auto& V : Section.ProcVertexBuffer)
    {
        const FIntPoint XY(FMath::RoundToInt(V.Position.X*10.),FMath::RoundToInt(V.Position.Y*10.));
        Result=FCrc::MemCrc32(&XY,sizeof(XY),Result);
    }
    return Result;
}

void Snapshot(FSailingBeachSave& Saved,const FProcMeshSection& Section,int32 Before,FVector2D Centre,double Radius)
{
    const auto& V=Section.ProcVertexBuffer;
    if (Saved.VertexCount!=Before) Saved={};
    if (Before!=V.Num()) Saved.Subdivisions.Emplace(Centre,Radius);
    if (Saved.VertexCount!=V.Num()) Saved.Layout=Layout(Section);
    Saved.VertexCount=V.Num();
    Saved.Columns.Reset();
    Saved.OffsetsCm.Reset();
    for (int32 I=0; I<V.Num(); ++I)
    {
        if (V[I].UV3.X==0.) continue;
        Saved.Columns.Add(I);
        Saved.OffsetsCm.Add(V[I].UV3.X);
    }
}

bool Rebuild(UMeshComponent* Surface,const FSailingBeachSave& Saved)
{
    FProcMeshSection Section,Fixed;
    if (Saved.Columns.Num()!=Saved.OffsetsCm.Num() || Saved.Columns.Num()>Saved.VertexCount ||
        !ReadSurface(Surface,Section,Fixed)) return false;
    // Rebuild only topology. The saved heights already include landslides
    // and overlapping heaps, so applying the shovel forces again would drift.
    auto& V=Section.ProcVertexBuffer;
    for (const auto& Patch : Saved.Subdivisions)
    {
        if (Patch.ContainsNaN() || Patch.Z<=0. || Patch.Z>MaxSettleRadius || V.Num()>=Saved.VertexCount)
            return false;
        const int32 Before=V.Num();
        Refine(Section,FVector2D(Patch),Patch.Z);
        if (V.Num()<=Before) return false;
    }
    if (V.Num()!=Saved.VertexCount || Layout(Section)!=Saved.Layout) return false;
    int32 Previous=INDEX_NONE;
    for (int32 I=0; I<Saved.Columns.Num(); ++I)
    {
        const int32 Column=Saved.Columns[I];
        const double Delta=Saved.OffsetsCm[I];
        if (Column<=Previous || !V.IsValidIndex(Column) || !FMath::IsFinite(Delta)) return false;
        Previous=Column;
        V[Column].UV3.X=Delta;
        V[Column].Position.Z+=Delta;
    }
    UpdateSandNormals(Section,Saved.Columns);
    Publish(Surface,Section,Fixed,nullptr,Saved.PoolMm);
    return true;
}
}

void Restore(ASailingMegaIsland& Islands,const USailingPortSave& Profile)
{
    if (Profile.Beaches.IsEmpty()) return;
    const auto Apply=[&](UMeshComponent* Surface)
    {
        const FName Key=IslandName(Surface);
        if (const auto* Saved=Profile.Beaches.Find(Key); Saved && !Rebuild(Surface,*Saved))
            UE_LOG(LogTemp,Warning,TEXT("Skipping incompatible saved sand geometry for %s"),*Key.ToString());
    };
    TInlineComponentArray<UProceduralMeshComponent*> Terrain(&Islands);
    for (auto* Mesh : Terrain)
        if (Mesh->ComponentHasTag(TEXT("IslandTerrain"))) Apply(Mesh);
    for (TActorIterator<AStaticMeshActor> It(Islands.GetWorld()); It; ++It)
        if (auto* Mesh=It->GetStaticMeshComponent(); Mesh && Mesh->GetStaticMesh() &&
            Profile.Beaches.Contains(Mesh->GetStaticMesh()->GetFName())) Apply(Mesh);
}

bool Dig(UWorld& World, const FVector& Eye, const FVector& Aim, USailingPortSave* Profile,USailingSandSpray** Motion)
{
    const FVector Ray=Aim.GetSafeNormal();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(Shovel),true);
    FHitResult Hit;
    if (Ray.Z>=0. || !World.LineTraceSingleByChannel(Hit,Eye,Eye+Ray*Reach,ECC_Visibility,Query) ||
        Hit.ImpactNormal.Z<=0. ||
        World.LineTraceTestByChannel(Eye,Hit.ImpactPoint-Ray*.5,ECC_Pawn,Query)) return false;

    auto* Surface=Cast<UMeshComponent>(Hit.GetComponent());
    FProcMeshSection Section,Fixed;
    if (!ReadSurface(Surface,Section,Fixed)) return false;
    const FTransform& Frame=Surface->GetComponentTransform();
    const FVector2D Local(Frame.InverseTransformPosition(Hit.ImpactPoint));
    FVector2D Right(Frame.InverseTransformVectorNoScale(FVector(-Ray.Y,Ray.X,0.)));
    if (!Right.Normalize()) Right=FVector2D(0.,1.);
    FVector2D Heap;
    double Radius;
    const int32 Before=Section.ProcVertexBuffer.Num();
    FTransfer Transfer;
    double Immersion=0.;
    if (TActorIterator<ASailingYachtPawn> Yacht(&World); Yacht)
    {
        const double DepthCm=100.*Yacht->SurfaceHeightM(FVector2D(Hit.ImpactPoint)*.01)-Hit.ImpactPoint.Z;
        Immersion=FMath::SmoothStep(1.,14.,DepthCm);
    }
    if (!Scoop(Section,Local,Right,-Frame.GetLocation().Z,Immersion,Heap,Radius,Motion ? &Transfer : nullptr)) return false;
    if (Profile)
    {
        const FName Key=IslandName(Surface);
        if (Key.IsNone()) return false;
        Snapshot(Profile->Beaches.FindOrAdd(Key),Section,Before,Local,Radius);
    }
    // The durable state is already the settled beach. Start rendering and
    // collision from the uncut surface on the newly refined triangles.
    for (const auto& C : Transfer.Columns)
    {
        auto& Vertex=Section.ProcVertexBuffer[C.Index];
        Vertex.Position.Z=C.StartZ;
        Vertex.UV3.X=C.StartOffset;
        Vertex.Normal=C.StartNormal;
        Vertex.Tangent.TangentX=FVector::VectorPlaneProject(FVector::ForwardVector,C.StartNormal).GetSafeNormal();
    }
    auto* Terrain=Publish(Surface,Section,Fixed,Motion ? &Transfer : nullptr);
    if (!Motion) return true;
    auto* Owner=Terrain->GetOwner();
    auto* Spray=Owner->FindComponentByClass<USailingSandSpray>();
    if (!Spray)
    {
        Spray=NewObject<USailingSandSpray>(Owner);
        Spray->SetupAttachment(Owner->GetRootComponent());
        Spray->RegisterComponent();
    }
    Spray->Toss(*Terrain,Eye,Hit.ImpactPoint,Hit.ImpactPoint+Frame.TransformVector(FVector(Heap-Local,0.)),MoveTemp(Transfer));
    *Motion=Spray;
    return true;
}
}
