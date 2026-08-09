// PDBurnStatusComponent.h - stacking burn DoT applied to an enemy when the
// Ignite talent's tower hit lands (see PDProjectile::ApplyOnHitTalentEffects).
// Attached dynamically at runtime, same as PDMarkStatusComponent. Also owns the
// Detonation talent's on-death explosion, since that only ever triggers on an
// actor that is already burning.
#pragma once

#include "ProtoDefense.h"
#include "Components/ActorComponent.h"
#include "PDBurnStatusComponent.generated.h"

UCLASS()
class UPDBurnStatusComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDBurnStatusComponent();

	// Adds one stack, refreshes duration, and remembers who applied it (needed
	// for the Detonation talent check and for re-igniting nearby enemies).
	void ApplyStack(float InDamagePerSecond, float InDuration, int32 InMaxStacks, class APDCharacter* InOwningPlayer);

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	float DamagePerSecond;
	float RemainingDuration;
	float TickAccumulator;
	int32 CurrentStacks;
	int32 MaxStacks;
	TWeakObjectPtr<class APDCharacter> OwningPlayer;

	UFUNCTION()
	void HandleOwnerDestroyed(AActor* DestroyedActor);
};
