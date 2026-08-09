#include "PDEnemyCharacter.h"
#include "PDHealthComponent.h"
#include "PDLevelComponent.h"
#include "PDCharacter.h"
#include "PDBuildingBase.h"
#include "PDMainBase.h"
#include "PDGameMode.h"
#include "PDEnemyCamp.h"
#include "PDHitFlashComponent.h"
#include "PDDamageTypes.h"
#include "Engine/DamageEvents.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/DamageType.h"
#include "Components/StaticMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "EngineUtils.h"

APDEnemyCharacter::APDEnemyCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	HealthComp = CreateDefaultSubobject<UPDHealthComponent>(TEXT("Health"));
	HealthComp->MaxHealth = 30.f;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	MeshComp->SetupAttachment(RootComponent);
	MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MeshComp->SetRelativeScale3D(FVector(0.9f, 0.9f, 1.7f));
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (CubeMesh.Succeeded())
		{
			MeshComp->SetStaticMesh(CubeMesh.Object);
		}
	}

	HitFlashComp = CreateDefaultSubobject<UPDHitFlashComponent>(TEXT("HitFlash"));
	HitFlashComp->SetTargetMesh(MeshComp); // the visible body, not ACharacter's skeletal mesh

	bUseControllerRotationYaw = false;
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.f, 540.f, 0.f);

	BaseHealth = 30.f;
	BaseDamage = 8.f;
	BaseSpeed = 320.f;
	AttackInterval = 1.1f;
	AggroPlayerRange = 1500.f;
	// A hop (~110 units of apex) is still punished; a charged jump (~520) and the
	// meteor dive are not. Melee should not be able to swat someone out of the sky.
	AttackReachHeight = 200.f;

	// Roughly two capsule widths: close enough that they still arrive shoulder to
	// shoulder, far enough that they stop trying to stand in the same spot.
	SeparationRadius = 110.f;
	// Conservative. Higher values were tried and the stuck-warning count could not
	// tell them apart - see the note in the header about that metric being noise.
	SeparationWeight = 0.25f;
	SeparationUpdateInterval = 0.2f;
	SeparationMaxNeighbours = 6;
	CachedSeparation = FVector::ZeroVector;
	// Staggered at construction so three hundred enemies never recompute on the
	// same frame - the whole point of the interval is to spread that cost out.
	SeparationTimer = FMath::FRandRange(0.f, SeparationUpdateInterval);
	BaseXP = 15.f;
	BaseGold = 7.f;
	BodyColor = FLinearColor(0.15f, 0.75f, 0.2f); // plain grunt: green
	EliteColorBoost = 2.5f;
	BodyEmissiveGain = 1.5f;
	EnemyDisplayName = TEXT("Grunt");

	Damage = BaseDamage;
	XPValue = BaseXP;
	GoldValue = BaseGold;
	bElite = false;
	CachedDifficulty = 1.f;

	RetargetTimer = 0.f;
	AttackTimer = 0.f;
	StuckTimer = 0.f;
	ForcedTargetTimer = 0.f;
	LastStuckCheckPos = FVector::ZeroVector;

	CampState = EPDCampState::Engaged; // unbound enemies never look at this
	CampAnchor = FVector::ZeroVector;

	LodNearDistance = 3500.f;
	LodFarDistance = 7000.f;
	LodTickIntervalMid = 0.066f;  // ~15 Hz
	LodTickIntervalFar = 0.2f;    // ~5 Hz
	LodRefreshInterval = 0.5f;
	LodRefreshTimer = 0.f;
	CurrentTickInterval = -1.f;   // forces the first update to apply
}

void APDEnemyCharacter::UpdateDistanceLod()
{
	const APawn* Player = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
	if (!Player)
	{
		return;
	}

	const float DistSq = FVector::DistSquared(GetActorLocation(), Player->GetActorLocation());

	float Desired = 0.f; // 0 = every frame
	if (DistSq > FMath::Square(LodFarDistance))
	{
		Desired = LodTickIntervalFar;
	}
	else if (DistSq > FMath::Square(LodNearDistance))
	{
		Desired = LodTickIntervalMid;
	}

	if (FMath::IsNearlyEqual(Desired, CurrentTickInterval))
	{
		return; // nothing changed - do not touch the tick functions
	}
	CurrentTickInterval = Desired;

	SetActorTickInterval(Desired);
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		// This is the one that matters: the movement component is where the
		// per-character engine cost lives.
		Move->SetComponentTickInterval(Desired);
	}
}

void APDEnemyCharacter::BindToCamp(APDEnemyCamp* Camp, const FVector& Anchor)
{
	HomeCamp = Camp;
	CampAnchor = Anchor;
	CampState = EPDCampState::Asleep;
}

void APDEnemyCharacter::WakeFromCamp()
{
	// A return trip, once started, is NEVER interrupted - only arriving home ends
	// it (see TickCampBehaviour).
	//
	// Why: shooting a guard wakes the whole camp, so any wake that could cancel a
	// return got re-triggered by every single hit. The guard turned back toward
	// the player, immediately crossed the leash again, turned around again... and
	// stood there twitching on the spot, never closing the distance and never able
	// to attack - which is exactly the bug this replaced. Note the earlier attempt
	// at "cancel only inside the leash" did not help: a guard walking home is
	// inside the leash for all but the first metre of the trip, so the shooter
	// standing at the leash edge still cancelled it on every hit.
	if (CampState == EPDCampState::Asleep)
	{
		CampState = EPDCampState::Engaged;
	}
}

bool APDEnemyCharacter::TickCampBehaviour(float DeltaSeconds)
{
	APDEnemyCamp* Camp = HomeCamp.Get();
	if (!Camp)
	{
		return false;
	}

	if (CampState == EPDCampState::Asleep)
	{
		return true; // dormant: no targeting, no steering, no attacks
	}

	FVector ToAnchor = CampAnchor - GetActorLocation();
	ToAnchor.Z = 0.0;
	const double DistFromHome = ToAnchor.Size();

	if (DistFromHome > Camp->LeashRadius)
	{
		CampState = EPDCampState::Returning; // dragged too far - disengage
	}

	if (CampState == EPDCampState::Returning)
	{
		if (DistFromHome <= Camp->ReturnAcceptRadius)
		{
			// Home again: reset to full strength and go back to sleep. The camp's
			// own proximity check re-aggroes it if the player is still standing
			// there, so this is the only place a return trip ends.
			CampState = EPDCampState::Asleep;
			HealthComp->ResetFull();
			SetTargetActor(nullptr);
		}
		else
		{
			AddMovementInput(ToAnchor.GetSafeNormal());
		}
		return true;
	}

	return false;
}

void APDEnemyCharacter::BeginPlay()
{
	Super::BeginPlay();
	HealthComp->ResetFull();
	LastStuckCheckPos = GetActorLocation();

	// Applied after Super::BeginPlay so the flash component has already built its
	// dynamic materials.
	HitFlashComp->SetBaseColor(BodyColor * (bElite ? EliteColorBoost : BodyEmissiveGain));

	// Registered from the BASE class, so every variant joins the registry without
	// the registry knowing any concrete type exists.
	if (APDGameMode* GM = GetWorld() ? Cast<APDGameMode>(GetWorld()->GetAuthGameMode()) : nullptr)
	{
		GM->RegisterEnemy(this);
	}
}

void APDEnemyCharacter::Destroyed()
{
	if (APDGameMode* GM = GetWorld() ? Cast<APDGameMode>(GetWorld()->GetAuthGameMode()) : nullptr)
	{
		GM->UnregisterEnemy(this);
	}
	Super::Destroyed();
}

void APDEnemyCharacter::InitStats(float Difficulty, bool bInElite)
{
	CachedDifficulty = Difficulty;
	// Filtered here rather than at the spawn sites, so every spawner (waves, camps,
	// rifts, future ones) honours a variant's refusal without knowing it exists.
	bElite = bInElite && CanBeElite();

	const float EliteHPMult = bElite ? 4.f : 1.f;
	const float EliteDmgMult = bElite ? 2.f : 1.f;
	const float EliteRewardMult = bElite ? 4.f : 1.f;

	HealthComp->MaxHealth = BaseHealth * Difficulty * EliteHPMult;
	HealthComp->ResetFull();

	Damage = BaseDamage * (0.5f + 0.5f * FMath::Sqrt(Difficulty)) * EliteDmgMult;
	XPValue = BaseXP * (1.f + 0.2f * (Difficulty - 1.f)) * EliteRewardMult;
	GoldValue = BaseGold * (1.f + 0.2f * (Difficulty - 1.f)) * EliteRewardMult;

	float Speed = FMath::Clamp(BaseSpeed + (Difficulty - 1.f) * 60.f, BaseSpeed, 560.f);
	if (bElite)
	{
		Speed *= 0.85f;
		SetActorScale3D(FVector(1.5f));
	}
	GetCharacterMovement()->MaxWalkSpeed = Speed;

	// Re-applied here as well as in BeginPlay: InitStats runs AFTER BeginPlay (the
	// spawner calls it once SpawnActor returns), so this is the first point that
	// knows whether this one is an elite.
	HitFlashComp->SetBaseColor(BodyColor * (bElite ? EliteColorBoost : BodyEmissiveGain));
}

FVector APDEnemyCharacter::ComputeSeparation() const
{
	const APDGameMode* GM = GetWorld() ? Cast<APDGameMode>(GetWorld()->GetAuthGameMode()) : nullptr;
	if (!GM || SeparationRadius <= 0.f)
	{
		return FVector::ZeroVector;
	}

	const FVector Here = GetActorLocation();
	const double RadiusSq = (double)SeparationRadius * (double)SeparationRadius;

	FVector Push = FVector::ZeroVector;
	int32 Counted = 0;

	// Walks the registry rather than a sphere overlap: the registry is already there,
	// costs nothing to read, and a squared-distance reject is cheaper than any query.
	for (const TWeakObjectPtr<APDEnemyCharacter>& Entry : GM->GetActiveEnemies())
	{
		const APDEnemyCharacter* Other = Entry.Get();
		if (!Other || Other == this)
		{
			continue;
		}

		FVector Away = Here - Other->GetActorLocation();
		Away.Z = 0.0; // horizontal only: a flyer must not be shoved down onto the ground
		const double DistSq = Away.SizeSquared();
		if (DistSq >= RadiusSq || DistSq <= KINDA_SMALL_NUMBER)
		{
			continue;
		}

		// Weighted by how deep the overlap is, so a neighbour at arm's length barely
		// registers and one standing inside you dominates.
		Push += Away.GetSafeNormal() * (1.0 - FMath::Sqrt(DistSq / RadiusSq));

		if (++Counted >= SeparationMaxNeighbours)
		{
			break;
		}
	}

	return Push.GetSafeNormal();
}

void APDEnemyCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	SeparationTimer -= DeltaSeconds;
	if (SeparationTimer <= 0.f)
	{
		SeparationTimer = SeparationUpdateInterval;
		CachedSeparation = ComputeSeparation();
	}


	if (!HealthComp->IsAlive())
	{
		return;
	}

	LodRefreshTimer -= DeltaSeconds;
	if (LodRefreshTimer <= 0.f)
	{
		LodRefreshTimer = LodRefreshInterval;
		UpdateDistanceLod();
	}

	if (TickCampBehaviour(DeltaSeconds))
	{
		return; // asleep at camp, or walking back to it
	}

	AttackTimer -= DeltaSeconds;
	ForcedTargetTimer -= DeltaSeconds;

	RetargetTimer -= DeltaSeconds;
	if (RetargetTimer <= 0.f)
	{
		ChooseTarget();
		RetargetTimer = 0.5f;
	}

	AActor* Target = TargetActor.Get();
	if (!Target)
	{
		return;
	}

	FVector ToTarget = Target->GetActorLocation() - GetActorLocation();
	ToTarget.Z = 0.0;
	const double Dist = ToTarget.Size();

	// Height counts as well as ground distance: ToTarget.Z was zeroed above, so on
	// its own the test would let a melee swing connect with someone directly
	// overhead at any altitude.
	const double VerticalGap = FMath::Abs(Target->GetActorLocation().Z - GetActorLocation().Z);

	if (Dist <= AcceptanceRadiusFor(Target) && VerticalGap <= AttackReachHeightFor(Target))
	{
		// In range: attack on cooldown.
		if (AttackTimer <= 0.f)
		{
			PerformAttack(Target);
			AttackTimer = AttackInterval;
		}
		StuckTimer = 0.f;
		LastStuckCheckPos = GetActorLocation();
	}
	else
	{
		// Steering toward the target, bent away from the crowd. Normalised after
		// blending so the push never changes how FAST they close in, only where they
		// end up standing when they get there.
		const FVector Steer = (ToTarget.GetSafeNormal() + CachedSeparation * SeparationWeight).GetSafeNormal();
		AddMovementInput(Steer);

		if (ShouldIgnoreBlockers())
		{
			StuckTimer = 0.f;
			LastStuckCheckPos = GetActorLocation();
		}
		else
		{
			// Stuck detection: barely moved while trying to walk -> a wall is in the
			// way, so attack the nearest player structure instead.
			StuckTimer += DeltaSeconds;
			if (StuckTimer >= 1.2f)
			{
				if (FVector::DistSquared(GetActorLocation(), LastStuckCheckPos) < 40.0 * 40.0)
				{
					TryAttackNearestBlocker();
				}
				StuckTimer = 0.f;
				LastStuckCheckPos = GetActorLocation();
			}
		}
	}
}

void APDEnemyCharacter::PerformAttack(AActor* Target)
{
	UGameplayStatics::ApplyDamage(Target, Damage, GetController(), this, UDamageType::StaticClass());
}

void APDEnemyCharacter::ChooseTarget()
{
	// A forced target (blocking wall) takes priority until its timer expires.
	if (ForcedTargetTimer > 0.f && TargetActor.IsValid())
	{
		return;
	}

	APDCharacter* Player = Cast<APDCharacter>(UGameplayStatics::GetPlayerCharacter(GetWorld(), 0));
	const bool bPlayerAlive = Player && Player->HealthComp->IsAlive();

	// Camp guards never march on the base - they defend their camp and the leash
	// in TickCampBehaviour drags them home if the player runs.
	if (HomeCamp.IsValid())
	{
		SetTargetActor(bPlayerAlive ? (AActor*)Player : nullptr);
		return;
	}

	if (bPlayerAlive && FVector::Dist(Player->GetActorLocation(), GetActorLocation()) < AggroPlayerRange)
	{
		TargetActor = Player;
		return;
	}

	APDGameMode* GM = GetWorld() ? Cast<APDGameMode>(GetWorld()->GetAuthGameMode()) : nullptr;
	if (GM && GM->MainBase.IsValid())
	{
		TargetActor = GM->MainBase.Get();
		return;
	}

	TargetActor = bPlayerAlive ? (AActor*)Player : nullptr;
}

void APDEnemyCharacter::TryAttackNearestBlocker()
{
	APDBuildingBase* Best = nullptr;
	double BestDistSq = 800.0 * 800.0;

	APDGameMode* RegistryGM = GetWorld() ? Cast<APDGameMode>(GetWorld()->GetAuthGameMode()) : nullptr;
	if (!RegistryGM)
	{
		return;
	}

	for (const TWeakObjectPtr<APDBuildingBase>& Entry : RegistryGM->GetActiveBuildings())
	{
		APDBuildingBase* Building = Entry.Get();
		if (!Building)
		{
			continue;
		}
		const double DistSq = FVector::DistSquared(Building->GetActorLocation(), GetActorLocation());
		if (DistSq < BestDistSq)
		{
			Best = Building;
			BestDistSq = DistSq;
		}
	}

	if (Best)
	{
		TargetActor = Best;
		ForcedTargetTimer = 6.f;
	}
}

float APDEnemyCharacter::AcceptanceRadiusFor(const AActor* Target) const
{
	if (const APDBuildingBase* Building = Cast<APDBuildingBase>(Target))
	{
		return Building->GetApproachRadius();
	}
	return 200.f;
}

float APDEnemyCharacter::AttackReachHeightFor(const AActor* Target) const
{
	// Structures are exempt. They are tall, static, and their origin sits well off
	// the floor - the height limit exists to stop a ground melee reaching a player
	// who is in the air, not to make wall-breaking finicky.
	if (Cast<const APDBuildingBase>(Target))
	{
		return FLT_MAX;
	}

	// Measured from this one's own capsule, so a giant reaches proportionally
	// higher. Without that the boss, whose origin sits ~440 up at 5x scale, would
	// have been locked out of hitting anything at all by its own size.
	float OwnHalfHeight = 88.f;
	if (const UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		OwnHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	}
	return AttackReachHeight + OwnHalfHeight;
}

float APDEnemyCharacter::TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser)
{
	Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);

	if (!HealthComp->IsAlive())
	{
		return 0.f;
	}

	if (EventInstigator)
	{
		LastDamager = EventInstigator;
	}

	// Shooting a guard wakes the whole camp. Harmless to call while this one is
	// already walking home: WakeCamp only rouses the guards that are still asleep,
	// and this one keeps heading back.
	if (HomeCamp.IsValid() && CampState != EPDCampState::Engaged)
	{
		HomeCamp->WakeCamp();
	}

	const float AppliedDamage = ModifyIncomingDamage(DamageAmount);

	// Single place where hit feedback is raised - the damage type carried by the
	// event decides how it is styled (crit / burn / explosion / plain), for both
	// the floating number and the flash.
	const EPDDamagePopupKind PopupKind = PDGetPopupKind(DamageEvent);
	if (APDGameMode* GM = GetWorld() ? Cast<APDGameMode>(GetWorld()->GetAuthGameMode()) : nullptr)
	{
		GM->AddDamagePopup(GetActorLocation() + FVector(0.f, 0.f, 100.f), AppliedDamage, PopupKind);
	}
	HitFlashComp->Flash(PopupKind == EPDDamagePopupKind::Crit);

	if (HealthComp->ApplyDamage(AppliedDamage))
	{
		Die();
	}
	return AppliedDamage;
}

void APDEnemyCharacter::Die()
{
	// Route XP + gold to the killer; towers pass the player through as instigator.
	APDCharacter* Killer = nullptr;
	if (LastDamager.IsValid())
	{
		Killer = Cast<APDCharacter>(LastDamager->GetPawn());
	}
	if (!Killer)
	{
		Killer = Cast<APDCharacter>(UGameplayStatics::GetPlayerCharacter(GetWorld(), 0));
	}

	if (Killer)
	{
		Killer->LevelComp->AddXP(XPValue);
		Killer->AddGold(FMath::RoundToInt(GoldValue * Killer->LevelComp->GoldGainMult));
	}

	APDGameMode* GM = GetWorld() ? Cast<APDGameMode>(GetWorld()->GetAuthGameMode()) : nullptr;
	if (GM)
	{
		GM->EnemiesKilled++;
	}

	OnDeath();
	Destroy();
}
