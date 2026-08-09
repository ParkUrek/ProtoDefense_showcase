// PDTalentComponent.h - talent shop bound to the main base. A second, separate
// progression track from UPDLevelComponent: talents are bought with gold while
// standing near APDMainBase instead of earned via XP, and they persist as
// permanent flags/multipliers rather than stacking percentages.
//
// Other systems only ever READ this component (HasTalent() + the tunable
// values below) at the moment they need them:
//   - APDCharacter::ShootBow()   - Volley, and wires Piercing/Ricochet/
//                                  Precision/Mark onto the spawned arrow.
//   - APDTower::Tick()/FireAt()  - Frost aura, Conductor, DoubleShot, Mark
//                                  damage bonus, and wires Ignite/Chain onto
//                                  the spawned bolt.
//   - APDProjectile::NotifyHit() - resolves Piercing/Ricochet/Chain/Precision/
//                                  Mark/Ignite on impact.
// None of them touch the purchase flow; this component owns that entirely.
//
// To add a new talent: add an enum value, register it with AddTalentDef() in
// the constructor, add its tunable UPROPERTYs, then read HasTalent() from
// whichever system implements the effect - same data-driven shape as
// UPDLevelComponent's upgrade pool.
#pragma once

#include "ProtoDefense.h"
#include "Components/ActorComponent.h"
#include "PDLevelComponent.h" // EPDStat - mega talents are unlocked by a trained stat
#include "PDTalentComponent.generated.h"

UENUM(BlueprintType)
enum class EPDTalent : uint8
{
	Piercing,	// 1 - arrows pierce through enemies
	Ricochet,	// 2 - arrows bounce to a nearby enemy
	Precision,	// 3 - crit chance on distant targets
	Volley,		// 4 - bow fires a 3-arrow fan
	Ignite,		// 5 - tower hits apply a burning DoT
	Chain,		// 6 - tower bolts jump between enemies
	DoubleShot,	// 7 - towers fire a second, weaker bolt
	Frost,		// 8 - towers slow enemies in range
	Mark,		// 9 - bow hits mark targets; towers deal bonus dmg + prioritize
	Conductor,	// 10 - towers near the player fire faster
	Detonation,	// 11 - burning enemies explode on death (requires Ignite)
	Conduit,	// 12 - Chain and Ricochet jump one extra time (requires Chain or Ricochet)

	// ---- Mega talents ----
	// Unlocked by training a stat rather than by owning another talent, and far
	// louder than anything above. Their effects live in UPDMegaTalentComponent;
	// only the definition and the purchase flow are shared with ordinary talents.
	AlreadyDead,	// 13 - "Ты уже мёртв": the dodge becomes a long, cutting dash
	Meteor		// 14 - "Метеор": hold jump in mid-air to slam down, damaging on landing
};

USTRUCT()
struct FPDTalentDef
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Talent")
	FString Name;

	UPROPERTY(EditAnywhere, Category = "Talent")
	EPDTalent Id;

	// Empty = always offerable. Otherwise at least one of these must already be purchased.
	UPROPERTY(EditAnywhere, Category = "Talent")
	TArray<EPDTalent> RequiredAny;

	// ---- Mega talents ----
	// A mega talent is kept OUT of the ordinary random pool entirely and is
	// injected by its own weighted roll instead (see InjectMegaOffer). That is the
	// whole reason for the flag: without it a mega would dilute the normal pool
	// from the moment it unlocked, and the 90%/70% promise would be unenforceable.
	UPROPERTY(EditAnywhere, Category = "Talent|Mega")
	bool bIsMega;

	UPROPERTY(EditAnywhere, Category = "Talent|Mega")
	EPDStat RequiredStat;

	UPROPERTY(EditAnywhere, Category = "Talent|Mega")
	int32 RequiredStatLevel;

	FPDTalentDef()
		: Id(EPDTalent::Piercing), bIsMega(false), RequiredStat(EPDStat::MoveSpeed), RequiredStatLevel(0) {}
};

UCLASS(ClassGroup=(ProtoDefense), meta=(BlueprintSpawnableComponent))
class UPDTalentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPDTalentComponent();

	// ---- Economy ----
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Economy")
	float ProximityRadius; // how close to the main base opens the panel

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Economy")
	TArray<int32> PriceTiers; // 100, 175, 275, 400, 550

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Economy")
	int32 PriceStepAfterTiers; // +150 per purchase past the tiers above

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Economy")
	int32 RerollCost;

	// ---- Mega talent roll ----
	// A mega talent is near-guaranteed the first time the player could see it, and
	// merely likely afterwards: the unlock should feel like an event, but passing
	// on one should not mean being shown it forever.
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Mega")
	float MegaFirstRollChance;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Mega")
	float MegaLaterRollChance;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Talents")
	int32 PendingTalents; // unresolved offers; incremented by the game mode, never decays on its own

	// ---- Talent tunables (all EditDefaultsOnly so a Blueprint subclass can retune them) ----
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Piercing")
	int32 PiercingMaxTargets;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Piercing")
	float PiercingDamageFalloffPerHit;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Ricochet")
	float RicochetRadius;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Ricochet")
	float RicochetDamagePct;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Precision")
	float CritChance;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Precision")
	float CritMultiplier;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Precision")
	float CritMinRange;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Volley")
	int32 VolleyExtraShots;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Volley")
	float VolleySpreadDegrees;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Volley")
	float VolleyDamagePct;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Ignite")
	float IgniteDamagePerSecond;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Ignite")
	float IgniteDuration;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Ignite")
	int32 IgniteMaxStacks;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Chain")
	float ChainRadius;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Chain")
	int32 ChainMaxTargets;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Chain")
	float ChainDamagePct;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|DoubleShot")
	float DoubleShotDamagePct;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|DoubleShot")
	float DoubleShotDelay;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Frost")
	float FrostSlowPct;

	// Aura reach as a share of the tower's own firing range.
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Frost")
	float FrostRadiusMult;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Mark")
	float MarkDuration;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Mark")
	float MarkTowerDamageBonusPct;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Conductor")
	float ConductorRadius;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Conductor")
	float ConductorAttackSpeedBonusPct;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Detonation")
	float DetonationDamage;
	UPROPERTY(EditDefaultsOnly, Category = "Talents|Detonation")
	float DetonationRadius;

	UPROPERTY(EditDefaultsOnly, Category = "Talents|Conduit")
	int32 ConduitExtraTargets;

	// ---- Queries for other systems ----
	bool HasTalent(EPDTalent Talent) const { return PurchasedTalents.Contains(Talent); }

	// True when A was bought earlier than B (both must be owned). PurchasedTalents
	// is append-only, so its order IS the acquisition order. Used to decide which
	// of two interacting talents resolves first - see APDProjectile::TryContinueFlight.
	bool WasTakenBefore(EPDTalent A, EPDTalent B) const;
	bool HasAvailableOffer() const { return PendingTalents > 0; }
	bool IsNearMainBase() const { return bNearMainBase; }
	bool IsPanelVisible() const;

	// True when standing next to the base with an unspent offer, i.e. pressing E
	// right now would open the panel.
	bool CanOpenPanel() const { return bNearMainBase && PendingTalents > 0; }
	void TryOpenPanel();
	int32 GetNumOffers() const { return CurrentOffers.Num(); }
	FString GetOfferText(int32 OptionIndex) const;
	int32 GetCurrentPrice() const;

	// So the HUD can style a mega offer differently without knowing what makes a
	// talent mega.
	bool IsOfferMega(int32 OptionIndex) const;

	// ---- Panel actions (bound to keys 1-3 / R / Q on the character) ----
	void PurchaseTalent(int32 OptionIndex);
	void RerollOffers();
	void DismissPanel();

	// Called by the game mode on the configured wave multiples (3, 6, 9, ...).
	void NotifyWaveMilestone();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	TArray<FPDTalentDef> TalentDefs;
	TArray<EPDTalent> PurchasedTalents;
	TArray<int32> CurrentOffers; // indices into TalentDefs

	bool bNearMainBase;
	bool bPanelOpen; // opened with E at the base, closed with Q or by walking away

	// Mega talents already offered at least once. Until a mega talent has actually
	// been SHOWN it keeps the first-roll chance - a failed roll must not quietly
	// downgrade a reveal the player never saw.
	TSet<EPDTalent> MegaTalentsShown;

	void AddTalentDef(const FString& Name, EPDTalent Id);
	void AddTalentDef(const FString& Name, EPDTalent Id, EPDTalent Prereq);
	void AddTalentDef(const FString& Name, EPDTalent Id, EPDTalent PrereqA, EPDTalent PrereqB);
	void AddMegaTalentDef(const FString& Name, EPDTalent Id, EPDStat UnlockStat, int32 UnlockLevel);

	void GenerateOffers();
	bool IsEligible(const FPDTalentDef& Def) const;

	// Rolls for a mega talent and, if it wins, drops it into the freshly built
	// offer list. Called once at the end of GenerateOffers.
	void InjectMegaOffer();
	bool IsMegaUnlocked(const FPDTalentDef& Def) const;

	class APDCharacter* GetOwnerChar() const;
};
