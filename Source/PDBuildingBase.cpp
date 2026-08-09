#include "PDBuildingBase.h"
#include "PDHealthComponent.h"
#include "PDHitFlashComponent.h"
#include "PDGameMode.h"
#include "Components/StaticMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/World.h"
#include "EngineUtils.h"

APDBuildingBase::APDBuildingBase()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = SceneRoot;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	MeshComp->SetupAttachment(SceneRoot);
	MeshComp->SetCollisionProfileName(TEXT("BlockAll"));

	HealthComp = CreateDefaultSubobject<UPDHealthComponent>(TEXT("Health"));
	HealthComp->MaxHealth = 200.f;

	HitFlashComp = CreateDefaultSubobject<UPDHitFlashComponent>(TEXT("HitFlash"));
	// Named explicitly rather than left to FindComponentByClass - that is the
	// documented trap in this component, and being explicit costs one line.
	HitFlashComp->SetTargetMesh(MeshComp);

	// Ivory: warm and light against a cold, desaturated scene, which is what makes
	// player structures read as "ours" at a glance with no UI saying so. Bright,
	// but still below the ~0.9 ceiling a real material's base colour can reach, so
	// it takes the light rather than clipping to a flat white shape - past that a
	// lit face just saturates and the building loses its form.
	BuildingColor = FLinearColor(0.72f, 0.69f, 0.60f);

	GridSize = 1;
	DisplayName = TEXT("Building");
	OwnerChar = nullptr;
	bCanStandOnWalls = false;
	bCanBeSold = true;
	EnergyCost = 0;
	bOccupiesUpperLevel = false;
	BuiltCost = 0;
	SourceOptionIndex = INDEX_NONE;
	HealthBarHeightOffset = 60.f;

	SetupMesh(TEXT("/Engine/BasicShapes/Cube.Cube"), FVector(1.8f, 1.8f, 1.8f), FVector(0.f, 0.f, 90.f));
}

void APDBuildingBase::SetupMesh(const TCHAR* MeshPath, const FVector& Scale, const FVector& Offset)
{
	ConstructorHelpers::FObjectFinder<UStaticMesh> MeshFinder(MeshPath);
	if (MeshFinder.Succeeded())
	{
		MeshComp->SetStaticMesh(MeshFinder.Object);
	}
	MeshComp->SetRelativeScale3D(Scale);
	MeshComp->SetRelativeLocation(Offset);
}

void APDBuildingBase::InitBuilding(class APDCharacter* InOwner, const TArray<FIntPoint>& InCells, bool bInOnWall)
{
	OwnerChar = InOwner;
	Cells = InCells;
	bOccupiesUpperLevel = bInOnWall;

	if (bInOnWall)
	{
		OnPlacedOnWall();
	}
}

void APDBuildingBase::SetPurchaseInfo(int32 InCost, int32 InOptionIndex)
{
	BuiltCost = InCost;
	SourceOptionIndex = InOptionIndex;
}

float APDBuildingBase::GetApproachRadius() const
{
	// Half-diagonal of the footprint plus a melee reach margin.
	return GridSize * PD_CELL_SIZE * 0.5f * 1.42f + 90.f;
}

FVector APDBuildingBase::GetHealthBarAnchor() const
{
	if (!MeshComp)
	{
		return GetActorLocation() + FVector(0.f, 0.f, HealthBarHeightOffset);
	}

	// Component bounds are already in world space, so this follows the mesh's own
	// scale and offset - including a tower sitting a wall's height off the ground.
	const FBoxSphereBounds MeshBounds = MeshComp->Bounds;
	return FVector(MeshBounds.Origin.X, MeshBounds.Origin.Y,
		MeshBounds.Origin.Z + MeshBounds.BoxExtent.Z + HealthBarHeightOffset);
}

void APDBuildingBase::BeginPlay()
{
	Super::BeginPlay();
	HealthComp->ResetFull();

	// Here and not in the constructor: dynamic material instances cannot be created
	// at construction time. Super::BeginPlay has already run every component's
	// BeginPlay by this point, so the mesh and its materials are resolved.
	HitFlashComp->SetBaseColor(BuildingColor);

	// Same pattern as the enemies: registered from the base class so walls, towers,
	// the main base and anything added later are all covered automatically.
	if (APDGameMode* GM = GetWorld() ? Cast<APDGameMode>(GetWorld()->GetAuthGameMode()) : nullptr)
	{
		GM->RegisterBuilding(this);
	}
}

void APDBuildingBase::Destroyed()
{
	UWorld* World = GetWorld();

	// Free our grid cells whichever way we were removed.
	APDGameMode* GM = World ? Cast<APDGameMode>(World->GetAuthGameMode()) : nullptr;
	if (GM)
	{
		GM->ReleaseCells(Cells, bOccupiesUpperLevel);
		GM->UnregisterBuilding(this);
	}

	// Anything standing on our roof loses its footing and comes down with us -
	// destroyed, sold, doesn't matter. Without this a tower mounted on a wall
	// stayed hovering in mid-air after the wall died.
	if (World && !World->bIsTearingDown && !bOccupiesUpperLevel && Cells.Num() > 0)
	{
		// Collect first, destroy after: mutating the level while iterating it is
		// asking for trouble.
		TArray<APDBuildingBase*> Mounted;
		for (TActorIterator<APDBuildingBase> It(World); It; ++It)
		{
			APDBuildingBase* Other = *It;
			if (!Other || Other == this || !Other->bOccupiesUpperLevel || Other->IsActorBeingDestroyed())
			{
				continue;
			}
			for (const FIntPoint& Cell : Other->Cells)
			{
				if (Cells.Contains(Cell))
				{
					Mounted.Add(Other);
					break;
				}
			}
		}

		for (APDBuildingBase* MountedBuilding : Mounted)
		{
			MountedBuilding->Destroy();
		}
	}

	Super::Destroyed();
}

float APDBuildingBase::TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser)
{
	Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);

	if (!HealthComp->IsAlive())
	{
		return 0.f;
	}

	OnDamageTaken(DamageAmount);

	if (HealthComp->ApplyDamage(DamageAmount))
	{
		OnDestroyedByDamage();
		Destroy();
	}
	return DamageAmount;
}

void APDBuildingBase::OnDestroyedByDamage()
{
	// Base implementation: nothing. Subclasses override.
}
