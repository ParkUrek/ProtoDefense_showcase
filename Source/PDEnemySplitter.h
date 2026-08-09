// PDEnemySplitter.h - breaks into smaller copies of itself when killed.
// The copies (bIsFragment = true) are weaker and do not split again.
//
// The split itself is deliberately generic: what class the pieces are, how many
// there are and how strong they come out are all hooks/tunables rather than
// constants, because APDEnemyBoss reuses this exact machinery with completely
// different numbers.
#pragma once

#include "PDEnemyCharacter.h"
#include "PDEnemySplitter.generated.h"

UCLASS()
class APDEnemySplitter : public APDEnemyCharacter
{
	GENERATED_BODY()

public:
	APDEnemySplitter();

	// True for the small copies spawned on death, so they don't split again.
	UPROPERTY(BlueprintReadOnly, Category = "Enemy|Splitter")
	bool bIsFragment;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Splitter")
	int32 MinFragments;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Splitter")
	int32 MaxFragments;

	// ---- Fragment stats, as a fraction of the parent's ----
	// These used to be literals inside OnDeath(), which meant "make the pieces a
	// bit tougher" was a code change.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Splitter")
	float FragmentHealthMult;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Splitter")
	float FragmentDamageMult;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Splitter")
	float FragmentRewardMult; // XP and gold together

	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Splitter")
	float FragmentScale;

	// How far from the corpse the pieces are scattered.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy|Splitter")
	float FragmentSpread;

protected:
	virtual void OnDeath() override;

	// ---- Split hooks: override in subclasses, never touch OnDeath() ----

	// What the pieces are. Default: more of whatever died.
	virtual TSubclassOf<APDEnemySplitter> GetFragmentClass() const;

	// Applies the stats above to one freshly spawned piece. Called before
	// InitStats(), which is what turns these Base* values into real pools.
	virtual void ConfigureFragment(APDEnemySplitter* Fragment) const;
};
