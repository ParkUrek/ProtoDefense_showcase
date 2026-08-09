#include "PDGameMode.h"
#include "PDCharacter.h"
#include "PDTalentComponent.h"
#include "PDHUD.h"
#include "PDEnemyCharacter.h"
#include "PDEnemySwarm.h"
#include "PDEnemyArmored.h"
#include "PDEnemyFlyer.h"
#include "PDEnemyRanged.h"
#include "PDEnemySplitter.h"
#include "PDEnemyBoss.h"
#include "PDSpawnPoint.h"
#include "PDMainBase.h"
#include "PDHealthComponent.h"
#include "PDBuildingBase.h"
#include "PDEnemyCamp.h"
#include "PDRift.h"
#include "PDWorldMarkerComponent.h"
#include "PDAtmosphere.h"
#include "PDProjectile.h"
#include "Components/CapsuleComponent.h"
#include "Kismet/KismetSystemLibrary.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "CollisionQueryParams.h"

APDGameMode::APDGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	// Keeps ticking while the engine is paused, which is the only way the pause
	// screen can poll for the key that resumes.
	PrimaryActorTick.bTickEvenWhenPaused = true;

	DefaultPawnClass = APDCharacter::StaticClass();
	HUDClass = APDHUD::StaticClass();
	EnemyClass = APDEnemyCharacter::StaticClass();
	SwarmEnemyClass = APDEnemySwarm::StaticClass();
	ArmoredEnemyClass = APDEnemyArmored::StaticClass();
	FlyingEnemyClass = APDEnemyFlyer::StaticClass();
	RangedEnemyClass = APDEnemyRanged::StaticClass();
	SplitterEnemyClass = APDEnemySplitter::StaticClass();
	BossEnemyClass = APDEnemyBoss::StaticClass();
	BossWave = 12;
	SwarmMinPackSize = 5;
	SwarmMaxPackSize = 8;
	TalentWaveInterval = 3;

	DamagePopupLifetime = 0.9f;
	DamagePopupRiseSpeed = 130.f;
	MaxDamagePopups = 60;
	ScreenMessageLifetime = 5.f;

	CampClass = APDEnemyCamp::StaticClass();
	MaxActiveCamps = 2;
	CampRespawnWaveDelay = 2;
	CampMinDistance = 4500.f; // +50%: camps were landing too close to the base
	CampMaxDistance = 5800.f; // inside the wall ring, never behind or on it
	NextCampWave = 0;
	bOpeningCampSpawned = false;

	RiftClass = APDRift::StaticClass();
	FirstRiftWave = 3;
	RiftLateGameWave = 10;
	RiftWaveIntervalEarly = 3;
	RiftWaveIntervalLate = 2;
	MaxActiveRiftsEarly = 4;
	MaxActiveRiftsLate = 3;
	RiftMinDistance = 3750.f; // +50%
	RiftMaxDistance = 5400.f; // inside the wall ring
	OverdueRiftWaveMultiplier = 1.5f;
	NextRiftWave = 3;
	bStartInMenu = true;
	bMenuMode = false;
	bPaused = false;
	ScreenInputLockout = 0.f;
	JournalOrigin = EPDJournalOrigin::Closed;

	// Unlock order: one new variant per wave, always combined with everything
	// unlocked so far. Wave 1 = base only, wave 2 = +swarm, 3 = +armored,
	// 4 = +flyer, 5 = +ranged.
	// The splitter is the exception: it is held back until AFTER the boss wave,
	// because the boss IS the splitter, scaled up - meeting the small version
	// first would give the reveal away.
	EnemyRoster.Add(FPDEnemyRosterEntry(EnemyClass, 1));
	EnemyRoster.Add(FPDEnemyRosterEntry(SwarmEnemyClass, 2));
	EnemyRoster.Add(FPDEnemyRosterEntry(ArmoredEnemyClass, 3));
	EnemyRoster.Add(FPDEnemyRosterEntry(FlyingEnemyClass, 4));
	EnemyRoster.Add(FPDEnemyRosterEntry(RangedEnemyClass, 5));
	EnemyRoster.Add(FPDEnemyRosterEntry(SplitterEnemyClass, BossWave + 1));

	FirstWaveDelay = 60.f;
	WaveInterval = 25.f;
	BaseEnemiesPerWave = 4;
	ExtraEnemiesPerWave = 2;
	bFitWaveToSpawnWindow = true;
	MinSpawnGap = 0.03f;
	MaxSpawnGap = 1.4f;
	WaveSpawnSpreadFraction = 0.85f;
	CurrentSpawnGap = MaxSpawnGap;
	AtmosphereClass = APDAtmosphere::StaticClass();
	// Set pieces. Waves 18 and 19 tear the field open; wave 20 is the finale -
	// every direction at once and five times the head count.
	WaveScripts.Add(FPDWaveScript(18, 1.f, false, 5, FString()));
	WaveScripts.Add(FPDWaveScript(19, 1.f, false, 5, FString()));
	WaveScripts.Add(FPDWaveScript(20, 5.f, true, 0, TEXT("FINAL ASSAULT - they come from every direction!")));

	LateWaveEasingStart = 7;         // "after wave 6"
	LateWaveCountMultiplier = 0.9f;  // -10% head count from there on
	SpawnRadius = 4200.f; // x1.5 with the field
	DifficultyPerMinute = 0.35f;

	GameClock = 0.f;
	Difficulty = 1.f;
	WaveNumber = 0;
	NextWaveTime = 0.f;
	EnemiesKilled = 0;
	bGameOver = false;
	PreparationRemaining = 0.f;
	SpawnCooldown = 0.f;

	// Back to 10. At 20 the preparation was two thirds of the whole round, so the
	// wave arrived in one lump and the rest of the round was silence. The build time
	// lost here is given back by the wave itself now arriving spread out, which
	// leaves room to keep building while it comes in.
	PreparationDuration = 10.f;
	// Two points on opposite sides of the defended centre. Add more entries (or
	// place APDSpawnPoint actors in the level) to extend the A/B/AB/C/... rotation.
	// Scaled with the field (floor half-size is 6000) so the waves still arrive
	// from near its edges rather than from the middle of the arena.
	AutoSpawnPointOffsets.Add(FVector(4500.f, 0.f, 0.f));
	AutoSpawnPointOffsets.Add(FVector(-4500.f, 0.f, 0.f));
	// Two more, so "attack from every direction" on a scripted wave means four
	// directions rather than two opposite sides. This also lengthens the ordinary
	// A / B / AB rotation into a four-point one - delete these two lines to go back.
	AutoSpawnPointOffsets.Add(FVector(0.f, 4500.f, 0.f));
	AutoSpawnPointOffsets.Add(FVector(0.f, -4500.f, 0.f));
}

void APDGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	// No "?Play=1" on the URL means we were launched (or returned) into the menu.
	// Note this catches EVERY plain map load - the editor Play button, File > Open
	// Level and the `open <map>` console command all pass no options - which is why
	// bStartInMenu exists as an opt-out.
	bMenuMode = bStartInMenu && !UGameplayStatics::HasOption(Options, TEXT("Play"));
}

// NOTE: the pawn is ALWAYS spawned, including in the menu. Suppressing it left
// the controller without a view target, which broke camera control in the editor
// viewport. The menu is simply an overlay drawn over a frozen match instead.

void APDGameMode::ReloadLevel(const FString& Options)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Always leave the pause behind: travelling while paused would hand the fresh
	// level a frozen world.
	SetPaused(false);

	// Strip the PIE prefix so this works both in-editor and standalone.
	FString MapName = World->GetMapName();
	MapName.RemoveFromStart(World->StreamingLevelsPrefix);

	UGameplayStatics::OpenLevel(this, FName(*MapName), true, Options);
}

void APDGameMode::StartMatchFromMenu()
{
	// No level reload here on purpose. The world is already the match world and the
	// pawn is already possessed, so starting is just releasing the freeze - instant,
	// and it cannot fail the way a travel can.
	bMenuMode = false;
}

void APDGameMode::RestartMatch()
{
	// Full level reload: the entire world is torn down and rebuilt, so wave state,
	// buildings, camps, rifts, markers, popups and timers all go with it.
	ReloadLevel(TEXT("Play=1"));
}

void APDGameMode::ReturnToMenu()
{
	ReloadLevel(FString());
}

void APDGameMode::QuitToDesktop()
{
	SetPaused(false);
	UKismetSystemLibrary::QuitGame(GetWorld(), UGameplayStatics::GetPlayerController(GetWorld(), 0), EQuitPreference::Quit, false);
}

EPDScreenState APDGameMode::GetScreenState() const
{
	// The journal outranks everything it can be opened over. It cannot be opened
	// over game over, and it pauses the match when opened during play, so a run
	// cannot end underneath it either - there is no case where this hides a result.
	if (JournalOrigin != EPDJournalOrigin::Closed) { return EPDScreenState::Journal; }
	if (bMenuMode)   { return EPDScreenState::MainMenu; }
	if (bGameOver)   { return EPDScreenState::GameOver; }
	if (bPaused)     { return EPDScreenState::Paused; }
	return EPDScreenState::Playing;
}

void APDGameMode::OpenJournal()
{
	if (JournalOrigin != EPDJournalOrigin::Closed)
	{
		return;
	}

	// Recorded BEFORE anything is changed, so the origin describes where the player
	// actually came from rather than the state we are about to put them in.
	if (bMenuMode)
	{
		JournalOrigin = EPDJournalOrigin::FromMenu;
	}
	else if (bPaused)
	{
		JournalOrigin = EPDJournalOrigin::FromPause;
	}
	else
	{
		JournalOrigin = EPDJournalOrigin::FromPlay;
		SetPaused(true); // also sets the input lockout
		return;
	}

	ScreenInputLockout = 0.15f; // the other two paths change no pause state
}

void APDGameMode::CloseJournal()
{
	const EPDJournalOrigin Origin = JournalOrigin;
	JournalOrigin = EPDJournalOrigin::Closed;

	if (Origin == EPDJournalOrigin::FromPlay)
	{
		SetPaused(false); // we paused for the journal, so we owe the resume
		return;
	}

	ScreenInputLockout = 0.15f;
}

void APDGameMode::SetPaused(bool bNewPaused)
{
	if (bPaused == bNewPaused)
	{
		return;
	}
	bPaused = bNewPaused;
	ScreenInputLockout = 0.15f; // do not let the same press act twice

	// A real engine pause, so enemies, projectiles and timers actually stop. The
	// game mode ticks even when paused (bTickEvenWhenPaused) purely so it can keep
	// polling for the key that unpauses.
	UGameplayStatics::SetGamePaused(GetWorld(), bPaused);
}

void APDGameMode::TogglePause()
{
	SetPaused(!bPaused);
}

void APDGameMode::UpdateScreenKeyStates(APlayerController* PC)
{
	// Every screen key is refreshed every frame, not just the ones the current
	// screen cares about. Otherwise a key held down before a screen opened would
	// register as a fresh press the moment that screen started listening for it.
	// J is a letter, so it resolves by virtual-key code and keeps working on a
	// Cyrillic layout - unlike the punctuation keys this project got burned by.
	static const TArray<FKey> TrackedKeys = {
		EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four,
		EKeys::Enter, EKeys::Escape, EKeys::J
	};

	KeysPressedThisFrame.Reset();
	TSet<FKey> DownNow;

	for (const FKey& Key : TrackedKeys)
	{
		if (!PC->IsInputKeyDown(Key))
		{
			continue;
		}
		DownNow.Add(Key);
		if (!KeysDownLastFrame.Contains(Key))
		{
			KeysPressedThisFrame.Add(Key); // rising edge
		}
	}

	KeysDownLastFrame = MoveTemp(DownNow);
}

void APDGameMode::PollScreenInput()
{
	APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	if (!PC)
	{
		return;
	}

	UpdateScreenKeyStates(PC);

	// A screen that just opened stays deaf for a moment, so one physical press can
	// never be read by both the screen it left and the screen it entered.
	if (ScreenInputLockout > 0.f)
	{
		// Real time: the world is frozen while paused, so game time cannot be used.
		ScreenInputLockout -= FApp::GetDeltaTime();
		return;
	}

	// Deliberately no SetInputMode/mouse-cursor fiddling anywhere here: doing that
	// put the viewport into GameAndUI, which made mouse look require a held button.
	switch (GetScreenState())
	{
	case EPDScreenState::MainMenu:
		if (WasScreenKeyPressed(EKeys::One) || WasScreenKeyPressed(EKeys::Enter))
		{
			StartMatchFromMenu();
		}
		else if (WasScreenKeyPressed(EKeys::J))
		{
			OpenJournal();
		}
		else if (WasScreenKeyPressed(EKeys::Two) || WasScreenKeyPressed(EKeys::Escape))
		{
			QuitToDesktop();
		}
		break;

	case EPDScreenState::Playing:
		if (WasScreenKeyPressed(EKeys::J))
		{
			OpenJournal();
		}
		else if (WasScreenKeyPressed(EKeys::Escape))
		{
			// Escape closes whatever the player just opened before it reaches for the
			// pause menu - that is the reflex every game trains. Which panels exist is
			// the pawn's business, so a new one is added there and this stays unchanged.
			APDCharacter* Player = Cast<APDCharacter>(PC->GetPawn());
			if (!Player || !Player->DismissTopPanel())
			{
				SetPaused(true);
			}
		}
		break;

	case EPDScreenState::Journal:
		if (WasScreenKeyPressed(EKeys::J) || WasScreenKeyPressed(EKeys::Escape))
		{
			CloseJournal();
		}
		break;

	case EPDScreenState::Paused:
		if (WasScreenKeyPressed(EKeys::J))
		{
			OpenJournal();
		}
		else if (WasScreenKeyPressed(EKeys::One) || WasScreenKeyPressed(EKeys::Escape))
		{
			SetPaused(false);
		}
		else if (WasScreenKeyPressed(EKeys::Two))
		{
			RestartMatch();
		}
		else if (WasScreenKeyPressed(EKeys::Three))
		{
			ReturnToMenu();
		}
		else if (WasScreenKeyPressed(EKeys::Four))
		{
			QuitToDesktop();
		}
		break;

	case EPDScreenState::GameOver:
		if (WasScreenKeyPressed(EKeys::One))
		{
			RestartMatch();
		}
		else if (WasScreenKeyPressed(EKeys::Two))
		{
			ReturnToMenu();
		}
		else if (WasScreenKeyPressed(EKeys::Three))
		{
			QuitToDesktop();
		}
		break;
	}
}

void APDGameMode::BeginPlay()
{
	Super::BeginPlay();
	NextWaveTime = FirstWaveDelay;

	// The look is set up here rather than in the map, so it lives in C++ with the
	// rest of the game and can be reviewed in a diff.
	if (AtmosphereClass)
	{
		GetWorld()->SpawnActor<APDAtmosphere>(AtmosphereClass, FVector::ZeroVector, FRotator::ZeroRotator);
	}

	// NOTE: the opening camp is spawned on the first Tick, not here. At GameMode
	// BeginPlay the player pawn does not exist yet, so GetDefenseCenter() would
	// fall back to the world origin and drop the camp relative to (0,0,0) instead
	// of relative to the player.
}

void APDGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);


	// One entry point for every screen, evaluated before anything else so a paused
	// or finished match can still be navigated.
	PollScreenInput();

	const EPDScreenState Screen = GetScreenState();

	if (Screen == EPDScreenState::MainMenu)
	{
		return; // no clock, no waves, no camps until the match actually starts
	}

	if (Screen == EPDScreenState::Paused)
	{
		return; // the engine pause already froze the world; nothing to advance
	}

	// The journal sits over the menu, the pause screen or a paused match, and never
	// advances any of them. Without this it would fall through to the wave logic
	// whenever it was opened from the main menu, where the clock must not run.
	if (Screen == EPDScreenState::Journal)
	{
		return;
	}

	// Aged before the game-over check so lingering numbers still fade out.
	for (int32 i = DamagePopups.Num() - 1; i >= 0; i--)
	{
		DamagePopups[i].Age += DeltaSeconds;
		if (DamagePopups[i].Age >= DamagePopupLifetime)
		{
			DamagePopups.RemoveAt(i);
		}
	}

	for (int32 i = ScreenMessages.Num() - 1; i >= 0; i--)
	{
		ScreenMessages[i].Age += DeltaSeconds;
		if (ScreenMessages[i].Age >= ScreenMessageLifetime)
		{
			ScreenMessages.RemoveAt(i);
		}
	}

	if (bGameOver)
	{
		return;
	}

	GameClock += DeltaSeconds;
	Difficulty = 1.f + (GameClock / 60.f) * DifficultyPerMinute;

	// Opening camp, placed on the first tick that has a player pawn to measure from.
	if (!bOpeningCampSpawned && UGameplayStatics::GetPlayerPawn(GetWorld(), 0))
	{
		bOpeningCampSpawned = true;
		TrySpawnCamp();
	}

	if (GameClock >= NextWaveTime)
	{
		BeginWave();
		NextWaveTime += WaveInterval;
	}

	if (PreparationRemaining > 0.f)
	{
		PreparationRemaining = FMath::Max(0.f, PreparationRemaining - DeltaSeconds);
	}
	else if (SpawnQueue.Num() > 0)
	{
		SpawnCooldown -= DeltaSeconds;
		if (SpawnCooldown <= 0.f)
		{
			SpawnNextQueuedEntry();
			SpawnCooldown = CurrentSpawnGap;
		}
	}
}

void APDGameMode::BeginWave()
{
	WaveNumber++;

	// A new wave starting means the previous round just ended - repair the base.
	// Skipped for wave 1, which no round precedes.
	if (WaveNumber > 1 && MainBase.IsValid())
	{
		MainBase->HealOnRoundEnd();
	}

	if (TalentWaveInterval > 0 && WaveNumber % TalentWaveInterval == 0)
	{
		if (APDCharacter* Player = Cast<APDCharacter>(UGameplayStatics::GetPlayerCharacter(GetWorld(), 0)))
		{
			Player->TalentComp->NotifyWaveMilestone();
		}
	}

	PlanWave();

	// Camps and rifts are refreshed on wave boundaries, after the wave has been
	// planned so a rift opening now cannot retroactively resize this wave.
	UpdateCampsAndRifts();

	// Every wave opens with a preparation window instead of spawning immediately.
	PreparationRemaining = PreparationDuration;
	SpawnCooldown = 0.f;
}

bool APDGameMode::IsBossWave(int32 Wave) const
{
	return BossEnemyClass != nullptr && BossWave > 0 && Wave == BossWave;
}

const FPDWaveScript* APDGameMode::FindWaveScript(int32 Wave) const
{
	for (const FPDWaveScript& Script : WaveScripts)
	{
		if (Script.Wave == Wave)
		{
			return &Script;
		}
	}
	return nullptr;
}

void APDGameMode::PlanWave()
{
	SpawnQueue.Reset();

	EnsureSpawnPoints();
	SelectSpawnPointsForWave(WaveNumber);

	if (WaveSpawnPointIndices.Num() == 0)
	{
		return;
	}

	// A boss wave IS the wave: one boss, from one direction, and nothing else -
	// no head-count scaling, no rift reinforcement. Returning early is what
	// guarantees that; there is no second place where a boss could be queued.
	if (IsBossWave(WaveNumber))
	{
		FPDQueuedSpawn BossEntry;
		BossEntry.EnemyClass = BossEnemyClass;
		BossEntry.SpawnPointIndex = WaveSpawnPointIndices[0];
		BossEntry.Count = 1;
		SpawnQueue.Add(BossEntry);

		AddScreenMessage(FString::Printf(TEXT("WAVE %d - BOSS!"), WaveNumber), FLinearColor(1.f, 0.5f, 0.15f));
		return;
	}

	// An ignored rift reinforces this wave - checked at planning time, so the
	// preparation screen already shows the bigger head count.
	const bool bPenalised = IsAnyRiftOverdue();
	if (bPenalised)
	{
		AddScreenMessage(TEXT("A rift is still open - this wave is 50% stronger!"), FLinearColor(1.f, 0.4f, 0.3f));
	}

	int32 SpawnEvents = BaseEnemiesPerWave + (WaveNumber - 1) * ExtraEnemiesPerWave;

	// The linear ramp gets ahead of the player's answer in the second half of a
	// run, so the later waves are trimmed. Applied BEFORE the rift penalty, so an
	// ignored rift still costs its full advertised 50% of whatever the wave is.
	if (WaveNumber >= LateWaveEasingStart)
	{
		SpawnEvents = FMath::Max(1, FMath::RoundToInt(SpawnEvents * LateWaveCountMultiplier));
	}

	// A scripted wave multiplies whatever the curve produced. Applied BEFORE the
	// rift penalty so that penalty still means "+50% of this wave", whatever this
	// wave turned out to be - the two stack, and on a scripted wave that is a lot.
	if (const FPDWaveScript* Script = FindWaveScript(WaveNumber))
	{
		SpawnEvents = FMath::Max(1, FMath::RoundToInt(SpawnEvents * Script->EnemyCountMultiplier));
		if (!Script->Announcement.IsEmpty())
		{
			AddScreenMessage(Script->Announcement, FLinearColor(1.f, 0.45f, 0.2f));
		}
	}

	if (bPenalised)
	{
		SpawnEvents = FMath::RoundToInt(SpawnEvents * OverdueRiftWaveMultiplier);
	}

	for (int32 i = 0; i < SpawnEvents; i++)
	{
		FPDQueuedSpawn Entry;
		Entry.EnemyClass = PickEnemyClassForWave(WaveNumber);
		Entry.SpawnPointIndex = WaveSpawnPointIndices[FMath::RandRange(0, WaveSpawnPointIndices.Num() - 1)];
		// Swarms arrive as a burst; rolled now so the preparation screen can show
		// the exact head count.
		Entry.Count = (SwarmEnemyClass && Entry.EnemyClass == SwarmEnemyClass)
			? FMath::RandRange(SwarmMinPackSize, SwarmMaxPackSize)
			: 1;
		SpawnQueue.Add(Entry);
	}

	// Last, because it can only be worked out once the queue is final.
	//
	// The wave is SPREAD across its window rather than released at a fixed stagger.
	// At a fixed stagger the whole wave arrived in the first few seconds and the rest
	// of the round was empty - a spike followed by silence, which is what made the
	// pacing feel ragged. Handing the same enemies out continuously trades that peak
	// for sustained pressure, and it deliberately removes the quiet stretch the
	// player used to recover in.
	//
	// Derived from the queue every wave, so it is right for a scripted wave, a
	// rift-penalised one and an ordinary one alike.
	CurrentSpawnGap = MaxSpawnGap;
	if (bFitWaveToSpawnWindow && SpawnQueue.Num() > 0)
	{
		const float Window = FMath::Max(1.f, WaveInterval - PreparationDuration) * WaveSpawnSpreadFraction;
		CurrentSpawnGap = FMath::Clamp(Window / SpawnQueue.Num(), MinSpawnGap, MaxSpawnGap);
	}
}

FString APDGameMode::SpawnPointLabel(int32 Index)
{
	// 0..25 -> A..Z, then A1, B1, ...
	const TCHAR Letter = (TCHAR)('A' + (Index % 26));
	const int32 Cycle = Index / 26;
	return Cycle == 0 ? FString::Chr(Letter) : FString::Printf(TEXT("%c%d"), Letter, Cycle);
}

void APDGameMode::EnsureSpawnPoints()
{
	// Drop anything that was destroyed between waves.
	SpawnPoints.RemoveAll([](const APDSpawnPoint* Point) { return Point == nullptr; });

	if (SpawnPoints.Num() > 0)
	{
		return;
	}

	// Level-placed points win; their order is sorted by name so labels stay stable.
	for (TActorIterator<APDSpawnPoint> It(GetWorld()); It; ++It)
	{
		SpawnPoints.Add(*It);
	}
	SpawnPoints.Sort([](const APDSpawnPoint& A, const APDSpawnPoint& B)
	{
		return A.GetName() < B.GetName();
	});

	if (SpawnPoints.Num() > 0)
	{
		return;
	}

	// Nothing placed: build the default set from AutoSpawnPointOffsets.
	const FVector Center = GetDefenseCenter();
	for (const FVector& Offset : AutoSpawnPointOffsets)
	{
		// SOLID GROUND IS REQUIRED. This used to accept a failed trace and place the
		// point at the candidate anyway - so once the defended centre drifted toward
		// the edge, the offset landed past the floor and every enemy from that point
		// spawned over the void and fell forever.
		//
		// The same mistake was fixed for camps and rifts long ago; the auto spawn
		// points were simply never revisited. Instead of failing, the offset is
		// walked back toward the centre until ground is found - so the point ends up
		// as far out as the map actually allows.
		FVector Location = Center;
		bool bFoundGround = false;

		for (float Reach = 1.f; Reach >= 0.2f && !bFoundGround; Reach -= 0.1f)
		{
			const FVector Candidate = Center + Offset * Reach;

			FHitResult Hit;
			FCollisionQueryParams QueryParams(TEXT("SpawnPointTrace"), false, nullptr);
			GetWorld()->LineTraceSingleByChannel(Hit, Candidate + FVector(0.f, 0.f, 3000.f), Candidate - FVector(0.f, 0.f, 5000.f), ECC_Visibility, QueryParams);

			if (Hit.bBlockingHit)
			{
				Location = Hit.ImpactPoint + FVector(0.f, 0.f, 100.f);
				bFoundGround = true;
			}
		}

		if (!bFoundGround)
		{
			// Even the centre has no floor under it - nothing sane is possible, so
			// say so rather than quietly placing a point that drops its whole wave.
			UE_LOG(LogTemp, Error, TEXT("PDGameMode: no solid ground for a spawn point anywhere along %s - waves will spawn at the defended centre."), *Offset.ToString());
		}

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (APDSpawnPoint* Point = GetWorld()->SpawnActor<APDSpawnPoint>(APDSpawnPoint::StaticClass(), Location, FRotator::ZeroRotator, Params))
		{
			SpawnPoints.Add(Point);
		}
	}
}

void APDGameMode::SelectSpawnPointsForWave(int32 Wave)
{
	WaveSpawnPointIndices.Reset();
	WaveSpawnPointNames.Reset();

	const int32 NumPoints = SpawnPoints.Num();
	if (NumPoints == 0)
	{
		return;
	}

	// A scripted wave can demand every direction at once, which the rotation below
	// would only reach on its own once per full cycle.
	const FPDWaveScript* Script = FindWaveScript(Wave);
	if (Script && Script->bUseAllSpawnPoints)
	{
		for (int32 i = 0; i < NumPoints; i++)
		{
			WaveSpawnPointIndices.Add(i);
			WaveSpawnPointNames.Add(SpawnPointLabel(i));
		}
		return;
	}

	// Walk every non-empty subset of the available points in increasing bitmask
	// order: A, B, AB, C, AC, BC, ABC, ... then wrap around. Adding a point
	// automatically extends the rotation.
	const int32 NumCombinations = (1 << NumPoints) - 1;
	const int32 Mask = ((Wave - 1) % NumCombinations) + 1;

	for (int32 i = 0; i < NumPoints; i++)
	{
		if (Mask & (1 << i))
		{
			WaveSpawnPointIndices.Add(i);
			WaveSpawnPointNames.Add(SpawnPointLabel(i));
		}
	}
}

int32 APDGameMode::GetPendingSpawnCount() const
{
	int32 Total = 0;
	for (const FPDQueuedSpawn& Entry : SpawnQueue)
	{
		Total += Entry.Count;
	}
	return Total;
}

TArray<FVector> APDGameMode::GetWaveSpawnPointLocations() const
{
	TArray<FVector> Locations;
	for (int32 Index : WaveSpawnPointIndices)
	{
		if (SpawnPoints.IsValidIndex(Index) && SpawnPoints[Index])
		{
			Locations.Add(SpawnPoints[Index]->GetActorLocation());
		}
	}
	return Locations;
}

TArray<FPDWavePlanLine> APDGameMode::GetWavePlanLines() const
{
	TArray<FPDWavePlanLine> Lines;

	for (const FPDQueuedSpawn& Entry : SpawnQueue)
	{
		if (!Entry.EnemyClass)
		{
			continue;
		}

		const APDEnemyCharacter* CDO = Entry.EnemyClass->GetDefaultObject<APDEnemyCharacter>();
		const FString Name = CDO ? CDO->EnemyDisplayName : Entry.EnemyClass->GetName();

		FPDWavePlanLine* Existing = Lines.FindByPredicate([&Name](const FPDWavePlanLine& Line) { return Line.EnemyName == Name; });
		if (Existing)
		{
			Existing->Count += Entry.Count;
		}
		else
		{
			FPDWavePlanLine Line;
			Line.EnemyName = Name;
			Line.Count = Entry.Count;
			Lines.Add(Line);
		}
	}

	Lines.Sort([](const FPDWavePlanLine& A, const FPDWavePlanLine& B) { return A.Count > B.Count; });
	return Lines;
}

void APDGameMode::AddScreenMessage(const FString& Text, const FLinearColor& Color)
{
	FPDScreenMessage Msg;
	Msg.Text = Text;
	Msg.Color = Color;
	Msg.Age = 0.f;
	ScreenMessages.Add(Msg);
}

void APDGameMode::RegisterWorldMarker(UPDWorldMarkerComponent* InMarker)
{
	if (InMarker)
	{
		WorldMarkers.AddUnique(InMarker);
	}
}

void APDGameMode::UnregisterWorldMarker(UPDWorldMarkerComponent* InMarker)
{
	WorldMarkers.RemoveAll([InMarker](const TWeakObjectPtr<UPDWorldMarkerComponent>& Entry)
	{
		return !Entry.IsValid() || Entry.Get() == InMarker;
	});
}

bool APDGameMode::FindEventLocation(float MinDist, float MaxDist, FVector& OutLocation) const
{
	const FVector Center = GetDefenseCenter();
	FCollisionQueryParams QueryParams(TEXT("EventSpot"), false, nullptr);

	// Clearance probe. It has to sit ABOVE the ground: a sphere centred just over
	// the floor always overlaps the floor itself, which would reject every spot
	// that actually has ground under it (and leave only the void as "free").
	const float ProbeRadius = 350.f;
	const float ProbeHeight = ProbeRadius + 80.f;
	const FCollisionShape Probe = FCollisionShape::MakeSphere(ProbeRadius);

	// Solid ground is mandatory. Accepting a candidate whose downward trace missed
	// used to drop camps and rifts off the edge of the playable area: the actor
	// hung in the void, everything it spawned fell forever until KillZ ate it, and
	// the camp then decided it had been cleared and deleted itself.
	//
	// If the requested ring lies entirely off the map (small test levels), pull it
	// in and try again rather than placing anything in mid-air.
	float TryMin = MinDist;
	float TryMax = MaxDist;

	for (int32 Round = 0; Round < 5; Round++)
	{
		for (int32 Attempt = 0; Attempt < 24; Attempt++)
		{
			const float Angle = FMath::FRandRange(0.f, 2.f * PI);
			const float Dist = FMath::FRandRange(TryMin, TryMax);
			const FVector Ring = Center + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Dist;

			FHitResult GroundHit;
			if (!GetWorld()->LineTraceSingleByChannel(GroundHit, Ring + FVector(0.f, 0.f, 5000.f), Ring - FVector(0.f, 0.f, 5000.f), ECC_Visibility, QueryParams))
			{
				continue; // nothing underneath - off the map
			}

			const FVector Candidate = GroundHit.ImpactPoint + FVector(0.f, 0.f, 50.f);

			// Keep clear of anything already standing there (buildings, other events).
			if (!GetWorld()->OverlapBlockingTestByChannel(Candidate + FVector(0.f, 0.f, ProbeHeight), FQuat::Identity, ECC_WorldStatic, Probe, QueryParams))
			{
				OutLocation = Candidate;
				return true;
			}
		}

		// Shrink the ring and retry - better close than nowhere. The floor is a
		// share of the REQUESTED distance rather than a flat number, so a level
		// with little ground far out still cannot dump objectives on the doorstep.
		TryMin = FMath::Max(MinDist * 0.6f, TryMin * 0.8f);
		TryMax = FMath::Max(TryMin + 800.f, TryMax * 0.8f);
	}

	return false;
}

int32 APDGameMode::CountActiveCamps() const
{
	int32 Count = 0;
	for (TActorIterator<APDEnemyCamp> It(GetWorld()); It; ++It)
	{
		if (*It && !(*It)->IsActorBeingDestroyed())
		{
			Count++;
		}
	}
	return Count;
}

int32 APDGameMode::CountActiveRifts() const
{
	int32 Count = 0;
	for (TActorIterator<APDRift> It(GetWorld()); It; ++It)
	{
		if (*It && !(*It)->IsActorBeingDestroyed())
		{
			Count++;
		}
	}
	return Count;
}

bool APDGameMode::IsAnyRiftOverdue() const
{
	for (TActorIterator<APDRift> It(GetWorld()); It; ++It)
	{
		const APDRift* Rift = *It;
		if (Rift && !Rift->IsActorBeingDestroyed() && Rift->IsOverdue())
		{
			return true;
		}
	}
	return false;
}

int32 APDGameMode::PickUnusedCampPreset(int32 NumPresets) const
{
	if (NumPresets <= 0)
	{
		return -1;
	}

	// Two camps of the same kind at once would make the pair of objectives read as
	// one, so a new camp only draws from the types nobody is currently using.
	TArray<int32> Available;
	for (int32 i = 0; i < NumPresets; i++)
	{
		Available.Add(i);
	}

	for (TActorIterator<APDEnemyCamp> It(GetWorld()); It; ++It)
	{
		const APDEnemyCamp* Camp = *It;
		if (Camp && !Camp->IsActorBeingDestroyed())
		{
			Available.Remove(Camp->GetPresetIndex());
		}
	}

	// Every type already on the field (more camps than presets): fall back to any.
	if (Available.Num() == 0)
	{
		return FMath::RandRange(0, NumPresets - 1);
	}
	return Available[FMath::RandRange(0, Available.Num() - 1)];
}

void APDGameMode::TrySpawnCamp()
{
	if (!CampClass || CountActiveCamps() >= MaxActiveCamps || WaveNumber < NextCampWave)
	{
		return;
	}

	FVector Location;
	if (!FindEventLocation(CampMinDistance, CampMaxDistance, Location))
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Deferred so difficulty AND the preset are set before BeginPlay spawns guards.
	const FTransform SpawnTM(FRotator::ZeroRotator, Location);
	APDEnemyCamp* Camp = GetWorld()->SpawnActorDeferred<APDEnemyCamp>(CampClass, SpawnTM, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Camp)
	{
		Camp->ConfigureDifficulty(Difficulty);
		Camp->SetPreset(PickUnusedCampPreset(Camp->GetNumPresets()));
		Camp->FinishSpawning(SpawnTM);
	}
}

void APDGameMode::TrySpawnRift()
{
	if (!RiftClass || WaveNumber < FirstRiftWave || WaveNumber < NextRiftWave)
	{
		return;
	}

	const bool bLateGame = WaveNumber >= RiftLateGameWave;
	const int32 MaxActive = bLateGame ? MaxActiveRiftsLate : MaxActiveRiftsEarly;
	if (CountActiveRifts() >= MaxActive)
	{
		return;
	}

	FVector Location;
	if (!FindEventLocation(RiftMinDistance, RiftMaxDistance, Location))
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	APDRift* Rift = GetWorld()->SpawnActor<APDRift>(RiftClass, Location, FRotator::ZeroRotator, Params);
	if (Rift)
	{
		Rift->ConfigureForWave(WaveNumber, Difficulty);
		NextRiftWave = WaveNumber + (bLateGame ? RiftWaveIntervalLate : RiftWaveIntervalEarly);
		AddScreenMessage(TEXT("A rift has opened! Close it yourself - towers cannot hurt it."), FLinearColor(0.8f, 0.5f, 1.f));
	}
}

void APDGameMode::ForceRiftsOpen(int32 DesiredActive)
{
	if (!RiftClass)
	{
		return;
	}

	int32 Opened = 0;

	// Bounded by ATTEMPTS, not successes: FindEventLocation legitimately fails when
	// the arena is crowded, and looping until the count is reached would hang the
	// frame trying to place a rift that will not fit anywhere.
	const int32 MaxAttempts = DesiredActive * 4;
	for (int32 Attempt = 0; Attempt < MaxAttempts && CountActiveRifts() < DesiredActive; Attempt++)
	{
		FVector Location;
		if (!FindEventLocation(RiftMinDistance, RiftMaxDistance, Location))
		{
			continue;
		}

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		APDRift* Rift = GetWorld()->SpawnActor<APDRift>(RiftClass, Location, FRotator::ZeroRotator, Params);
		if (Rift)
		{
			Rift->ConfigureForWave(WaveNumber, Difficulty);
			Opened++;
		}
	}

	// Push the ordinary cadence out, so the wave after a flood does not calmly add
	// one more on top of it.
	NextRiftWave = WaveNumber + RiftWaveIntervalLate;

	if (Opened > 0)
	{
		// Reports what actually opened rather than what was asked for - if the arena
		// had no room for all of them, the banner says so by saying less.
		AddScreenMessage(FString::Printf(TEXT("%d rifts tear open at once!"), Opened),
			FLinearColor(0.8f, 0.5f, 1.f));
	}
}

void APDGameMode::UpdateCampsAndRifts()
{
	TrySpawnCamp();

	// A scripted wave sets the rift count outright and skips the normal cadence -
	// ignoring the usual pacing is the entire point of a set piece.
	const FPDWaveScript* Script = FindWaveScript(WaveNumber);
	if (Script && Script->ForcedRiftCount > 0)
	{
		ForceRiftsOpen(Script->ForcedRiftCount);
		return;
	}

	TrySpawnRift();
}

void APDGameMode::NotifyCampCleared(APDEnemyCamp* Camp)
{
	// A replacement is allowed only a couple of waves later.
	NextCampWave = WaveNumber + CampRespawnWaveDelay;
}

void APDGameMode::AddDamagePopup(const FVector& WorldLocation, float Amount, EPDDamagePopupKind Kind)
{
	if (Amount <= 0.f)
	{
		return;
	}

	if (DamagePopups.Num() >= MaxDamagePopups)
	{
		DamagePopups.RemoveAt(0); // drop the oldest
	}

	FPDDamagePopup Popup;
	// Scatter each number a little. Multi-hit sources (a Volley fan, Chain, a
	// swarm) land several hits on the same actor in the same frame, and without
	// this they stack pixel-perfect on top of each other and read as a single hit.
	Popup.WorldLocation = WorldLocation + FVector(
		FMath::FRandRange(-50.f, 50.f),
		FMath::FRandRange(-50.f, 50.f),
		FMath::FRandRange(-25.f, 25.f));
	Popup.Amount = Amount;
	Popup.Kind = Kind;
	Popup.Age = 0.f;
	DamagePopups.Add(Popup);
}

void APDGameMode::RegisterEnemy(APDEnemyCharacter* Enemy)
{
	if (Enemy) { ActiveEnemies.AddUnique(Enemy); }
}

void APDGameMode::UnregisterEnemy(APDEnemyCharacter* Enemy)
{
	// Swap-remove: order is irrelevant here and it keeps removal O(1) even when a
	// whole wave dies in the same frame.
	ActiveEnemies.RemoveAllSwap([Enemy](const TWeakObjectPtr<APDEnemyCharacter>& E)
	{
		return !E.IsValid() || E.Get() == Enemy;
	});
}

void APDGameMode::RegisterBuilding(APDBuildingBase* Building)
{
	if (Building) { ActiveBuildings.AddUnique(Building); }
}

void APDGameMode::UnregisterBuilding(APDBuildingBase* Building)
{
	ActiveBuildings.RemoveAllSwap([Building](const TWeakObjectPtr<APDBuildingBase>& B)
	{
		return !B.IsValid() || B.Get() == Building;
	});
}

int32 APDGameMode::CountLivingEnemies() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<APDEnemyCharacter>& Entry : ActiveEnemies)
	{
		const APDEnemyCharacter* Enemy = Entry.Get();
		// Enemies killed this frame are already destroyed but can still be iterated
		// before GC runs - skip them so a cleared field really reads as cleared.
		// Camp guards are optional content sitting far away and never march on the
		// base, so they must not block the wave from being skipped.
		if (Enemy && !Enemy->IsActorBeingDestroyed() && Enemy->HealthComp->IsAlive() && !Enemy->IsCampBound())
		{
			Count++;
		}
	}
	return Count;
}

bool APDGameMode::CanStartNextWaveEarly() const
{
	// Blocked while the current wave still has enemies queued up (they spawn
	// staggered, so the field can look empty long before the wave is done) or
	// while any of them are still alive.
	return !bGameOver && SpawnQueue.Num() == 0 && CountLivingEnemies() == 0;
}

bool APDGameMode::TryStartNextWaveEarly()
{
	if (!CanStartNextWaveEarly())
	{
		return false;
	}

	// Pull the schedule forward; Tick() runs the normal wave-start path from here,
	// including the talent milestone check.
	NextWaveTime = GameClock;
	return true;
}

bool APDGameMode::TrySkipAhead()
{
	if (bGameOver)
	{
		return false;
	}

	// One key, two meanings: cut the preparation window short, or - once the field
	// is clear - pull the next wave forward.
	if (PreparationRemaining > 0.f)
	{
		PreparationRemaining = 0.f;
		return true;
	}

	return TryStartNextWaveEarly();
}

FVector APDGameMode::GetDefenseCenter() const
{
	if (MainBase.IsValid())
	{
		return MainBase->GetActorLocation();
	}
	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
	return PlayerPawn ? PlayerPawn->GetActorLocation() : FVector::ZeroVector;
}

FVector APDGameMode::PickSpawnLocationAt(int32 SpawnPointIndex) const
{
	// Enemies only ever come from the wave's selected spawn points.
	if (SpawnPoints.IsValidIndex(SpawnPointIndex) && SpawnPoints[SpawnPointIndex])
	{
		return SpawnPoints[SpawnPointIndex]->GetActorLocation() + FVector(0.f, 0.f, 100.f);
	}

	// Only reached if a point was destroyed mid-wave: fall back to a ring position.
	const FVector Center = GetDefenseCenter();
	const double Angle = FMath::FRandRange(0.0, 2.0 * PI);
	const FVector Candidate = Center + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0) * SpawnRadius;

	FHitResult Hit;
	FCollisionQueryParams QueryParams(TEXT("SpawnTrace"), false, nullptr);
	GetWorld()->LineTraceSingleByChannel(Hit, Candidate + FVector(0.f, 0.f, 2000.f), Candidate - FVector(0.f, 0.f, 2000.f), ECC_Visibility, QueryParams);

	if (Hit.bBlockingHit)
	{
		return Hit.ImpactPoint + FVector(0.f, 0.f, 120.f);
	}
	return Candidate + FVector(0.f, 0.f, 120.f);
}

TSubclassOf<APDEnemyCharacter> APDGameMode::PickEnemyClassForWave(int32 Wave) const
{
	TArray<TSubclassOf<APDEnemyCharacter>> Available;
	for (const FPDEnemyRosterEntry& Entry : EnemyRoster)
	{
		if (Entry.EnemyClass && Wave >= Entry.UnlockWave)
		{
			Available.Add(Entry.EnemyClass);
		}
	}

	if (Available.Num() == 0)
	{
		return EnemyClass;
	}
	return Available[FMath::RandRange(0, Available.Num() - 1)];
}

void APDGameMode::SpawnNextQueuedEntry()
{
	if (SpawnQueue.Num() == 0)
	{
		return;
	}

	const FPDQueuedSpawn Entry = SpawnQueue[0];
	SpawnQueue.RemoveAt(0);

	const TSubclassOf<APDEnemyCharacter> ChosenClass = Entry.EnemyClass;
	if (!ChosenClass)
	{
		return;
	}

	const int32 Count = FMath::Max(1, Entry.Count);
	const FVector SpawnLoc = PickSpawnLocationAt(Entry.SpawnPointIndex);
	const FRotator FaceCenter = (GetDefenseCenter() - SpawnLoc).Rotation();

	for (int32 i = 0; i < Count; i++)
	{
		const FVector Jitter = (Count > 1)
			? FVector(FMath::FRandRange(-150.f, 150.f), FMath::FRandRange(-150.f, 150.f), 0.f)
			: FVector::ZeroVector;

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

		APDEnemyCharacter* Enemy = GetWorld()->SpawnActor<APDEnemyCharacter>(ChosenClass, SpawnLoc + Jitter, FRotator(0.f, FaceCenter.Yaw, 0.f), Params);
		if (Enemy)
		{
			const float EliteChance = FMath::Min(0.25f, 0.03f * WaveNumber);
			const bool bElite = WaveNumber >= 4 && FMath::FRand() < EliteChance;
			Enemy->InitStats(Difficulty, bElite);
			Enemy->SpawnDefaultController();
		}
	}
}

bool APDGameMode::AreCellsFree(const TArray<FIntPoint>& InCells, bool bUpperLevel) const
{
	const TSet<int64>& Level = bUpperLevel ? OccupiedUpperCells : OccupiedCells;
	for (const FIntPoint& Cell : InCells)
	{
		if (Level.Contains(CellKey(Cell)))
		{
			return false;
		}
	}
	return true;
}

void APDGameMode::ClaimCells(const TArray<FIntPoint>& InCells, bool bUpperLevel)
{
	TSet<int64>& Level = bUpperLevel ? OccupiedUpperCells : OccupiedCells;
	for (const FIntPoint& Cell : InCells)
	{
		Level.Add(CellKey(Cell));
	}
}

void APDGameMode::ReleaseCells(const TArray<FIntPoint>& InCells, bool bUpperLevel)
{
	TSet<int64>& Level = bUpperLevel ? OccupiedUpperCells : OccupiedCells;
	for (const FIntPoint& Cell : InCells)
	{
		Level.Remove(CellKey(Cell));
	}
}





void APDGameMode::RegisterMainBase(class APDMainBase* InBase)
{
	MainBase = InBase;
}

void APDGameMode::NotifyMainBaseDestroyed(class APDMainBase* InBase)
{
	if (MainBase.Get() == InBase)
	{
		MainBase.Reset();
	}
	TriggerGameOver(TEXT("Your Main Base was destroyed!"));
}

bool APDGameMode::FindSafeRespawnLocation(const APDCharacter* Player, FVector& OutLocation) const
{
	if (!Player || !MainBase.IsValid())
	{
		return false;
	}

	const UCapsuleComponent* Capsule = Player->GetCapsuleComponent();
	const float Radius = Capsule ? Capsule->GetScaledCapsuleRadius() : 34.f;
	const float HalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 88.f;

	// Slightly fattened probe so the player never lands flush against a wall face.
	const FCollisionShape Probe = FCollisionShape::MakeCapsule(Radius + 10.f, HalfHeight + 5.f);
	FCollisionQueryParams QueryParams(TEXT("RespawnProbe"), false, Player);

	const FVector Center = MainBase->GetActorLocation();
	const int32 NumAngles = 12;

	// Work outwards: 2 cells (4 m) first, out to 5 cells if the base is walled in.
	for (int32 RingCells = 2; RingCells <= 5; RingCells++)
	{
		// Random starting angle so repeated deaths do not always drop the player
		// on the same side of the base.
		const float AngleOffset = FMath::FRandRange(0.f, 2.f * PI);

		for (int32 i = 0; i < NumAngles; i++)
		{
			const float Angle = AngleOffset + (2.f * PI * i) / NumAngles;
			FVector Candidate = Center + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * (RingCells * PD_CELL_SIZE);

			// Settle onto whatever ground is there before testing for room.
			FHitResult GroundHit;
			if (GetWorld()->LineTraceSingleByChannel(GroundHit, Candidate + FVector(0.f, 0.f, 1500.f), Candidate - FVector(0.f, 0.f, 2000.f), ECC_Visibility, QueryParams))
			{
				// Landing on the roof of a wall or tower is technically "not stuck",
				// but it strands the player on top of their own defences - keep
				// looking for actual ground.
				if (Cast<APDBuildingBase>(GroundHit.GetActor()))
				{
					continue;
				}
				Candidate = GroundHit.ImpactPoint;
			}
			Candidate.Z += HalfHeight + 10.f;

			if (!GetWorld()->OverlapBlockingTestByChannel(Candidate, FQuat::Identity, ECC_Pawn, Probe, QueryParams))
			{
				OutLocation = Candidate;
				return true;
			}
		}
	}

	return false;
}

bool APDGameMode::TryRespawnPlayer(class APDCharacter* Player)
{
	if (MainBase.IsValid() && Player)
	{
		FVector RespawnLoc;
		if (!FindSafeRespawnLocation(Player, RespawnLoc))
		{
			// Fully enclosed: drop in from above the base rather than teleport into a wall.
			RespawnLoc = MainBase->GetActorLocation() + FVector(0.f, 0.f, 600.f);
		}

		Player->SetActorLocation(RespawnLoc, false, nullptr, ETeleportType::TeleportPhysics);
		return true;
	}

	TriggerGameOver(TEXT("You died with no Main Base to return to."));
	return false;
}

void APDGameMode::TriggerGameOver(const FString& Reason)
{
	if (bGameOver)
	{
		return;
	}
	bGameOver = true;
	GameOverReason = Reason;
	SpawnQueue.Reset();
	PreparationRemaining = 0.f;
}
