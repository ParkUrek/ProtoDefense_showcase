#include "PDSpawnPoint.h"
#include "Components/StaticMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

APDSpawnPoint::APDSpawnPoint()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = SceneRoot;

	// Visible marker in the editor; no collision, hidden in game.
	MarkerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Marker"));
	MarkerMesh->SetupAttachment(SceneRoot);
	MarkerMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	MarkerMesh->SetHiddenInGame(true);
	MarkerMesh->SetRelativeScale3D(FVector(0.6f, 0.6f, 1.2f));
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeMesh(TEXT("/Engine/BasicShapes/Cone.Cone"));
		if (ConeMesh.Succeeded())
		{
			MarkerMesh->SetStaticMesh(ConeMesh.Object);
		}
	}
}
