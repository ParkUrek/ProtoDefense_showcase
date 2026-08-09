// PDSpawnPoint.h - drop these into the level to control where waves spawn.
// If none are placed, the game mode falls back to a ring around the base.
#pragma once

#include "ProtoDefense.h"
#include "GameFramework/Actor.h"
#include "PDSpawnPoint.generated.h"

UCLASS()
class APDSpawnPoint : public AActor
{
	GENERATED_BODY()

public:
	APDSpawnPoint();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	class UStaticMeshComponent* MarkerMesh;
};
