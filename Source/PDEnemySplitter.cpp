#include "PDEnemySplitter.h"
#include "Engine/World.h"

APDEnemySplitter::APDEnemySplitter()
{
	bIsFragment = false;
	MinFragments = 2;
	MaxFragments = 3;
	BaseGold *= 0.6f; // -40%: one kill pays out again through every fragment
	EnemyDisplayName = TEXT("Splitter");
	BodyColor = FLinearColor(0.95f, 0.45f, 0.05f); // splits apart: orange

	FragmentHealthMult = 0.35f;
	FragmentDamageMult = 0.6f;
	FragmentRewardMult = 0.3f;
	FragmentScale = 0.6f;
	FragmentSpread = 80.f;
}

TSubclassOf<APDEnemySplitter> APDEnemySplitter::GetFragmentClass() const
{
	return GetClass(); // more of the same, one size down
}

void APDEnemySplitter::ConfigureFragment(APDEnemySplitter* Fragment) const
{
	Fragment->BaseHealth = BaseHealth * FragmentHealthMult;
	Fragment->BaseDamage = BaseDamage * FragmentDamageMult;
	Fragment->BaseXP = BaseXP * FragmentRewardMult;
	Fragment->BaseGold = BaseGold * FragmentRewardMult;
	Fragment->SetActorScale3D(FVector(FragmentScale));
}

void APDEnemySplitter::OnDeath()
{
	if (bIsFragment)
	{
		return; // fragments are final - no further splitting
	}

	const TSubclassOf<APDEnemySplitter> FragmentClass = GetFragmentClass();
	if (!FragmentClass)
	{
		return;
	}

	const int32 NumFragments = FMath::RandRange(MinFragments, MaxFragments);
	const float Difficulty = CachedDifficulty;

	for (int32 i = 0; i < NumFragments; i++)
	{
		const FVector Offset(FMath::FRandRange(-FragmentSpread, FragmentSpread),
			FMath::FRandRange(-FragmentSpread, FragmentSpread), 0.f);

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

		APDEnemySplitter* Fragment = GetWorld()->SpawnActor<APDEnemySplitter>(FragmentClass, GetActorLocation() + Offset, GetActorRotation(), Params);
		if (Fragment)
		{
			// Set BEFORE InitStats: that call is what reads the Base* values and
			// builds the actual health pool from them.
			Fragment->bIsFragment = true;
			ConfigureFragment(Fragment);
			Fragment->InitStats(Difficulty, false);
			Fragment->SpawnDefaultController();
		}
	}
}
