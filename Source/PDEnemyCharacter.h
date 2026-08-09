// PDEnemyCharacter.h - melee monster.
// Deliberately controller-light AI (direct steering in Tick, no NavMesh needed):
// march toward the player if close, otherwise the main base; when blocked by a
// wall, attack the nearest structure - Orcs Must Die style. Stats scale with the
// game mode's time-based difficulty coefficient (Risk of Rain style).
// Swap this for a NavMesh/behavior-tree AI later without touching other systems.
//
// Variants (PDEnemyArmored / PDEnemySwarm / PDEnemyFlyer / PDEnemyRanged /
// PDEnemySplitter) subclass this and only override the protected virtual hooks
// below, so the shared steering/targeting/attack loop in Tick() never needs to
// be duplicated or touched.
#pragma once

#include "ProtoDefense.h"
#include "GameFramework/Character.h"
#include "PDTypes.h"
#include "PDEnemyCharacter.generated.h"

// Where a camp guard is in the sleep -> fight -> walk home cycle.
//
// One enum rather than two bools on purpose: "asleep AND walking home" is not a
// real state, and while it was expressible the two flags could - and did - end
// up disagreeing. See WakeFromCamp().
UENUM()
enum class EPDCampState : uint8
{
	Asleep,     // dormant at the camp, no targeting and no steering
	Engaged,    // awake and hunting the player
	Returning   // dragged past the leash: walking home, deaf to everything
};

UCLASS()
class APDEnemyCharacter : public ACharacter, public IPDTeamAgent
{
	GENERATED_BODY()

public:
	APDEnemyCharacter();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	class UPDHealthComponent* HealthComp;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	class UStaticMeshComponent* MeshComp;

	// Colour flash + scale punch on every hit. Idle cost is zero - it only ticks
	// while a flash is playing.
	UPROPERTY(VisibleAnywhere, Category = "Components")
	class UPDHitFlashComponent* HitFlashComp;

	// ---- Base stats (scaled by InitStats) ----
	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	float BaseHealth;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	float BaseDamage;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	float BaseSpeed;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	float AttackInterval;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	float AggroPlayerRange;

	// How far ABOVE or below itself this one can still land a hit, on top of its
	// own height. Without it the melee check was purely horizontal, so a player
	// several metres up mid-jump was hit exactly as if standing on the ground.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	float AttackReachHeight;

	// ---- Crowding ----
	// Enemies all steer at the same target, so without this they converge on one
	// point, interpenetrate and jam - which the engine reports as "is stuck and
	// failed to move", 30 times in one recorded session. Each one now also steers
	// gently AWAY from its nearest neighbours, so a crowd spreads around its target
	// instead of grinding into it.
	//
	// This is separation steering, the classic flocking rule. The engine's own RVO
	// avoidance was the alternative and was rejected: it is built for a few dozen
	// agents making detours, and this game aims at 300 walking straight at one thing.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Crowding")
	float SeparationRadius;

	// How strongly the push-apart bends the path to the target. Above ~0.6 a crowd
	// starts orbiting instead of arriving.
	//
	// WARNING ABOUT TUNING THIS BY THE LOG: counting "is stuck and failed to move"
	// does NOT measure whether a crowd looks good. Two identical runs of the same
	// 60-enemy pile-up produced 16 and 43 warnings, so the metric's noise swamps any
	// difference between settings - and worse, it rewards the wrong thing: an enemy
	// that gives up and stands still stops warning, while one that keeps jostling
	// its way through carries on warning. Judge this one on screen, not in the log.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Crowding")
	float SeparationWeight;

	// Recomputed on this interval rather than every frame, and staggered per enemy.
	// A crowd rearranges far more slowly than 60 times a second, so the difference is
	// invisible and the cost drops by more than ten times.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Crowding")
	float SeparationUpdateInterval;

	// Hard cap on neighbours considered. Bounds the worst case: without it, the
	// densest point of the biggest wave is exactly where the maths gets slowest.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Crowding")
	int32 SeparationMaxNeighbours;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	float BaseXP;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	float BaseGold;

	// Shown on the preparation screen ("6 x Swarm").
	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	FString EnemyDisplayName;

	// Silhouette colour, so a type is readable at a glance. Each variant sets its
	// own in its constructor; applied through HitFlashComp, which owns the dynamic
	// materials. Elites get a brightened version of the same hue.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	FLinearColor BodyColor;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	float EliteColorBoost;

	// Pushes the body colour above 1.0 so bloom picks it up and the silhouette
	// GLOWS instead of merely being coloured. Costs nothing - no extra light, no
	// extra draw - and it is what makes a body read through the haze at distance.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	float BodyEmissiveGain;

	// ---- Distance LOD ----
	// Measurement showed our own Tick body is cheap (~0.5 us per enemy); what
	// actually costs is the ENGINE work each character does every frame, above all
	// CharacterMovement. So the throttle is applied to the movement component as
	// well as to this actor - throttling only our Tick would save almost nothing.
	// Movement stays correct, it just integrates in bigger steps far from the player.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Performance")
	float LodNearDistance;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Performance")
	float LodFarDistance;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Performance")
	float LodTickIntervalMid;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Performance")
	float LodTickIntervalFar;

	// How often the LOD band itself is re-evaluated (cheap, but pointless per frame).
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Performance")
	float LodRefreshInterval;

	// Runtime (post-scaling) values.
	float Damage;
	float XPValue;
	float GoldValue;
	bool bElite;
	float CachedDifficulty; // Difficulty passed to the last InitStats() call; variants may reuse it (e.g. splitter fragments).

	// Called by the game mode right after spawning.
	void InitStats(float Difficulty, bool bInElite);

	// ---- Camp binding (see APDEnemyCamp) ----
	// A camp guard is dormant until woken, only ever fights the player, and is
	// leashed to its camp: run far enough away and it walks home, heals and goes
	// back to sleep. Unbound enemies are completely unaffected by any of this.
	void BindToCamp(class APDEnemyCamp* Camp, const FVector& Anchor);
	bool IsCampBound() const { return HomeCamp.IsValid(); }
	bool IsCampAsleep() const { return CampState == EPDCampState::Asleep; }

	// Wakes a DORMANT guard. One that is already walking home is left walking:
	// see the implementation for why.
	void WakeFromCamp();

	virtual void BeginPlay() override;
	virtual void Destroyed() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, class AController* EventInstigator, AActor* DamageCauser) override;
	virtual EPDTeam GetTeam() const override { return EPDTeam::Monsters; }

protected:
	// ---- Variant hooks: override in subclasses, never touch Tick()/Die() directly ----

	// Applied to incoming damage before it reaches the health pool (armor plating).
	virtual float ModifyIncomingDamage(float DamageAmount) const { return DamageAmount; }

	// True skips wall-stuck detection in Tick() (e.g. flyers go over walls, not through them).
	virtual bool ShouldIgnoreBlockers() const { return false; }

	// Distance at which the enemy stops closing in and starts attacking.
	virtual float AcceptanceRadiusFor(const AActor* Target) const;

	// Vertical half-window in which a hit can still land. Anything that attacks at
	// range (flyers, archers) overrides this by raising AttackReachHeight.
	virtual float AttackReachHeightFor(const AActor* Target) const;

	// What happens on a successful hit once in range. Default: a melee swing.
	virtual void PerformAttack(AActor* Target);

	// Picks TargetActor for this tick's steering. Default: the player if aggro'd, else the main base.
	virtual void ChooseTarget();

	// Called from Die(), just before the actor is destroyed (e.g. splitter spawns fragments here).
	virtual void OnDeath() {}

	// May this one be promoted to an elite? The elite path rescales the actor, so
	// a variant that manages its own size (see APDEnemyBoss) opts out here rather
	// than the spawner having to know which types are eligible.
	virtual bool CanBeElite() const { return true; }

	void SetTargetActor(AActor* NewTarget) { TargetActor = NewTarget; }

protected:
	TWeakObjectPtr<class APDEnemyCamp> HomeCamp;

private:
	TWeakObjectPtr<AActor> TargetActor;
	TWeakObjectPtr<AController> LastDamager;

	float RetargetTimer;
	float AttackTimer;
	float StuckTimer;
	float ForcedTargetTimer;
	FVector LastStuckCheckPos;

	// Cached between recomputes; a unit-ish vector pointing away from the crowd.
	FVector CachedSeparation;
	float SeparationTimer;

	FVector ComputeSeparation() const;

	// Camp state
	EPDCampState CampState;
	FVector CampAnchor;

	// Returns true when it fully handled this tick (dormant, or walking home),
	// meaning the normal targeting/steering loop must not run.
	bool TickCampBehaviour(float DeltaSeconds);

	float LodRefreshTimer;
	float CurrentTickInterval;
	void UpdateDistanceLod();

	void TryAttackNearestBlocker(); // stuck on a wall -> smash it
	void Die();
};
