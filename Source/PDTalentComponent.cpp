#include "PDTalentComponent.h"
#include "PDCharacter.h"
#include "PDGameMode.h"
#include "PDMainBase.h"

UPDTalentComponent::UPDTalentComponent()
{
	PrimaryComponentTick.bCanEverTick = true;

	ProximityRadius = 400.f;
	PriceTiers.Add(100);
	PriceTiers.Add(175);
	PriceTiers.Add(275);
	PriceTiers.Add(400);
	PriceTiers.Add(550);
	PriceStepAfterTiers = 150;
	RerollCost = 40;
	PendingTalents = 0;

	MegaFirstRollChance = 0.9f;
	MegaLaterRollChance = 0.7f;

	PiercingMaxTargets = 3;
	PiercingDamageFalloffPerHit = 0.2f;

	RicochetRadius = 600.f;
	RicochetDamagePct = 0.5f;

	CritChance = 0.2f;
	CritMultiplier = 2.f;
	CritMinRange = 1000.f;

	VolleyExtraShots = 2; // 1 + 2 = 3 arrows total
	VolleySpreadDegrees = 16.f; // was 8 - twice as wide a fan
	VolleyDamagePct = 0.6f;

	IgniteDamagePerSecond = 4.f;
	IgniteDuration = 5.f;
	IgniteMaxStacks = 3;

	ChainRadius = 500.f;
	ChainMaxTargets = 2;
	ChainDamagePct = 0.6f;

	DoubleShotDamagePct = 0.7f;
	DoubleShotDelay = 0.1f;

	FrostSlowPct = 0.5f; // 25% base + another 25 points
	FrostRadiusMult = 0.7f; // -30% reach vs the tower's firing range

	MarkDuration = 4.f;
	MarkTowerDamageBonusPct = 0.4f;

	ConductorRadius = 800.f;
	ConductorAttackSpeedBonusPct = 0.3f;

	DetonationDamage = 60.f;
	DetonationRadius = 300.f;

	ConduitExtraTargets = 1;

	bNearMainBase = false;
	bPanelOpen = false;

	AddTalentDef(TEXT("Piercing - arrows pass through up to 3 enemies (-20% damage each)"), EPDTalent::Piercing);
	AddTalentDef(TEXT("Ricochet - bounces to the nearest enemy within 600 (50% damage). Which one triggers first depends on the order you took this and Piercing"), EPDTalent::Ricochet);
	AddTalentDef(TEXT("Precision - 20% chance of a x2 crit on targets beyond 1000"), EPDTalent::Precision);
	AddTalentDef(TEXT("Volley - a 3-arrow fan, 60% damage each"), EPDTalent::Volley);
	AddTalentDef(TEXT("Ignite - towers set enemies alight: 4 damage/s for 5 s, stacks up to 3"), EPDTalent::Ignite);
	AddTalentDef(TEXT("Chain - a tower shot jumps to 2 more targets within 500 (60% damage)"), EPDTalent::Chain);
	AddTalentDef(TEXT("Double Shot - towers fire twice, the second shot at 70% damage"), EPDTalent::DoubleShot);
	AddTalentDef(TEXT("Frost - enemies within tower range move 50% slower"), EPDTalent::Frost);
	AddTalentDef(TEXT("Mark - a bow hit marks for 4 s: towers deal +40% damage and go for marked targets first"), EPDTalent::Mark);
	AddTalentDef(TEXT("Conductor - towers within 800 of you fire 30% faster"), EPDTalent::Conductor);
	AddTalentDef(TEXT("Detonation - a burning enemy explodes on death (60 damage, radius 300) and ignites everything caught"), EPDTalent::Detonation, EPDTalent::Ignite);
	AddTalentDef(TEXT("Conduit - Chain and Ricochet jump to one extra target"), EPDTalent::Conduit, EPDTalent::Chain, EPDTalent::Ricochet);

	// ---- Mega talents ----
	// Unlocked by a trained stat instead of by another talent, and rolled
	// separately from the pool above (see InjectMegaOffer).
	AddMegaTalentDef(TEXT("YOU ARE ALREADY DEAD - the dodge is 7x longer and cuts down everything in its path (10 damage per Move Speed level)"),
		EPDTalent::AlreadyDead, EPDStat::MoveSpeed, 5);
	AddMegaTalentDef(TEXT("METEOR - hold Space for 0.5 s in mid-air to drop like a stone: on impact, 15 damage per Jump Height level to everything around you"),
		EPDTalent::Meteor, EPDStat::JumpHeight, 5);
}

void UPDTalentComponent::AddMegaTalentDef(const FString& Name, EPDTalent Id, EPDStat UnlockStat, int32 UnlockLevel)
{
	FPDTalentDef Def;
	Def.Name = Name;
	Def.Id = Id;
	Def.bIsMega = true;
	Def.RequiredStat = UnlockStat;
	Def.RequiredStatLevel = UnlockLevel;
	TalentDefs.Add(Def);
}

void UPDTalentComponent::AddTalentDef(const FString& Name, EPDTalent Id)
{
	FPDTalentDef Def;
	Def.Name = Name;
	Def.Id = Id;
	TalentDefs.Add(Def);
}

void UPDTalentComponent::AddTalentDef(const FString& Name, EPDTalent Id, EPDTalent Prereq)
{
	FPDTalentDef Def;
	Def.Name = Name;
	Def.Id = Id;
	Def.RequiredAny.Add(Prereq);
	TalentDefs.Add(Def);
}

void UPDTalentComponent::AddTalentDef(const FString& Name, EPDTalent Id, EPDTalent PrereqA, EPDTalent PrereqB)
{
	FPDTalentDef Def;
	Def.Name = Name;
	Def.Id = Id;
	Def.RequiredAny.Add(PrereqA);
	Def.RequiredAny.Add(PrereqB);
	TalentDefs.Add(Def);
}

APDCharacter* UPDTalentComponent::GetOwnerChar() const
{
	return Cast<APDCharacter>(GetOwner());
}

void UPDTalentComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// One implementation of "am I at the base", on the pawn, called by every panel
	// with its own radius - see APDCharacter::IsNearMainBase.
	const APDCharacter* OwnerChar = GetOwnerChar();
	bNearMainBase = OwnerChar && OwnerChar->IsNearMainBase(ProximityRadius);

	if (!bNearMainBase)
	{
		bPanelOpen = false; // walking away closes the panel; the offer itself is kept
	}
}

void UPDTalentComponent::TryOpenPanel()
{
	if (!CanOpenPanel())
	{
		return;
	}

	if (CurrentOffers.Num() == 0)
	{
		GenerateOffers();
	}
	bPanelOpen = true;
}

bool UPDTalentComponent::IsPanelVisible() const
{
	return bPanelOpen && bNearMainBase && PendingTalents > 0 && CurrentOffers.Num() > 0;
}

int32 UPDTalentComponent::GetCurrentPrice() const
{
	const int32 Idx = PurchasedTalents.Num();
	if (PriceTiers.IsValidIndex(Idx))
	{
		return PriceTiers[Idx];
	}
	if (PriceTiers.Num() == 0)
	{
		return 0;
	}
	const int32 ExtraSteps = Idx - PriceTiers.Num() + 1;
	return PriceTiers.Last() + ExtraSteps * PriceStepAfterTiers;
}

bool UPDTalentComponent::WasTakenBefore(EPDTalent A, EPDTalent B) const
{
	const int32 IndexA = PurchasedTalents.IndexOfByKey(A);
	const int32 IndexB = PurchasedTalents.IndexOfByKey(B);
	if (IndexA == INDEX_NONE || IndexB == INDEX_NONE)
	{
		return false;
	}
	return IndexA < IndexB;
}

bool UPDTalentComponent::IsEligible(const FPDTalentDef& Def) const
{
	if (PurchasedTalents.Contains(Def.Id))
	{
		return false; // already bought, never re-offered
	}
	if (Def.bIsMega)
	{
		return false; // never in the ordinary pool - InjectMegaOffer owns these
	}
	if (Def.RequiredAny.Num() == 0)
	{
		return true;
	}
	for (const EPDTalent& Req : Def.RequiredAny)
	{
		if (PurchasedTalents.Contains(Req))
		{
			return true;
		}
	}
	return false;
}

void UPDTalentComponent::GenerateOffers()
{
	CurrentOffers.Empty();

	TArray<int32> Pool;
	for (int32 i = 0; i < TalentDefs.Num(); i++)
	{
		if (IsEligible(TalentDefs[i]))
		{
			Pool.Add(i);
		}
	}

	const int32 NumOffers = FMath::Min(3, Pool.Num());
	for (int32 i = 0; i < NumOffers; i++)
	{
		const int32 PickedIdx = FMath::RandRange(0, Pool.Num() - 1);
		CurrentOffers.Add(Pool[PickedIdx]);
		Pool.RemoveAt(PickedIdx);
	}

	InjectMegaOffer();
}

bool UPDTalentComponent::IsMegaUnlocked(const FPDTalentDef& Def) const
{
	const APDCharacter* OwnerChar = GetOwnerChar();
	if (!OwnerChar || !OwnerChar->LevelComp)
	{
		return false;
	}
	return OwnerChar->LevelComp->GetStatLevelFor(Def.RequiredStat) >= Def.RequiredStatLevel;
}

void UPDTalentComponent::InjectMegaOffer()
{
	// Which mega talents could show up right now.
	TArray<int32> Candidates;
	for (int32 i = 0; i < TalentDefs.Num(); i++)
	{
		const FPDTalentDef& Def = TalentDefs[i];
		if (Def.bIsMega && !PurchasedTalents.Contains(Def.Id) && IsMegaUnlocked(Def))
		{
			Candidates.Add(i);
		}
	}

	if (Candidates.Num() == 0)
	{
		return;
	}

	// One mega per roll, whatever else has unlocked. Rolling each of them
	// independently would mean that a player with four unlocked megas almost never
	// sees an ordinary talent again.
	const int32 Picked = Candidates[FMath::RandRange(0, Candidates.Num() - 1)];
	const FPDTalentDef& PickedDef = TalentDefs[Picked];

	const bool bFirstSighting = !MegaTalentsShown.Contains(PickedDef.Id);
	const float Chance = bFirstSighting ? MegaFirstRollChance : MegaLaterRollChance;
	if (FMath::FRand() > Chance)
	{
		return;
	}

	MegaTalentsShown.Add(PickedDef.Id);

	// Takes a slot instead of adding a fourth: the panel is three rows on keys
	// 1-3, and a mega talent is meant to cost the player a choice, not come free
	// on top of the usual three.
	if (CurrentOffers.Num() > 0)
	{
		CurrentOffers[0] = Picked;
	}
	else
	{
		CurrentOffers.Add(Picked); // nothing ordinary left to offer - still show it
	}
}

bool UPDTalentComponent::IsOfferMega(int32 OptionIndex) const
{
	return CurrentOffers.IsValidIndex(OptionIndex) && TalentDefs[CurrentOffers[OptionIndex]].bIsMega;
}

FString UPDTalentComponent::GetOfferText(int32 OptionIndex) const
{
	if (!CurrentOffers.IsValidIndex(OptionIndex))
	{
		return FString();
	}
	return FString::Printf(TEXT("[%d] %s - %d gold"), OptionIndex + 1, *TalentDefs[CurrentOffers[OptionIndex]].Name, GetCurrentPrice());
}

void UPDTalentComponent::PurchaseTalent(int32 OptionIndex)
{
	if (!IsPanelVisible() || !CurrentOffers.IsValidIndex(OptionIndex))
	{
		return;
	}

	APDCharacter* OwnerChar = GetOwnerChar();
	if (!OwnerChar)
	{
		return;
	}

	if (!OwnerChar->SpendGold(GetCurrentPrice()))
	{
		return; // not enough gold - the HUD greys the option out, this is the hard stop
	}

	const FPDTalentDef& Def = TalentDefs[CurrentOffers[OptionIndex]];
	PurchasedTalents.Add(Def.Id);
	PendingTalents--;
	CurrentOffers.Empty();

	if (PendingTalents > 0)
	{
		GenerateOffers(); // stacked offers roll straight into the next pick
	}
	else
	{
		bPanelOpen = false;
	}
}

void UPDTalentComponent::RerollOffers()
{
	if (!IsPanelVisible())
	{
		return;
	}

	APDCharacter* OwnerChar = GetOwnerChar();
	if (!OwnerChar || !OwnerChar->SpendGold(RerollCost))
	{
		return;
	}

	GenerateOffers();
}

void UPDTalentComponent::DismissPanel()
{
	bPanelOpen = false; // the offer stays pending until it is actually bought
}

void UPDTalentComponent::NotifyWaveMilestone()
{
	PendingTalents++;
}
