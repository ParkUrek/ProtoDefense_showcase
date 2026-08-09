// PDGameMode.h - match director.
// Owns: the game clock, time-based difficulty (Risk of Rain style), wave
// scheduling and spawning, the shared build grid, main base registration,
// player respawns and the game-over state. HUD reads its public state directly.
#pragma once

#include "ProtoDefense.h"
#include "GameFramework/GameMode.h"
#include "PDDamageTypes.h"
#include "PDGameMode.generated.h"

// One floating damage number. Spawned by APDEnemyCharacter::TakeDamage, aged in
// APDGameMode::Tick, drawn by APDHUD.
USTRUCT()
struct FPDDamagePopup
{
	GENERATED_BODY()

	FVector WorldLocation;
	float Amount;
	EPDDamagePopupKind Kind;
	float Age;

	FPDDamagePopup()
		: WorldLocation(FVector::ZeroVector), Amount(0.f), Kind(EPDDamagePopupKind::Normal), Age(0.f) {}
};

// One queued spawn event: Count enemies of EnemyClass appearing at spawn point
// SpawnPointIndex. The whole wave is planned up front so the preparation screen
// can show exactly what is coming and from where.
USTRUCT()
struct FPDQueuedSpawn
{
	GENERATED_BODY()

	UPROPERTY()
	TSubclassOf<class APDEnemyCharacter> EnemyClass;

	int32 SpawnPointIndex;
	int32 Count;

	FPDQueuedSpawn() : SpawnPointIndex(0), Count(1) {}
};

// Aggregated "N x Grunt" line for the preparation HUD.
struct FPDWavePlanLine
{
	FString EnemyName;
	int32 Count;

	FPDWavePlanLine() : Count(0) {}
};

// One entry of the wave roster: a variant, and the first wave it may appear on.
// The unlock wave is stored EXPLICITLY rather than implied by list position -
// with a positional rule, holding one type back (the splitter waits for its boss
// wave) silently reshuffled every type after it.
struct FPDEnemyRosterEntry
{
	TSubclassOf<class APDEnemyCharacter> EnemyClass;
	int32 UnlockWave;

	FPDEnemyRosterEntry() : UnlockWave(1) {}
	FPDEnemyRosterEntry(TSubclassOf<class APDEnemyCharacter> InClass, int32 InUnlockWave)
		: EnemyClass(InClass), UnlockWave(InUnlockWave) {}
};

// A hand-authored exception for one wave. The wave curve is a formula, and a
// formula cannot say "and on wave 20, everything at once" - but scattering
// `if (Wave == 20)` through the planner is exactly how a game mode turns into
// something nobody dares touch. One entry rewrites one wave, so the next set
// piece is a line of data rather than another branch in the planning code.
USTRUCT()
struct FPDWaveScript
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	int32 Wave = 0;

	// Multiplies whatever the normal curve produced. 1 leaves the wave alone.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	float EnemyCountMultiplier = 1.f;

	// Attack from every spawn point at once instead of the rotation's subset.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	bool bUseAllSpawnPoints = false;

	// Rifts to have standing when this wave starts. 0 leaves the ordinary rift
	// cadence alone; anything higher overrides the active-rift cap for this wave.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	int32 ForcedRiftCount = 0;

	// Banner when the wave begins. Empty means the wave announces nothing special.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	FString Announcement;

	FPDWaveScript() {}
	FPDWaveScript(int32 InWave, float InCountMultiplier, bool bInUseAllSpawnPoints,
		int32 InForcedRiftCount, const FString& InAnnouncement)
		: Wave(InWave), EnemyCountMultiplier(InCountMultiplier)
		, bUseAllSpawnPoints(bInUseAllSpawnPoints), ForcedRiftCount(InForcedRiftCount)
		, Announcement(InAnnouncement) {}
};

// Which screen owns the player's attention. One authority for "what is on screen
// and what input means right now", so a new screen (settings, victory, shop) is a
// new enum value plus one case in two switches - not another loose bool.
UENUM()
enum class EPDScreenState : uint8
{
	MainMenu,
	Playing,
	Paused,
	GameOver,
	Journal
};

// Where the journal was opened from, which is also whether it is open at all.
// ONE field rather than a bool plus a "did we pause for it" flag: those two can
// disagree, and closing the journal would then either strand the player in a
// frozen world or resume a match they meant to keep paused. Same reasoning as
// EPDCampState - make the invalid combination unrepresentable.
UENUM()
enum class EPDJournalOrigin : uint8
{
	Closed,
	FromMenu,   // no match running; closing changes nothing
	FromPause,  // already paused; closing leaves it paused
	FromPlay    // the journal paused the match, so closing must resume it
};

// Transient banner (camp cleared, rift closed, ...), drawn centre-screen.
USTRUCT()
struct FPDScreenMessage
{
	GENERATED_BODY()

	FString Text;
	FLinearColor Color;
	float Age;

	FPDScreenMessage() : Color(FLinearColor::White), Age(0.f) {}
};

UCLASS()
class APDGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	APDGameMode();

	// ---- Wave tuning ----
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	float FirstWaveDelay;        // grace period after the player spawns (spec: 60s)

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	float WaveInterval;          // seconds between waves

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	int32 BaseEnemiesPerWave;

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	int32 ExtraEnemiesPerWave;   // added per wave number

	// NOTE: SpawnGap is gone. The stagger is no longer a fixed number - it is derived
	// from the wave's own size so the wave fills its window (see MaxSpawnGap and
	// WaveSpawnSpreadFraction). A leftover override may still be sitting in
	// BP_PDGameMode; it does nothing and is worth clearing.

	// The whole look of the match, and the shape of the arena that goes with it.
	// Spawned on BeginPlay; clear it to leave the level's own lighting alone.
	UPROPERTY(EditDefaultsOnly, Category = "Atmosphere")
	TSubclassOf<class APDAtmosphere> AtmosphereClass;

	// The head count keeps growing linearly, which outruns the player in the back
	// half of a run. From this wave on the count is trimmed by the multiplier.
	// Scripted set-piece waves. Looked up by wave number; a wave with no entry runs
	// entirely on the ordinary curve, so this array can be emptied without breaking
	// anything.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	TArray<FPDWaveScript> WaveScripts;

	// A wave has to finish deploying inside its own window, however big the wave is.
	// The gap between spawns is the only thing that can give: with a fixed gap the
	// planner queues far more than it can ever release, and the next wave resets the
	// queue and throws the rest away. Measured before this existed: wave 20 queued
	// 105 spawn events, had 10.2 s to release them at 0.49 s apart, and delivered 21.
	// Waves 19 and up were already losing enemies this way; a scripted 5x wave only
	// made it impossible to miss.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	bool bFitWaveToSpawnWindow;

	// Floor on the compressed gap, so an absurdly large wave degrades into a long
	// spawn rather than into one enormous frame.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	float MinSpawnGap;

	// Ceiling on the gap. A wave is now SPREAD across its window rather than dumped
	// at a fixed stagger and then followed by silence - but a four-enemy wave spread
	// over twenty seconds would read as an empty field, so the pause between spawns
	// never grows past this.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	float MaxSpawnGap;

	// How much of the spawn window the wave is spread over. The remainder is a short
	// lull before the next preparation begins - without it the last enemy of one wave
	// arrives as the next wave is already being announced, and the round has no shape.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	float WaveSpawnSpreadFraction;

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	int32 LateWaveEasingStart;

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	float LateWaveCountMultiplier;

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	float SpawnRadius;           // fallback ring radius when no PDSpawnPoints exist

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	float DifficultyPerMinute;   // difficulty coefficient growth

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	TSubclassOf<class APDEnemyCharacter> EnemyClass; // base melee - always available from wave 1

	// Variant roster: each is unlocked starting at its own wave and stays combined
	// with everything unlocked before it (wave 1 = base only, wave 2 = +swarm,
	// wave 3 = +armored, ...). To add a new variant: subclass APDEnemyCharacter,
	// add a field here, and push it into EnemyRoster in the constructor - same
	// data-driven pattern as UPDBuildManagerComponent::BuildOptions.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	TSubclassOf<class APDEnemyCharacter> SwarmEnemyClass; // wave 2+

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	TSubclassOf<class APDEnemyCharacter> ArmoredEnemyClass; // wave 3+

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	TSubclassOf<class APDEnemyCharacter> FlyingEnemyClass; // wave 4+

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	TSubclassOf<class APDEnemyCharacter> RangedEnemyClass; // wave 5+

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	TSubclassOf<class APDEnemyCharacter> SplitterEnemyClass; // wave 6+

	// ---- Boss waves ----
	// A boss wave replaces its wave completely: the boss arrives alone, nothing
	// else is queued alongside it. The boss class is only ever spawned by this
	// path, so it cannot leak into an ordinary wave.
	UPROPERTY(EditDefaultsOnly, Category = "Waves|Boss")
	TSubclassOf<class APDEnemyCharacter> BossEnemyClass;

	UPROPERTY(EditDefaultsOnly, Category = "Waves|Boss")
	int32 BossWave; // 0 disables boss waves entirely

	// Defined in the .cpp: testing a TSubclassOf needs the complete enemy type,
	// which this header deliberately only forward-declares.
	bool IsBossWave(int32 Wave) const;

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	int32 SwarmMinPackSize; // swarm enemies spawn together in a burst, not one at a time

	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	int32 SwarmMaxPackSize;

	// A talent offer becomes available every Nth wave (3, 6, 9, ...).
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	int32 TalentWaveInterval;

	// Preparation phase: every wave is planned first and held back this long, so
	// the player can read the incoming composition, build, and pick talents.
	// Skippable with the same key as the early-wave key.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	float PreparationDuration;

	// Used when the level contains no APDSpawnPoint actors: one point is created
	// per offset, measured from the defended centre and dropped onto the ground.
	// Add entries here (or drop more APDSpawnPoints into the level) to grow the
	// rotation - the A/B/AB/C/... pattern adapts to however many exist.
	UPROPERTY(EditDefaultsOnly, Category = "Waves")
	TArray<FVector> AutoSpawnPointOffsets;

	// ---- Front end ----
	// The menu is a MODE OF THE SAME MAP, not a separate level: the map is
	// reloaded with a "?Play=1" option to start, and without it to go back to the
	// menu. That makes restart a full world teardown, so every actor, timer and
	// registry dies with the old world and nothing has to be reset by hand.
	// Escape hatch for iterating in the editor: with this off, loading the map by
	// any route (Play button, File > Open Level, the `open <map>` console command)
	// drops straight into a match instead of the menu.
	UPROPERTY(EditDefaultsOnly, Category = "Frontend")
	bool bStartInMenu;

	// Derived, never stored: there is exactly one source of truth for each input
	// (the menu flag, the pause flag, the game-over flag) and the screen follows.
	EPDScreenState GetScreenState() const;

	bool IsInMenu() const { return GetScreenState() == EPDScreenState::MainMenu; }
	bool IsPaused() const { return GetScreenState() == EPDScreenState::Paused; }

	void StartMatchFromMenu();
	void RestartMatch();
	void ReturnToMenu();
	void QuitToDesktop();
	void SetPaused(bool bNewPaused);
	void TogglePause();

	// Opening from play pauses the match: reading reference text while the base is
	// being chewed on is strictly worse, and it also means a run can never end while
	// the journal is up, so the two screens can never fight over the display.
	void OpenJournal();
	void CloseJournal();


	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;

	// ---- Match state (public: read by the HUD) ----
	float GameClock;
	float Difficulty;
	int32 WaveNumber;
	float NextWaveTime;
	int32 EnemiesKilled;
	float PreparationRemaining; // > 0 while the wave is planned but held back
	bool bGameOver;
	FString GameOverReason;
	TWeakObjectPtr<class APDMainBase> MainBase;

	float GetTimeToNextWave() const { return FMath::Max(0.f, NextWaveTime - GameClock); }

	// ---- Build grid (world-level authority so future multiplayer stays sane) ----
	// Two levels: ground, and the "upper" level that sits on top of walls, so a
	// tower can share a cell with the wall it stands on but not with another tower.
	bool AreCellsFree(const TArray<FIntPoint>& InCells, bool bUpperLevel = false) const;
	void ClaimCells(const TArray<FIntPoint>& InCells, bool bUpperLevel = false);
	void ReleaseCells(const TArray<FIntPoint>& InCells, bool bUpperLevel = false);

	// ---- Events from other systems ----
	void RegisterMainBase(class APDMainBase* InBase);
	void NotifyMainBaseDestroyed(class APDMainBase* InBase);
	bool TryRespawnPlayer(class APDCharacter* Player); // true if respawned at base

	// Ring search around the base for a spot the player's capsule actually fits in,
	// so a base ringed by walls cannot spawn them inside one.
	bool FindSafeRespawnLocation(const class APDCharacter* Player, FVector& OutLocation) const;
	void TriggerGameOver(const FString& Reason);

	// Skipping the countdown is only allowed once the current wave is fully
	// cleared - nothing left to spawn and no survivors on the field.
	bool CanStartNextWaveEarly() const;
	bool TryStartNextWaveEarly(); // true if the next wave was pulled forward

	// The skip key routes here: during preparation it ends the countdown, otherwise
	// it pulls the next wave forward.
	bool TrySkipAhead();

	// Used by the HUD to explain why skipping is currently blocked.
	int32 CountLivingEnemies() const;
	int32 GetPendingSpawnCount() const;

	// ---- Preparation screen data (read by the HUD) ----
	bool IsPreparing() const { return PreparationRemaining > 0.f; }
	TArray<FPDWavePlanLine> GetWavePlanLines() const;
	const TArray<FString>& GetWaveSpawnPointNames() const { return WaveSpawnPointNames; }
	TArray<FVector> GetWaveSpawnPointLocations() const; // parallel to the names above

	// ---- Floating damage numbers (read by the HUD) ----
	UPROPERTY(EditDefaultsOnly, Category = "UI")
	float DamagePopupLifetime;

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	float DamagePopupRiseSpeed; // world units per second

	UPROPERTY(EditDefaultsOnly, Category = "UI")
	int32 MaxDamagePopups; // hard cap so a swarm wipe cannot flood the screen

	TArray<FPDDamagePopup> DamagePopups;

	void AddDamagePopup(const FVector& WorldLocation, float Amount, EPDDamagePopupKind Kind);

	// ---- Screen banners (read by the HUD) ----
	UPROPERTY(EditDefaultsOnly, Category = "UI")
	float ScreenMessageLifetime;

	TArray<FPDScreenMessage> ScreenMessages;
	void AddScreenMessage(const FString& Text, const FLinearColor& Color);

	// ---- Active actor registries ----
	// Registration happens in the BASE classes (APDEnemyCharacter / APDBuildingBase),
	// so a new enemy variant or building type joins the registry for free - nothing
	// here ever needs to learn about concrete subclasses.
	//
	// Measured note: with the current entity counts the TActorIterator scans these
	// replace cost ~0.01 ms/frame, so this is about keeping the cost flat as the
	// game grows, not about a win you can feel today.
	const TArray<TWeakObjectPtr<class APDEnemyCharacter>>& GetActiveEnemies() const { return ActiveEnemies; }
	const TArray<TWeakObjectPtr<class APDBuildingBase>>& GetActiveBuildings() const { return ActiveBuildings; }

	void RegisterEnemy(class APDEnemyCharacter* Enemy);
	void UnregisterEnemy(class APDEnemyCharacter* Enemy);
	void RegisterBuilding(class APDBuildingBase* Building);
	void UnregisterBuilding(class APDBuildingBase* Building);

	// Counts kept incrementally so the debug HUD costs nothing to read.
	int32 GetActiveEnemyCount() const { return ActiveEnemies.Num(); }
	int32 GetActiveBuildingCount() const { return ActiveBuildings.Num(); }
	int32 GetActiveProjectileCount() const { return ActiveProjectiles; }
	void NotifyProjectileSpawned() { ActiveProjectiles++; }
	void NotifyProjectileDestroyed() { ActiveProjectiles = FMath::Max(0, ActiveProjectiles - 1); }

	// ---- Objective markers ----
	// Any actor with a UPDWorldMarkerComponent registers here on BeginPlay, so the
	// HUD draws camps, rifts and future events through one code path.
	TArray<TWeakObjectPtr<class UPDWorldMarkerComponent>> WorldMarkers;
	void RegisterWorldMarker(class UPDWorldMarkerComponent* InMarker);
	void UnregisterWorldMarker(class UPDWorldMarkerComponent* InMarker);

	// ---- Camps ----
	UPROPERTY(EditDefaultsOnly, Category = "Camps")
	TSubclassOf<class APDEnemyCamp> CampClass;

	UPROPERTY(EditDefaultsOnly, Category = "Camps")
	int32 MaxActiveCamps;

	UPROPERTY(EditDefaultsOnly, Category = "Camps")
	int32 CampRespawnWaveDelay; // waves to wait after one is cleared

	UPROPERTY(EditDefaultsOnly, Category = "Camps")
	float CampMinDistance;

	UPROPERTY(EditDefaultsOnly, Category = "Camps")
	float CampMaxDistance;

	void NotifyCampCleared(class APDEnemyCamp* Camp);

	// ---- Rifts ----
	UPROPERTY(EditDefaultsOnly, Category = "Rifts")
	TSubclassOf<class APDRift> RiftClass;

	UPROPERTY(EditDefaultsOnly, Category = "Rifts")
	int32 FirstRiftWave;

	UPROPERTY(EditDefaultsOnly, Category = "Rifts")
	int32 RiftLateGameWave; // cadence and cap change from this wave on

	UPROPERTY(EditDefaultsOnly, Category = "Rifts")
	int32 RiftWaveIntervalEarly;

	UPROPERTY(EditDefaultsOnly, Category = "Rifts")
	int32 RiftWaveIntervalLate;

	UPROPERTY(EditDefaultsOnly, Category = "Rifts")
	int32 MaxActiveRiftsEarly;

	UPROPERTY(EditDefaultsOnly, Category = "Rifts")
	int32 MaxActiveRiftsLate;

	UPROPERTY(EditDefaultsOnly, Category = "Rifts")
	float RiftMinDistance;

	UPROPERTY(EditDefaultsOnly, Category = "Rifts")
	float RiftMaxDistance;

	// An overdue rift reinforces the next wave by this much.
	UPROPERTY(EditDefaultsOnly, Category = "Rifts")
	float OverdueRiftWaveMultiplier;

	// True while any rift has outlived its grace period - the HUD warns about it
	// and PlanWave() sizes the next wave up.
	bool IsAnyRiftOverdue() const;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	float SpawnCooldown;
	TSet<int64> OccupiedCells;
	TSet<int64> OccupiedUpperCells; // things built on top of walls

	// The planned wave, consumed one entry at a time once preparation ends.
	UPROPERTY()
	TArray<FPDQueuedSpawn> SpawnQueue;

	// Spawn points used by the current wave, resolved at planning time.
	UPROPERTY()
	TArray<class APDSpawnPoint*> SpawnPoints;
	TArray<int32> WaveSpawnPointIndices;
	TArray<FString> WaveSpawnPointNames;

	// Built once in the constructor from the fields above. Adding a variant is one
	// line there; nothing else in the wave code learns about concrete types.
	TArray<FPDEnemyRosterEntry> EnemyRoster;

	static int64 CellKey(const FIntPoint& Cell)
	{
		return (((int64)Cell.X) << 32) | (int64)(uint32)Cell.Y;
	}

	void BeginWave();                 // plans the wave and opens the preparation window
	void PlanWave();                  // fills SpawnQueue + the spawn-point selection
	void SpawnNextQueuedEntry();      // pops one queued entry
	FVector PickSpawnLocationAt(int32 SpawnPointIndex) const;
	FVector GetDefenseCenter() const;
	TSubclassOf<class APDEnemyCharacter> PickEnemyClassForWave(int32 Wave) const;

	void EnsureSpawnPoints();                         // gathers or creates the points
	void SelectSpawnPointsForWave(int32 Wave);        // A, B, AB, C, AC, BC, ABC, ...
	static FString SpawnPointLabel(int32 Index);      // 0 -> "A", 1 -> "B", ...

	// ---- Camps / rifts ----
	int32 NextCampWave;  // earliest wave a replacement camp may appear on
	int32 NextRiftWave;
	bool bOpeningCampSpawned;
	bool bMenuMode;

	TArray<TWeakObjectPtr<class APDEnemyCharacter>> ActiveEnemies;
	TArray<TWeakObjectPtr<class APDBuildingBase>> ActiveBuildings;
	int32 ActiveProjectiles = 0;
	bool bPaused;

	// Screens are driven by polling rather than input bindings: polling reads raw
	// key state, so it cannot be swallowed by the pawn's Enhanced Input context,
	// and it keeps working while the engine is paused.
	void PollScreenInput();

	// Edge detection is done here rather than with WasInputKeyJustPressed: while
	// the engine is paused that helper keeps reporting the same press for several
	// ticks, so Escape opened the pause screen and instantly closed it again.
	// Comparing against last frame's key state cannot misbehave that way.
	TSet<FKey> KeysDownLastFrame;
	TSet<FKey> KeysPressedThisFrame;
	float ScreenInputLockout; // brief deafness right after a screen change
	EPDJournalOrigin JournalOrigin;

	// Derived from the queue PlanWave just built, never stored by hand, so it is
	// right for a scripted wave, a rift-penalised wave and an ordinary one alike.
	float CurrentSpawnGap;

	// Null when the wave runs on the ordinary curve, which is almost all of them.
	const FPDWaveScript* FindWaveScript(int32 Wave) const;

	// Opens rifts until DesiredActive are standing, ignoring the usual cap and
	// cadence. Only a scripted wave calls this.
	void ForceRiftsOpen(int32 DesiredActive);

	void UpdateScreenKeyStates(class APlayerController* PC);
	bool WasScreenKeyPressed(const FKey& Key) const { return KeysPressedThisFrame.Contains(Key); }
	void ReloadLevel(const FString& Options);

	int32 CountActiveCamps() const;
	int32 CountActiveRifts() const;
	void UpdateCampsAndRifts(); // called on each wave start
	void TrySpawnCamp();

	// Picks a camp type nobody is currently running, so two live camps are never
	// the same kind.
	int32 PickUnusedCampPreset(int32 NumPresets) const;
	void TrySpawnRift();

	// Ring search for a free, grounded spot at [MinDist, MaxDist] from the base.
	bool FindEventLocation(float MinDist, float MaxDist, FVector& OutLocation) const;
};
