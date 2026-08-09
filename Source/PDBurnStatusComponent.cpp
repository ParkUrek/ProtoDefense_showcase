#include "PDBurnStatusComponent.h"
#include "PDCharacter.h"
#include "PDTalentComponent.h"
#include "PDEnemyCharacter.h"
#include "PDHealthComponent.h"
#include "PDDamageTypes.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/DamageType.h"
#include "Engine/World.h"
#include "EngineUtils.h"

UPDBurnStatusComponent::UPDBurnStatusComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	DamagePerSecond = 0.f;
	RemainingDuration = 0.f;
	TickAccumulator = 0.f;
	CurrentStacks = 0;
	MaxStacks = 3;
}

void UPDBurnStatusComponent::BeginPlay()
{
	Super::BeginPlay();
	if (AActor* Owner = GetOwner())
	{
		Owner->OnDestroyed.AddDynamic(this, &UPDBurnStatusComponent::HandleOwnerDestroyed);
	}
}

void UPDBurnStatusComponent::ApplyStack(float InDamagePerSecond, float InDuration, int32 InMaxStacks, APDCharacter* InOwningPlayer)
{
	DamagePerSecond = InDamagePerSecond;
	MaxStacks = InMaxStacks;
	CurrentStacks = FMath::Min(CurrentStacks + 1, MaxStacks);
	RemainingDuration = InDuration;
	OwningPlayer = InOwningPlayer;
}

void UPDBurnStatusComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AActor* Owner = GetOwner();
	if (!Owner || CurrentStacks <= 0)
	{
		return;
	}

	RemainingDuration -= DeltaTime;
	TickAccumulator += DeltaTime;
	while (TickAccumulator >= 1.f)
	{
		TickAccumulator -= 1.f;
		UGameplayStatics::ApplyDamage(Owner, DamagePerSecond * CurrentStacks, nullptr, nullptr, UPDDamageType_Burn::StaticClass());
	}

	if (RemainingDuration <= 0.f)
	{
		CurrentStacks = 0;
		DestroyComponent();
	}
}

void UPDBurnStatusComponent::HandleOwnerDestroyed(AActor* DestroyedActor)
{
	if (CurrentStacks <= 0 || !OwningPlayer.IsValid() || !DestroyedActor)
	{
		return;
	}

	if (!OwningPlayer->TalentComp || !OwningPlayer->TalentComp->HasTalent(EPDTalent::Detonation))
	{
		return;
	}

	const float Radius = OwningPlayer->TalentComp->DetonationRadius;
	const float DamageAmt = OwningPlayer->TalentComp->DetonationDamage;
	const FVector Center = DestroyedActor->GetActorLocation();
	UWorld* World = DestroyedActor->GetWorld();
	if (!World)
	{
		return;
	}

	for (TActorIterator<APDEnemyCharacter> It(World); It; ++It)
	{
		APDEnemyCharacter* Enemy = *It;
		if (!Enemy || Enemy == DestroyedActor || !Enemy->HealthComp->IsAlive())
		{
			continue;
		}
		if (FVector::DistSquared(Enemy->GetActorLocation(), Center) > Radius * Radius)
		{
			continue;
		}

		UGameplayStatics::ApplyDamage(Enemy, DamageAmt, nullptr, DestroyedActor, UPDDamageType_Explosion::StaticClass());

		UPDBurnStatusComponent* Burn = Enemy->FindComponentByClass<UPDBurnStatusComponent>();
		if (!Burn)
		{
			Burn = NewObject<UPDBurnStatusComponent>(Enemy);
			Burn->RegisterComponent();
		}
		Burn->ApplyStack(OwningPlayer->TalentComp->IgniteDamagePerSecond, OwningPlayer->TalentComp->IgniteDuration, OwningPlayer->TalentComp->IgniteMaxStacks, OwningPlayer.Get());
	}
}
