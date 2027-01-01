#include "SailingSandFlow.h"
#include "SailingPhysics.h"
#include "SailingPortState.h"
#include "SailingSand.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace Sailing::Sand
{
namespace
{
constexpr float Gravity=9.81f;
constexpr float Dry=.00025f;
constexpr int32 Block=8;
const FIntPoint East(1,0), North(0,1);

FIntPoint Tile(FIntPoint P)
{
    return {FMath::FloorToInt(double(P.X)/Block),FMath::FloorToInt(double(P.Y)/Block)};
}
FVector2D Point(FIntPoint P) { return FVector2D(P.X,P.Y)*FBeachFlow::StepM; }
}

void FBeachFlow::Track(UProceduralMeshComponent& Mesh,const FTransfer* Stroke,FName Name,
                       TConstArrayView<FIntVector> Saved)
{
    auto* Beach=Beaches.FindByPredicate([&](const FBeach& B){return B.Mesh.Get()==&Mesh;});
    if (!Beach) Beach=&Beaches.AddDefaulted_GetRef();
    Beach->Name=Name;
    Beach->Rebuild(Mesh,Stroke);
    if (Saved.IsEmpty() || Saved.Num()>Beach->Cells.Num()) return;
    for (const auto& Column : Saved)
    {
        if (Column.Z<=0 || Column.Z>20000) continue;
        if (const auto* I=Beach->Index.Find({Column.X,Column.Y}))
            Beach->Cells[*I].Depth=.001f*Column.Z;
    }
}

void FBeachFlow::Save(USailingPortSave& Profile) const
{
    for (const auto& B : Beaches)
    {
        auto* Data=Profile.Beaches.Find(B.Name);
        if (!B.Mesh.IsValid() || !Data || Data->VertexCount!=B.VertexCount) continue;
        Data->PoolMm.Reset();
        for (const auto& C : B.Cells)
            if (C.Blend==1.f && C.Depth>=.001f)
                Data->PoolMm.Emplace(C.Key.X,C.Key.Y,FMath::RoundToInt(C.Depth*1000.f));
    }
}

void FBeachFlow::FBeach::Rebuild(UProceduralMeshComponent& Ground,const FTransfer* Stroke)
{
    Mesh=&Ground;
    auto& Section=*Ground.GetProcMeshSection(0);
    const auto& V=Section.ProcVertexBuffer;
    const auto& F=Section.ProcIndexBuffer;
    const FTransform Frame=Ground.GetComponentTransform();
    VertexCount=V.Num();
    // One block of untouched shore surrounds every changed sample. Only
    // the outer ring exchanges water with the ocean. Never seed a new cut
    // from its excavated height, even on the first frame after loading.
    TSet<FIntPoint> Core, Tiles, Edits;
    TArray<FVector> P;
    P.Reserve(V.Num());
    const auto Mark=[&](int32 I, double Offset)
    {
        if (FMath::Abs(Offset)<.1 || P[I].Z>.85+FMath::Max(0.,V[I].UV3.X-Offset)*.01) return;
        const FIntPoint Key(FMath::RoundToInt(P[I].X),FMath::RoundToInt(P[I].Y));
        Core.Add(Tile(Key));
        if (FMath::Abs(Offset)>.5) Edits.Add(Key);
    };
    for (int32 I=0;I<V.Num();++I)
    {
        FVector Q=Frame.TransformPosition(V[I].Position)*.01;
        Q.X/=StepM;
        Q.Y/=StepM;
        P.Add(Q);
        Mark(I,V[I].UV3.X);
    }
    if (Stroke) for (const auto& C : Stroke->Columns) Mark(C.Index,C.EndOffset);
    for (const auto& Key : Core)
        for (int32 Y=-1;Y<=1;++Y)
            for (int32 X=-1;X<=1;++X)
                Tiles.Add(Key+FIntPoint(X,Y));

    auto Old=MoveTemp(Cells);
    auto Previous=MoveTemp(Index);
    Boundary.Reset();
    Bounds.Init();
    if (Tiles.IsEmpty()) return;
    FIntPoint Lower(MAX_int32,MAX_int32),Upper(MIN_int32,MIN_int32);
    for (FIntPoint Key : Tiles)
    {
        Lower=Lower.ComponentMin(Key*Block);
        Upper=Upper.ComponentMax(Key*Block+FIntPoint(Block-1,Block-1));
    }
    Cells.Reserve(Tiles.Num()*Block*Block);
    Index.Reserve(Tiles.Num()*Block*Block);
    // Rasterize the actual collision triangles once. Barycentric bindings
    // let a moving blade or a slumping bank displace water on every step.
    for (int32 I=0;I<F.Num();I+=3)
    {
        const int32 A=F[I], B=F[I+1], C=F[I+2];
        if (FMath::Min3(P[A].X,P[B].X,P[C].X)>Upper.X || FMath::Max3(P[A].X,P[B].X,P[C].X)<Lower.X ||
            FMath::Min3(P[A].Y,P[B].Y,P[C].Y)>Upper.Y || FMath::Max3(P[A].Y,P[B].Y,P[C].Y)<Lower.Y) continue;
        const FVector2D U(P[A]), D=FVector2D(P[B])-U, E=FVector2D(P[C])-U;
        const double Det=D^E;
        if (FMath::Abs(Det)<1.e-9) continue;
        const FIntPoint Lo(FMath::CeilToInt(FMath::Min3(P[A].X,P[B].X,P[C].X)),
                           FMath::CeilToInt(FMath::Min3(P[A].Y,P[B].Y,P[C].Y)));
        const FIntPoint Hi(FMath::FloorToInt(FMath::Max3(P[A].X,P[B].X,P[C].X)),
                           FMath::FloorToInt(FMath::Max3(P[A].Y,P[B].Y,P[C].Y)));
        const FIntPoint First=Tile(Lo.ComponentMax(Lower)), Last=Tile(Hi.ComponentMin(Upper));
        for (int32 J=First.Y;J<=Last.Y;++J)
        for (int32 K=First.X;K<=Last.X;++K)
        {
            if (!Tiles.Contains({K,J})) continue;
            for (int32 Y=FMath::Max(Lo.Y,J*Block);Y<=FMath::Min(Hi.Y,J*Block+Block-1);++Y)
            for (int32 X=FMath::Max(Lo.X,K*Block);X<=FMath::Min(Hi.X,K*Block+Block-1);++X)
            {
                const FVector2D R=FVector2D(X,Y)-U;
                const double B1=(R^E)/Det, B2=(D^R)/Det, B0=1.-B1-B2;
                const FIntPoint Key(X,Y);
                if (FMath::Min3(B0,B1,B2)<-1.e-6 || Index.Contains(Key)) continue;
                Index.Add(Key,Cells.Num());
                auto& Cell=Cells.AddDefaulted_GetRef();
                Cell.Key=Key;
                Cell.Triangle={A,B,C};
                Cell.Weights=FVector3f(B0,B1,B2);
                Cell.Bed=B0*P[A].Z+B1*P[B].Z+B2*P[C].Z;
                Bounds+=Point(Key);
                if (const auto* Found=Previous.Find(Key))
                {
                    const auto& Prior=Old[*Found];
                    Cell.Depth=Prior.Depth;
                    Cell.Velocity=Prior.Velocity;
                    Cell.Air=Prior.Air;
                }
                else
                {
                    const float Rest=Cell.Bed-.01f*Frame.GetScale3D().Z*
                        (B0*V[A].UV3.X+B1*V[B].UV3.X+B2*V[C].UV3.X);
                    Cell.Depth=FMath::Max(0.f,-Rest);
                }
            }
        }
    }
    const auto Neighbor=[&](FIntPoint Key){const auto* I=Index.Find(Key);return I ? *I : INDEX_NONE;};
    for (int32 I=0;I<Cells.Num();++I)
    {
        auto& C=Cells[I];
        C.East=Neighbor(C.Key+East);
        C.North=Neighbor(C.Key+North);
        C.bBoundary=C.East<0 || C.North<0 || !Index.Contains(C.Key-East) || !Index.Contains(C.Key-North);
        if (C.bBoundary) Boundary.Add(I);
    }
    // Follow the actual rim, not the square allocation boundary. Keep
    // ordinary breaker foam and clear water on the untouched outer apron.
    for (FIntPoint Key : Edits)
        for (int32 Y=1-Block;Y<Block;++Y)
        for (int32 X=1-Block;X<Block;++X)
        {
            const int32 R2=X*X+Y*Y;
            if (R2>=Block*Block) continue;
            if (const auto* J=Index.Find(Key+FIntPoint(X,Y)))
                Cells[*J].Blend=FMath::Max(Cells[*J].Blend,1.f-FMath::SmoothStep(2.f,float(Block),FMath::Sqrt(float(R2))));
        }
}

void FBeachFlow::FBeach::Step(float Dt)
{
    // Finite-volume shallow water with a local Lax-Friedrichs flux. Rebuild
    // the wet columns above the higher bed on each face. The hydrostatic
    // correction cancels pressure at rest, even on a steep dry sill.
    const float Ratio=Dt/StepM;
    const auto Exchange=[&](FCell& A,FCell& B,FVector2f N)
    {
        const float Lip=FMath::Max(A.Bed,B.Bed);
        const float L=FMath::Max(0.f,A.Depth+(A.Bed-Lip));
        const float R=FMath::Max(0.f,B.Depth+(B.Bed-Lip));
        if (L+R<=0.f) return;
        const float U=A.Velocity|N, V=B.Velocity|N;
        const float Speed=FMath::Max(FMath::Abs(U)+FMath::Sqrt(Gravity*L),FMath::Abs(V)+FMath::Sqrt(Gravity*R));
        const float Out=.5f*Ratio*L*(U+Speed), In=.5f*Ratio*R*(Speed-V);
        const float Flux=Out-In;
        // Upwind tangential momentum with the actual mass flux. Applying
        // gravity-wave diffusion across the stream erases small eddies.
        const FVector2f Donor=Flux>0 ? A.Velocity : B.Velocity;
        const FVector2f Momentum=Flux*Donor+(Out*U-In*V-Flux*(Donor|N))*N;
        const FVector2f Pressure=(.25f*Gravity*Ratio*(L*L-R*R))*N;
        const float Foam=Flux*(Flux>0 ? A.Air : B.Air);
        A.Delta+=FVector4f(-Flux,Pressure.X-Momentum.X,Pressure.Y-Momentum.Y,-Foam);
        B.Delta+=FVector4f( Flux,Pressure.X+Momentum.X,Pressure.Y+Momentum.Y, Foam);
        // Shear at turns and compressive fronts entrain small bubbles.
        const float Curl=FMath::Abs((A.Velocity-B.Velocity)^N);
        const float Mix=FMath::Max(0.f,.52f*Curl+U-V-.045f);
        A.Shear+=Mix;
        B.Shear+=Mix;
    };
    for (auto& C : Cells)
    {
        if (C.East>=0) Exchange(C,Cells[C.East],FVector2f(1,0));
        if (C.North>=0) Exchange(C,Cells[C.North],FVector2f(0,1));
    }
    for (auto& C : Cells)
    {
        if (!C.bBoundary)
        {
            const float H=FMath::Max(0.f,C.Depth+C.Delta.X);
            if (H>Dry)
            {
                const auto Q=C.Velocity*C.Depth+FVector2f(C.Delta.Y,C.Delta.Z);
                const float Speed=Q.Size()/H;
                const float Drag=.35f+.026f*Speed/FMath::Max(.006f,H);
                C.Velocity=Q/(H*FMath::Max(1.f+Drag*Dt,Speed/4.f));
                C.Air=FMath::Clamp(((C.Air*C.Depth+C.Delta.W)/H+Dt*3.7f*C.Shear)/(1.f+Dt*1.45f),0.f,1.f);
            }
            else { C.Velocity=FVector2f::ZeroVector; C.Air=0; }
            C.Depth=H;
        }
        C.Delta=FVector4f(0,0,0,0);
        C.Shear=0;
    }
}

void FBeachFlow::FBeach::Advance(float Seconds,const FSeaFrame& Frame)
{
    const auto& V=Mesh->GetProcMeshSection(0)->ProcVertexBuffer;
    const auto& Transform=Mesh->GetComponentTransform();
    const float Z=Transform.GetLocation().Z*.01;
    const float Scale=Transform.GetScale3D().Z*.01;
    for (auto& C : Cells)
    {
        const auto& T=C.Triangle;
        const auto& W=C.Weights;
        const float Bed=Z+Scale*(V[T.X].Position.Z*W.X+V[T.Y].Position.Z*W.Y+V[T.Z].Position.Z*W.Z);
        // A wet blade or falling heap entrains air. Keep the mass of the
        // water column unchanged so the moving bottom drives a real pulse.
        if (C.Depth>.006f) C.Air=FMath::Min(1.f,C.Air+FMath::Abs(Bed-C.Bed)*5.f);
        C.Bed=Bed;
    }
    for (int32 I : Boundary)
    {
        auto& C=Cells[I];
        if (C.Bed>.6f) continue;
        C.Depth=FMath::Max(0.f,float(SeaHeight(Point(C.Key),Frame,true))-C.Bed);
    }
    while (Seconds>0)
    {
        float Speed=1.f;
        for (const auto& C : Cells)
            Speed=FMath::Max(Speed,C.Velocity.Size()+FMath::Sqrt(Gravity*C.Depth));
        const float Dt=FMath::Min(Seconds,float(.38*StepM)/Speed);
        Step(Dt);
        Seconds-=Dt;
    }
}

void FBeachFlow::Advance(float Seconds,const FSeaFrame& Frame,FVector2D FocusM)
{
    Beaches.RemoveAllSwap([](const FBeach& B)
    {
        auto* Mesh=B.Mesh.Get();
        const auto* Section=Mesh ? Mesh->GetProcMeshSection(0) : nullptr;
        return !Section || B.Cells.IsEmpty() || Section->ProcVertexBuffer.Num()!=B.VertexCount;
    });
    for (auto& B : Beaches)
        if (B.Bounds.ComputeSquaredDistanceToPoint(FocusM)<1600.)
            B.Advance(FMath::Min(Seconds,.15f),Frame);
}

FLinearColor FBeachFlow::Texel(const FCell& C)
{
    // Dry nodes bury the ocean below the collision surface. A shallow wet
    // edge emerges continuously, without exposing the low-poly ocean datum.
    const float H=C.Bed+C.Depth-.056f*(1.f-FMath::SmoothStep(0.f,.006f,C.Depth));
    return {(C.Depth>Dry ? H : FMath::Min(H,.23f))*C.Blend,C.Velocity.X*C.Blend,C.Velocity.Y*C.Blend,
            C.Blend+(C.Blend==1.f ? C.Air : 0.f)};
}

double FBeachFlow::Height(FVector2D P,double Ocean) const
{
    const FVector2D UV=P/StepM;
    const FIntPoint Lo(FMath::FloorToInt(UV.X),FMath::FloorToInt(UV.Y));
    for (const auto& B : Beaches)
    {
        if (!B.Bounds.IsInside(P)) continue;
        const auto Sample=[&](FIntPoint Key)->double
        {
            const auto* I=B.Index.Find(Key);
            if (!I) return Ocean;
            const auto& C=B.Cells[*I];
            return Texel(C).R+(1.-C.Blend)*Ocean;
        };
        return FMath::Lerp(FMath::Lerp(Sample(Lo),Sample(Lo+East),UV.X-Lo.X),
                           FMath::Lerp(Sample(Lo+North),Sample(Lo+North+East),UV.X-Lo.X),UV.Y-Lo.Y);
    }
    return Ocean;
}

void FBeachFlow::Publish(UMaterialInstanceDynamic& Water,TObjectPtr<UTexture2D>& Texture,FVector2D FocusM)
{
    const FIntPoint Origin(FMath::RoundToInt(FocusM.X/StepM)-Width/2,FMath::RoundToInt(FocusM.Y/StepM)-Width/2);
    FUpload::FSlot Data;
    for (const auto& B : Beaches)
    {
        if (B.Bounds.ComputeSquaredDistanceToPoint(FocusM)>2.*FMath::Square(Width*StepM*.5)) continue;
        for (const auto& C : B.Cells)
        {
            const auto At=C.Key-Origin;
            const int32 Margin=FMath::Min(FMath::Min(At.X,At.Y),Width-1-FMath::Max(At.X,At.Y));
            if (Margin<1) continue;
            if (!Data)
            {
                Data=FUpload::Acquire(Uploads,Width*Width);
                FMemory::Memzero(Data->Pixels.GetData(),Data->Pixels.Num()*sizeof(FFloat16Color));
            }
            auto Color=Texel(C);
            if (Margin<10)
            {
                Color.A=C.Blend;
                Color*=FMath::SmoothStep(0.f,10.f,float(Margin));
            }
            Data->Pixels[At.Y*Width+At.X]=FFloat16Color(Color);
        }
    }
    if (!Data)
    {
        if (bBound) Water.SetVectorParameterValue(TEXT("SandWindow"),FLinearColor::Transparent);
        bBound=false;
        return;
    }
    if (!Texture)
    {
        Texture=UTexture2D::CreateTransient(Width,Width,PF_FloatRGBA);
        Texture->SRGB=false;
        Texture->NeverStream=true;
        Texture->Filter=TF_Bilinear;
        Texture->UpdateResource();
    }
    Data->Regions.Emplace(0,0,Width,Width);
    FUpload::Submit(*Texture,MoveTemp(Data));
    if (!bBound) Water.SetTextureParameterValue(TEXT("SandFlow"),Texture);
    const auto Corner=(Point(Origin)-FVector2D(.5*StepM,.5*StepM))*100.;
    Water.SetVectorParameterValue(TEXT("SandWindow"),FLinearColor(Corner.X,Corner.Y,.01/(Width*StepM),0));
    bBound=true;
}
}
