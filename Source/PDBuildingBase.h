// PDBuildingBase.h - base class for everything the player can construct.
// Owns health, team, grid footprint and mesh setup. Subclasses (Wall / Tower /
// MainBase) only change stats, meshes and behavior hooks.
#pragma once

#include "ProtoDefense.h"
#include "GameFramework/Actor.h"
#include "PDTypes.h"
#include "PDBuildingBase.generated.h"

UCLASS()
class APDBuildingBase : public AActor, public IPDTeamAgent
{
	GENERATED_BODY()

public:
	APDBuildingBase();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	class USceneComponent* SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	class UStaticMeshComponent* MeshComp;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	class UPDHealthComponent* HealthComp;

	// Holds the tint. It owns the mesh's dynamic material instances, so every
	// recolour has to go through it - painting the mesh directly would be undone
	// the first time anything flashed. It also handles the engine cubes arriving
	// with WorldGridMaterial, which has no colour parameter at all.
	UPROPERTY(VisibleAnywhere, Category = "Components")
	class UPDHitFlashComponent* HitFlashComp;

	// One palette for everything the player builds, so walls, towers and the main
	// base read as one faction against the cold scene and the coloured enemies.
	// Set here rather than per subclass on purpose: a new building type inherits
	// the look for free, and a type that wants its own shade overrides this single
	// line in its constructor without anything else changing.
	UPROPERTY(EditDefaultsOnly, Category = "Building")
	FLinearColor BuildingColor;

	// Footprint in grid cells (1 = 1x1, 2 = 2x2, ...). Read by the build manager.
	UPROPERTY(EditDefaultsOnly, Category = "Building")
	int32 GridSize;

	UPROPERTY(EditDefaultsOnly, Category = "Building")
	FString DisplayName;

	// Can this be stacked on top of a wall? Towers say yes.
	UPROPERTY(EditDefaultsOnly, Category = "Building")
	bool bCanStandOnWalls;

	// Selling the main base would end the run, so it opts out.
	UPROPERTY(EditDefaultsOnly, Category = "Building")
	bool bCanBeSold;

	// Energy capacity this occupies for as long as it stands. Unlike gold it is
	// not spent - it is freed again when the building is sold or destroyed.
	// Towers cost 1; walls and the main base are free.
	UPROPERTY(EditDefaultsOnly, Category = "Building")
	int32 EnergyCost;

	// What the player actually paid, so the refund follows escalating prices.
	int32 BuiltCost;

	// Index into UPDBuildManagerComponent::BuildOptions, so selling can give the
	// build slot its count back.
	int32 SourceOptionIndex;

	void SetPurchaseInfo(int32 InCost, int32 InOptionIndex);

	UPROPERTY()
	class APDCharacter* OwnerChar;

	TArray<FIntPoint> Cells; // grid cells this building occupies
	bool bOccupiesUpperLevel; // true when built on top of a wall

	void InitBuilding(class APDCharacter* InOwner, const TArray<FIntPoint>& InCells, bool bInOnWall = false);

	// Hook for subclasses that gain something from being on a wall (see APDTower).
	virtual void OnPlacedOnWall() {}

	// How close a melee enemy must get to hit this building.
	float GetApproachRadius() const;

	// Extra height above the mesh for the HP readout.
	UPROPERTY(EditDefaultsOnly, Category = "Building")
	float HealthBarHeightOffset;

	// World point where an HP readout should sit. Derived from the real mesh
	// bounds, so a wall, a tower mounted on one and the main base all place it
	// correctly without anyone maintaining a per-class offset.
	FVector GetHealthBarAnchor() const;

	virtual void BeginPlay() override;
	virtual void Destroyed() override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;
	virtual EPDTeam GetTeam() const override { return EPDTeam::Player; }

protected:
	// Hook for subclasses (e.g. the main base triggering game over).
	virtual void OnDestroyedByDamage();

	// Fired on every hit that lands, before the health pool is touched. Lets a
	// subclass react to being attacked (the main base shakes the player's camera);
	// walls and towers can opt in later without changing this class.
	virtual void OnDamageTaken(float DamageAmount) {}

	// Constructor-only helper: load an engine primitive mesh and place it.
	void SetupMesh(const TCHAR* MeshPath, const FVector& Scale, const FVector& Offset);
};
