#pragma once

// Boty do meczu: strzelaja do siebie i do graczy, lootuja skrzynki, uciekaja przed burza.

#include <vector>
#include <string>
#include <cmath>

#include "bots.h"
#include "reboot.h"
#include "Vector.h"
#include "Rotator.h"
#include "FortPickup.h"
#include "FortPawn.h"
#include "FortWeapon.h"
#include "FortInventory.h"
#include "BuildingContainer.h"
#include "GameplayStatics.h"
#include "GameplayTagContainer.h"
#include "FortWeaponItemDefinition.h"
#include "klombo.h"

namespace BotAI
{
	// ===================== USTAWIENIA =====================
	static const bool  Enabled = true;
	static const int   BotCount = 99;          // na test ustaw np. 10
	static const float StartDelay = 10.f;      // ile sekund po wejsciu pierwszego gracza boty pojawiaja sie na wyspie
	static const float SpawnInterval = 0.25f;  // co ile sekund pojawia sie kolejny bot
	static const float PeaceTime = 8.f;        // tyle sekund po zrzucie na mape nikt nie atakuje pierwszy
	static const float Damage = 10.f;          // obrazenia jednego trafienia
	static const float FireInterval = 0.6f;    // przerwa miedzy strzalami
	static const float SightRange = 7000.f;    // jak daleko widza przed soba
	static const float HearRange = 1500.f;     // tak blisko zauwaza kogos nawet za plecami
	static const float AttackMemory = 4.f;     // ile sekund pamietaja ze ktos ich atakuje
	static const int   FullInventory = 5;      // tyle przedmiotow = pelny ekwipunek
	static const bool  ShowShooting = true;    // animacja strzalu (false jesli cos sie psuje)

	// ===================== BEZPIECZNE WSKAZNIKI =====================
	struct Ref
	{
		UObject* Obj = nullptr;
		int Index = -1;

		void Set(UObject* InObj)
		{
			Obj = InObj;
			Index = InObj ? InObj->InternalIndex : -1;
		}

		UObject* Get() const
		{
			if (!Obj || Index < 0)
				return nullptr;

			auto Item = GetItemByIndex(Index);

			if (!Item || Item->Object != Obj || Item->IsPendingKill())
				return nullptr;

			return Obj;
		}
	};

	struct Bot
	{
		Ref Controller;
		Ref Target;
		Ref Chest;
		std::vector<UObject*> BadChests;
		float NextThink = 0.f;
		float NextShot = 0.f;
		float LastAttacked = -100.f;
		float LastSeen = -100.f;
		float LastHealth = -1.f;
		int Orient = -1;
		bool bDeployed = false;
		FVector Home;
		bool bMissedFirst = false;
		bool bMoving = false;
		bool bEngaging = false;
		FVector MoveDir;
		FVector WanderPoint;
		bool bHasWander = false;
		FVector LastPos;
		float NextStuckCheck = 0.f;
		int Stuck = 0;
		float SideUntil = 0.f;
		float SideSign = 1.f;
		float ChestSince = 0.f;
	};

	struct Zone
	{
		bool bValid = false;
		FVector Center;
		float Radius = 0.f;
	};

	struct Cached
	{
		Ref Actor;
		FVector Location;
	};

	static std::vector<Bot> AllBots;
	static std::vector<Cached> Chests;
	static std::vector<Cached> Walls;
	static float NextChestScan = 0.f;
	static float NextWallScan = 0.f;
	static float PhaseStart = -1.f;
	static float DeployTime = -1.f;
	static float NextDiag = 0.f;
	static bool bWarmup = false;
	static float NextSpawn = 0.f;
	static int Spawned = 0;

	// ===================== MATEMATYKA =====================
	static float Dist2D(const FVector& A, const FVector& B)
	{
		float X = (float)(A.X - B.X);
		float Y = (float)(A.Y - B.Y);
		return std::sqrt(X * X + Y * Y);
	}

	static FVector Dir2D(const FVector& From, const FVector& To)
	{
		float X = (float)(To.X - From.X);
		float Y = (float)(To.Y - From.Y);
		float Len = std::sqrt(X * X + Y * Y);

		if (Len < 1.f)
			return FVector(1, 0, 0);

		return FVector(X / Len, Y / Len, 0);
	}

	static bool InZone(const Zone& Z, const FVector& P, float Scale = 1.f)
	{
		return !Z.bValid || Dist2D(Z.Center, P) <= Z.Radius * Scale;
	}

	static Zone GetZone()
	{
		Zone Result;
		auto GameMode = Cast<AFortGameModeAthena>(GetWorld()->GetGameMode());
		auto Indicator = GameMode->GetSafeZoneIndicator();

		if (!Indicator)
			return Result;

		static auto RadiusOffset = Indicator->GetOffset("Radius");
		Result.Center = Indicator->GetActorLocation();
		Result.Radius = Indicator->Get<float>(RadiusOffset);
		Result.bValid = Result.Radius > 1.f;
		return Result;
	}

	// ===================== FUNKCJE SILNIKA =====================
	static void AddMovementInput(APawn* Pawn, const FVector& Dir)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Pawn.AddMovementInput");
		struct { FVector WorldDirection; float ScaleValue; bool bForce; } Params{ Dir, 1.f, true };
		Pawn->ProcessEvent(Fn, &Params);
	}

	static void Face(AController* Controller, APawn* Pawn, const FVector& Dir)
	{
		FRotator Rot{};
		Rot.Yaw = std::atan2((float)Dir.Y, (float)Dir.X) * 57.29578f;

		static auto SetRotFn = FindObject<UFunction>(L"/Script/Engine.Actor.K2_SetActorRotation");
		struct { FRotator NewRotation; bool bTeleportPhysics; bool ReturnValue; } Params{ Rot, false, false };
		Pawn->ProcessEvent(SetRotFn, &Params);

		static auto ControlRotationOffset = Controller->GetOffset("ControlRotation");
		Controller->Get<FRotator>(ControlRotationOffset) = Rot;
	}

	static void SetAim(AController* Controller, const FVector& Dir)
	{
		FRotator Rot{};
		Rot.Yaw = std::atan2((float)Dir.Y, (float)Dir.X) * 57.29578f;

		static auto ControlRotationOffset = Controller->GetOffset("ControlRotation");
		Controller->Get<FRotator>(ControlRotationOffset) = Rot;
	}

	// true = bot obraca sie tam gdzie idzie, false = my go obracamy (celowanie)
	static void SetOrient(APawn* Pawn, bool bToMovement)
	{
		static auto CharacterMovementOffset = Pawn->GetOffset("CharacterMovement");
		auto Movement = Pawn->Get<UObject*>(CharacterMovementOffset);

		if (!Movement)
			return;

		static auto OrientOffset = Movement->GetOffset("bOrientRotationToMovement");
		static auto OrientMask = GetFieldMask(Movement->GetProperty("bOrientRotationToMovement"));
		static auto DesiredOffset = Movement->GetOffset("bUseControllerDesiredRotation");
		static auto DesiredMask = GetFieldMask(Movement->GetProperty("bUseControllerDesiredRotation"));
		static auto RateOffset = Movement->GetOffset("RotationRate");
		static auto YawOffset = Pawn->GetOffset("bUseControllerRotationYaw");
		static auto YawMask = GetFieldMask(Pawn->GetProperty("bUseControllerRotationYaw"));

		Movement->SetBitfieldValue(OrientOffset, OrientMask, bToMovement);
		Movement->SetBitfieldValue(DesiredOffset, DesiredMask, false);
		Pawn->SetBitfieldValue(YawOffset, YawMask, false);

		FRotator Rate{};
		Rate.Yaw = 720.f;
		Movement->Get<FRotator>(RateOffset) = Rate;
	}

	static void Jump(APawn* Pawn)
	{
		static auto StopFn = FindObject<UFunction>(L"/Script/Engine.Character.StopJumping");
		static auto JumpFn = FindObject<UFunction>(L"/Script/Engine.Character.Jump");
		Pawn->ProcessEvent(StopFn);
		Pawn->ProcessEvent(JumpFn);
	}

	// Widzi tylko jesli nic nie zaslania
	static bool CanSee(AController* Controller, APawn* Pawn, AActor* Other)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Controller.LineOfSightTo");

		if (!Fn)
			return false;

		FVector Eyes = Pawn->GetActorLocation();
		Eyes.Z += 60;

		struct { AActor* Other; FVector ViewPoint; bool bAlternateChecks; bool ReturnValue; } Params{ Other, Eyes, false, false };
		Controller->ProcessEvent(Fn, &Params);
		return Params.ReturnValue;
	}

	static bool IsAlive(AFortPawn* Pawn)
	{
		return Pawn && !Pawn->IsActorBeingDestroyed() && Pawn->GetHealth() > 0.f && !Pawn->IsDBNO();
	}

	// ===================== EKWIPUNEK =====================
	static AFortInventory* GetInventory(AController* Controller)
	{
		auto PlayerController = Cast<AFortPlayerController>(Controller);
		return PlayerController ? PlayerController->GetWorldInventory() : nullptr;
	}

	static int CountItems(AController* Controller)
	{
		auto Inventory = GetInventory(Controller);

		if (!Inventory)
			return FullInventory;

		int Count = 0;
		auto& Items = Inventory->GetItemList().GetItemInstances();

		for (int i = 0; i < Items.Num(); ++i)
		{
			auto Item = Items.at(i);

			if (!Item)
				continue;

			auto Definition = Item->GetItemEntry()->GetItemDefinition();

			if (Definition && IsPrimaryQuickbar(Definition))
				Count++;
		}

		return Count;
	}

	// Zwykly pistolet
	static UFortItemDefinition* GetPistol()
	{
		static UFortItemDefinition* Pistol = nullptr;
		static float NextTry = 0.f;

		float Now = UGameplayStatics::GetTimeSeconds(GetWorld());

		if (Pistol || Now < NextTry)
			return Pistol;

		NextTry = Now + 10.f;

		static auto RangedClass = FindObject<UClass>(L"/Script/FortniteGame.FortWeaponRangedItemDefinition");

		const wchar_t* Paths[] = {
			L"/Game/Athena/Items/Weapons/WID_Pistol_SemiAuto_Athena_C_Ore_T02.WID_Pistol_SemiAuto_Athena_C_Ore_T02",
			L"/Game/Athena/Items/Weapons/WID_Pistol_SemiAuto_Athena_UC_Ore_T03.WID_Pistol_SemiAuto_Athena_UC_Ore_T03"
		};

		for (auto Path : Paths)
		{
			Pistol = LoadObject<UFortItemDefinition>(Path, RangedClass);

			if (Pistol)
				break;
		}

		// nie ma takiego na tym sezonie - bierzemy dowolny pistolet, a jak nie to karabin
		if (!Pistol)
		{
			auto All = GetAllObjectsOfClass<UFortItemDefinition>(RangedClass);

			for (auto Item : All)
			{
				auto Name = Item->GetName();

				if (Name.find("WID_Pistol") == 0 && Name.find("Athena") != std::string::npos)
				{
					Pistol = Item;
					break;
				}
			}

			for (auto Item : All)
			{
				if (!Pistol && Item->GetName().find("WID_Assault") == 0)
					Pistol = Item;
			}
		}

		if (Pistol)
		{
			LOG_INFO(LogDev, "[BotAI] bron botow: {}", Pistol->GetName());
		}
		else
		{
			LOG_INFO(LogDev, "[BotAI] nie znaleziono zadnej broni!");
		}

		return Pistol;
	}

	// Daje pistolet i bierze go do reki
	static void HoldPistol(AController* Controller, AFortPawn* Pawn)
	{
		auto PlayerController = Cast<AFortPlayerController>(Controller);
		auto Inventory = GetInventory(Controller);
		auto Definition = GetPistol();

		if (!PlayerController || !Inventory || !Definition)
			return;

		auto Instance = Inventory->FindItemInstance(Definition);

		if (!Instance)
		{
			auto Result = Inventory->AddItem(Definition, nullptr, 1);
			Inventory->Update();

			if (Result.first.size() > 0)
				Instance = Result.first.at(0);
		}

		if (!Instance)
			return;

		auto Guid = Instance->GetItemEntry()->GetItemGuid();
		auto Weapon = Pawn->GetCurrentWeapon();

		if (!Weapon || !(Weapon->GetItemEntryGuid() == Guid))
			AFortPlayerController::ServerExecuteInventoryItemHook(PlayerController, Guid);
	}

	// Zbiera to co wypadlo ze skrzynki
	static void CollectLoot(AController* Controller, const FVector& Where)
	{
		auto Inventory = GetInventory(Controller);

		if (!Inventory)
			return;

		auto Pickups = UGameplayStatics::GetAllActorsOfClass(GetWorld(), AFortPickup::StaticClass());
		int Have = CountItems(Controller);

		for (int i = 0; i < Pickups.Num(); ++i)
		{
			auto Pickup = (AFortPickup*)Pickups.at(i);

			if (!Pickup || Pickup->IsActorBeingDestroyed() || Dist2D(Pickup->GetActorLocation(), Where) > 400.f)
				continue;

			auto Entry = Pickup->GetPrimaryPickupItemEntry();
			auto Definition = Entry->GetItemDefinition();

			if (!Definition || !IsPrimaryQuickbar(Definition) || Have >= FullInventory)
				continue;

			Inventory->AddItem(Definition, nullptr, Entry->GetCount(), Entry->GetLoadedAmmo());
			Pickup->K2_DestroyActor();
			Have++;
		}

		Pickups.Free();
		Inventory->Update();
	}

	// ===================== SKRZYNKI I PRZESZKODY =====================
	static void ScanChests(float Now)
	{
		if (Now < NextChestScan)
			return;

		NextChestScan = Now + 30.f;
		Chests.clear();

		auto Actors = UGameplayStatics::GetAllActorsOfClass(GetWorld(), ABuildingContainer::StaticClass());

		for (int i = 0; i < Actors.Num(); ++i)
		{
			auto Actor = (ABuildingContainer*)Actors.at(i);

			if (!Actor || Actor->GetName().find("Chest") == std::string::npos || Actor->IsAlreadySearched())
				continue;

			Cached Entry;
			Entry.Actor.Set(Actor);
			Entry.Location = Actor->GetActorLocation();
			Chests.push_back(Entry);
		}

		Actors.Free();
	}

	static void ScanWalls(float Now)
	{
		if (Now < NextWallScan)
			return;

		NextWallScan = Now + 45.f;
		Walls.clear();

		auto Actors = UGameplayStatics::GetAllActorsOfClass(GetWorld(), ABuildingSMActor::StaticClass());

		for (int i = 0; i < Actors.Num(); ++i)
		{
			auto Actor = (AActor*)Actors.at(i);

			if (!Actor || Actor->IsA(ABuildingContainer::StaticClass()))
				continue;

			Cached Entry;
			Entry.Actor.Set(Actor);
			Entry.Location = Actor->GetActorLocation();
			Walls.push_back(Entry);
		}

		Actors.Free();
	}

	// Niszczy to co stoi przed botem (bez podlog, schodow i dachow)
	static void BreakObstacle(const FVector& Pos, const FVector& Dir, float Now)
	{
		ScanWalls(Now);

		float Feet = (float)Pos.Z - 90.f;

		for (auto& Wall : Walls)
		{
			float Distance = Dist2D(Pos, Wall.Location);

			if (Distance > 300.f || std::fabs((float)Wall.Location.Z - Feet) > 150.f)
				continue;

			FVector To = Dir2D(Pos, Wall.Location);

			if ((float)(To.X * Dir.X + To.Y * Dir.Y) < 0.5f)
				continue;

			auto Actor = (ABuildingSMActor*)Wall.Actor.Get();

			if (!Actor || Actor->IsDestroyed())
				continue;

			auto Name = Actor->GetName();

			if (Name.find("Floor") != std::string::npos || Name.find("Stair") != std::string::npos || Name.find("Roof") != std::string::npos)
				continue;

			Actor->SilentDie();
			return;
		}
	}

	static ABuildingContainer* PickChest(Bot& B, const FVector& Pos, const Zone& Z)
	{
		ABuildingContainer* Best = nullptr;
		float BestDistance = 30000.f;

		for (auto& Chest : Chests)
		{
			float Distance = Dist2D(Pos, Chest.Location);

			// skrzynka w burzy = nie idziemy po nia
			if (Distance >= BestDistance || !InZone(Z, Chest.Location, 0.95f) || std::fabs((float)(Chest.Location.Z - Pos.Z)) > 1500.f)
				continue;

			auto Actor = (ABuildingContainer*)Chest.Actor.Get();

			if (!Actor || Actor->IsAlreadySearched())
				continue;

			bool bBad = false;

			for (auto Bad : B.BadChests)
			{
				if (Bad == Actor)
					bBad = true;
			}

			if (bBad)
				continue;

			Best = Actor;
			BestDistance = Distance;
		}

		return Best;
	}

	// ===================== WALKA =====================
	static AFortPawn* FindTarget(AController* Controller, APawn* Pawn, bool bAllAround)
	{
		auto GameMode = Cast<AFortGameModeAthena>(GetWorld()->GetGameMode());
		auto& Players = GameMode->GetAlivePlayers();
		FVector Pos = Pawn->GetActorLocation();
		FVector Forward = Pawn->GetActorForwardVector();

		std::vector<std::pair<float, AFortPawn*>> Candidates;

		std::vector<AController*> Others;

		for (int i = 0; i < Players.Num(); ++i)
		{
			auto Player = (AController*)Players.at(i);
			bool bIsOurBot = false;

			for (auto& Bot_ : AllBots)
			{
				if (Bot_.Controller.Obj == Player)
					bIsOurBot = true;
			}

			if (!bIsOurBot)
				Others.push_back(Player);
		}

		for (auto& Bot_ : AllBots)
			Others.push_back((AController*)Bot_.Controller.Get());

		for (auto Other : Others)
		{
			if (!Other || Other == Controller)
				continue;

			auto OtherPawn = (AFortPawn*)Other->GetPawn();

			if (!OtherPawn || OtherPawn == Pawn)
				continue;

			FVector OtherPos = OtherPawn->GetActorLocation();
			float Distance = Dist2D(Pos, OtherPos);

			if (Distance > SightRange)
				continue;

			FVector To = Dir2D(Pos, OtherPos);
			bool bInFront = (float)(To.X * Forward.X + To.Y * Forward.Y) > 0.35f;

			if (!bAllAround && !bInFront && Distance > HearRange)
				continue;

			Candidates.push_back({ Distance, OtherPawn });
		}

		// sprawdzamy maksymalnie 5 najblizszych
		for (int Checks = 0; Checks < 5 && Candidates.size() > 0; ++Checks)
		{
			size_t Best = 0;

			for (size_t i = 1; i < Candidates.size(); ++i)
			{
				if (Candidates[i].first < Candidates[Best].first)
					Best = i;
			}

			auto Candidate = Candidates[Best].second;
			Candidates.erase(Candidates.begin() + Best);

			if (IsAlive(Candidate) && CanSee(Controller, Pawn, Candidate))
				return Candidate;
		}

		return nullptr;
	}

	static void PlayShot(AFortPawn* Pawn)
	{
		if (!ShowShooting)
			return;

		auto Weapon = Pawn->GetCurrentWeapon();

		if (!Weapon)
			return;

		Weapon->GetAmmoCount() = 30;

		static auto StartFn = FindObject<UFunction>(L"/Script/FortniteGame.FortPawn.PawnStartFire");
		static auto StopFn = FindObject<UFunction>(L"/Script/FortniteGame.FortPawn.PawnStopFire");

		if (!StartFn || !StopFn)
			return;

		uint8 FireMode = 0;
		Pawn->ProcessEvent(StartFn, &FireMode);
		Pawn->ProcessEvent(StopFn, &FireMode);
	}

	static void Hurt(AFortPawn* Victim, AController* Killer, AFortPawn* KillerPawn)
	{
		float Shield = Victim->GetShield();
		float Health = Victim->GetHealth();
		float Left = Damage;

		if (Shield > 0.f)
		{
			float Taken = Shield < Left ? Shield : Left;
			Victim->SetShield(Shield - Taken);
			Left -= Taken;
		}

		if (Left <= 0.f)
			return;

		if (Health - Left > 0.f || bWarmup)
		{
			// na wyspie startowej nie zabijaja
			Victim->SetHealth(Health - Left > 1.f ? Health - Left : 1.f);
			return;
		}

		static auto ForceKillFn = FindObject<UFunction>(L"/Script/FortniteGame.FortPawn.ForceKill");

		struct { FGameplayTag DeathReason; AController* KillerController; AActor* KillerActor; } Params{ FGameplayTag(), Killer, KillerPawn };
		Victim->ProcessEvent(ForceKillFn, &Params);
	}

	static void Shoot(Bot& B, AController* Controller, AFortPawn* Pawn, AFortPawn* Target, float Now)
	{
		if (Now < B.NextShot)
			return;

		B.NextShot = Now + FireInterval + (rand() % 20) * 0.01f;
		PlayShot(Pawn);

		// pierwszy strzal zawsze pudluje, kazdy nastepny trafia
		if (!B.bMissedFirst)
			B.bMissedFirst = true;
		else
			Hurt(Target, Controller, Pawn);

		// trafiony (albo ostrzelany) bot wie ze jest atakowany
		for (auto& Other : AllBots)
		{
			auto OtherController = (AController*)Other.Controller.Get();

			if (OtherController && OtherController->GetPawn() == Target)
			{
				Other.LastAttacked = Now;

				if (!Other.Target.Get())
					Other.Target.Set(Pawn);
			}
		}
	}

	// ===================== MYSLENIE =====================
	static void Think(Bot& B, AController* Controller, AFortPawn* Pawn, const Zone& Z, float Now)
	{
		FVector Pos = Pawn->GetActorLocation();
		bool bOutside = !InZone(Z, Pos, 0.97f);

		// ktos zabral nam zycie?
		float Health = Pawn->GetHealth() + Pawn->GetShield();

		if (B.LastHealth >= 0.f && Health < B.LastHealth - 0.5f)
		{
			auto Attacker = FindTarget(Controller, Pawn, true);

			if (Attacker)
			{
				B.LastAttacked = Now;

				if (!B.Target.Get())
					B.Target.Set(Attacker);
			}
			else if (!bOutside)
			{
				B.LastAttacked = Now;
			}
		}

		B.LastHealth = Health;

		bool bAttacked = Now - B.LastAttacked < AttackMemory;
		// na wyspie i tuz po zrzucie nie atakuja pierwsi, ale oddaja
		bool bPeace = !bAttacked && (bWarmup || Now - DeployTime < PeaceTime);

		// 1. cel
		auto Target = (AFortPawn*)B.Target.Get();

		if (Target && (!IsAlive(Target) || Dist2D(Pos, Target->GetActorLocation()) > SightRange || !CanSee(Controller, Pawn, Target)))
			Target = nullptr;

		if (!Target && !bPeace)
		{
			Target = FindTarget(Controller, Pawn, bAttacked);

			if (Target && (Target != B.Target.Obj || Now - B.LastSeen > 3.f))
				B.bMissedFirst = false;
		}

		if (Target)
		{
			B.Target.Set(Target);
			B.LastSeen = Now;
		}
		else if (Now - B.LastSeen > 3.f)
		{
			B.Target.Set(nullptr);
		}

		// uciekamy z burzy, chyba ze ktos nas atakuje
		B.bEngaging = Target && (bAttacked || !bOutside);

		if (B.bEngaging)
		{
			B.bMoving = false;
			return;
		}

		if (bAttacked)
		{
			// atakowany, ale napastnik zniknal - czekamy i sie rozgladamy
			auto LastTarget = (AActor*)B.Target.Get();

			if (LastTarget)
				Face(Controller, Pawn, Dir2D(Pos, LastTarget->GetActorLocation()));

			B.bMoving = false;
			return;
		}

		// 2. dokad isc
		FVector Goal;

		if (bOutside)
		{
			Goal = Z.Center;
		}
		else
		{
			auto Chest = (ABuildingContainer*)B.Chest.Get();

			if (bWarmup || CountItems(Controller) >= FullInventory)
			{
				Chest = nullptr;
				B.Chest.Set(nullptr);
			}
			else if (!Chest || Chest->IsAlreadySearched() || !InZone(Z, Chest->GetActorLocation(), 0.95f))
			{
				Chest = PickChest(B, Pos, Z);
				B.Chest.Set(Chest);
				B.ChestSince = Now;
			}

			if (Chest)
			{
				Goal = Chest->GetActorLocation();

				if (Dist2D(Pos, Goal) < 220.f && std::fabs((float)(Goal.Z - Pos.Z)) < 300.f)
				{
					Chest->SpawnLoot(Pawn);
					Chest->SetAlreadySearched(true);
					Chest->BounceContainer();
					Chest->ForceNetUpdate();
					CollectLoot(Controller, Goal);
					B.Chest.Set(nullptr);
					B.bMoving = false;
					return;
				}

				// za dlugo idzie = nie da sie dojsc
				if (Now - B.ChestSince > 40.f)
				{
					B.BadChests.push_back(Chest);
					B.Chest.Set(nullptr);
				}
			}
			else if (bWarmup)
			{
				// spacer po wyspie
				if (!B.bHasWander || Dist2D(Pos, B.WanderPoint) < 200.f)
				{
					B.WanderPoint = B.Home;
					B.WanderPoint.X += (rand() % 3001) - 1500;
					B.WanderPoint.Y += (rand() % 3001) - 1500;
					B.bHasWander = true;
				}

				Goal = B.WanderPoint;
			}
			else
			{
				if (!B.bHasWander || Dist2D(Pos, B.WanderPoint) < 300.f || !InZone(Z, B.WanderPoint))
				{
					FVector Base = Z.bValid ? Z.Center : Pos;
					float Spread = Z.bValid && Z.Radius < 8000.f ? Z.Radius * 0.6f : 8000.f;
					B.WanderPoint = Base;
					B.WanderPoint.X += ((rand() % 2001) - 1000) * 0.001f * Spread;
					B.WanderPoint.Y += ((rand() % 2001) - 1000) * 0.001f * Spread;
					B.bHasWander = true;
				}

				Goal = B.WanderPoint;
			}
		}

		B.bMoving = true;
		B.MoveDir = Dir2D(Pos, Goal);

		// 3. utknal? skacze, niszczy, obchodzi bokiem
		if (Now >= B.NextStuckCheck)
		{
			B.NextStuckCheck = Now + 1.f;

			if (Dist2D(Pos, B.LastPos) < 80.f)
				B.Stuck++;
			else
				B.Stuck = 0;

			B.LastPos = Pos;

			if (B.Stuck >= 1)
				Jump(Pawn);

			if (B.Stuck >= 2 && !bWarmup)
				BreakObstacle(Pos, B.MoveDir, Now);

			if (B.Stuck >= 4)
			{
				B.SideUntil = Now + 1.5f;
				B.SideSign = (rand() % 2) ? 1.f : -1.f;
				B.bHasWander = false;
			}

			if (B.Stuck >= 10 && B.Chest.Get())
			{
				B.BadChests.push_back(B.Chest.Get());
				B.Chest.Set(nullptr);
				B.Stuck = 0;
			}
		}

		if (Now < B.SideUntil)
			B.MoveDir = FVector(-B.MoveDir.Y * B.SideSign, B.MoveDir.X * B.SideSign, 0);
	}

	// ===================== SPAWN =====================
	static std::vector<FVector> GetStartLocations()
	{
		std::vector<FVector> Result;
		static auto StartClass = FindObject<UClass>(L"/Script/FortniteGame.FortPlayerStartWarmup");
		auto Starts = UGameplayStatics::GetAllActorsOfClass(GetWorld(), StartClass);

		for (int i = 0; i < Starts.Num(); ++i)
		{
			auto Start = (AActor*)Starts.at(i);

			if (Start)
				Result.push_back(Start->GetActorLocation());
		}

		Starts.Free();
		return Result;
	}

	static FTransform MakeTransform(const FVector& Location)
	{
		FTransform Transform{};
		Transform.Translation = Location;
		Transform.Rotation.W = 1;
		Transform.Scale3D = FVector(1, 1, 1);
		return Transform;
	}

	// losowa skrzynka w strefie, nie za blisko graczy
	static FVector PickDropLocation(const Zone& Z)
	{
		FVector Location = Chests[rand() % Chests.size()].Location;
		auto GameMode = Cast<AFortGameModeAthena>(GetWorld()->GetGameMode());
		auto& Players = GameMode->GetAlivePlayers();

		for (int Try = 0; Try < 20; ++Try)
		{
			Location = Chests[rand() % Chests.size()].Location;

			if (!InZone(Z, Location, 0.9f))
				continue;

			bool bTooClose = false;

			for (int i = 0; i < Players.Num(); ++i)
			{
				auto Player = (AController*)Players.at(i);
				auto State = Player ? Cast<AFortPlayerStateAthena>(Player->GetPlayerState()) : nullptr;

				if (State && !State->IsBot() && Player->GetPawn() && Dist2D(Player->GetPawn()->GetActorLocation(), Location) < 3000.f)
					bTooClose = true;
			}

			if (!bTooClose)
				break;
		}

		Location.Z += 200;
		return Location;
	}

	static void SpawnOne(const FVector& Location, float Now)
	{
		auto Controller = Bots::SpawnBot(MakeTransform(Location), nullptr);
		Spawned++;

		if (!Controller)
			return;

		Bot NewBot;
		NewBot.Controller.Set(Controller);
		NewBot.Home = Location;
		NewBot.LastPos = Location;
		NewBot.NextThink = Now + 1.f + (rand() % 100) * 0.005f;
		AllBots.push_back(NewBot);

		LOG_INFO(LogDev, "[BotAI] bot {}/{}", Spawned, BotCount);
	}

	// Po autobusie: bot laduje na mapie z pistoletem
	static void Deploy(Bot& B, AController* Controller, const Zone& Z, float Now)
	{
		FVector Location = PickDropLocation(Z);
		auto Pawn = (AFortPawn*)Controller->GetPawn();

		if (Pawn && !Pawn->IsActorBeingDestroyed())
		{
			Pawn->TeleportTo(Location, FRotator{});
		}
		else
		{
			// gra zabrala mu postac przy wsiadaniu do autobusu - dajemy nowa
			auto NewPawn = GetWorld()->SpawnActor<AFortPlayerPawnAthena>(PlayerBot::PawnClass, MakeTransform(Location),
				CreateSpawnParameters(ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn));

			if (!NewPawn)
				return;

			Controller->Possess((APawn*)NewPawn);

			auto PlayerState = Cast<AFortPlayerStateAthena>(Controller->GetPlayerState());

			if (PlayerState)
			{
				static auto HeroTypeOffset = PlayerState->GetOffset("HeroType");
				auto HeroType = PlayerState->Get<UObject*>(HeroTypeOffset);

				if (HeroType)
					ApplyHID((AFortPlayerPawn*)NewPawn, HeroType, true);
			}

			Pawn = (AFortPawn*)NewPawn;
		}

		Pawn->SetMaxHealth(100);
		Pawn->SetHealth(100);

		B.bDeployed = true;
		B.LastHealth = -1.f;
		B.LastAttacked = -100.f;
		B.Target.Set(nullptr);
		B.Chest.Set(nullptr);
		B.bHasWander = false;
		B.bEngaging = false;
		B.bMoving = false;
		B.Orient = -1;
		B.LastPos = Location;
		B.NextThink = Now + 1.f + (rand() % 100) * 0.005f;
	}

	static void OnServerTick()
	{
		KlomboAI::OnServerTick();

		if (!Enabled)
			return;

		auto GameState = Cast<AFortGameStateAthena>(GetWorld()->GetGameState());
		auto GameMode = Cast<AFortGameModeAthena>(GetWorld()->GetGameMode());

		if (!GameState || !GameMode)
			return;

		auto Phase = GameState->GetGamePhase();

		if (Phase != EAthenaGamePhase::Warmup && Phase != EAthenaGamePhase::SafeZones)
			return;

		bWarmup = Phase == EAthenaGamePhase::Warmup;
		float Now = UGameplayStatics::GetTimeSeconds(GetWorld());

		// czekamy az ktos wejdzie na serwer
		if (PhaseStart < 0.f)
		{
			if (!PlayerBot::IsReadyToSpawnBot() || GameMode->GetAlivePlayers().Num() == 0)
				return;

			PhaseStart = Now;
		}

		if (Now - PhaseStart < StartDelay)
			return;

		Zone Z = bWarmup ? Zone() : GetZone();

		if (!bWarmup)
		{
			ScanChests(Now);

			if (DeployTime < 0.f)
				DeployTime = Now;
		}

		if (Spawned < BotCount && Now >= NextSpawn)
		{
			NextSpawn = Now + SpawnInterval;

			if (bWarmup)
			{
				static std::vector<FVector> Starts;

				if (Starts.size() == 0)
					Starts = GetStartLocations();

				if (Starts.size() > 0)
				{
					FVector Location = Starts[rand() % Starts.size()];
					Location.X += (rand() % 601) - 300;
					Location.Y += (rand() % 601) - 300;
					Location.Z += 100;
					SpawnOne(Location, Now);
				}
			}
			else if (Chests.size() > 0)
			{
				// autobus juz polecial - brakujace boty od razu na mape
				SpawnOne(PickDropLocation(Z), Now);
			}
		}

		if (Now >= NextDiag)
		{
			NextDiag = Now + 10.f;
			int Alive = 0, Fighting = 0;

			for (auto& B : AllBots)
			{
				if (B.Controller.Get())
					Alive++;

				if (B.bEngaging)
					Fighting++;
			}

			LOG_INFO(LogDev, "[BotAI] zyje {}, walczy {}", Alive, Fighting);
		}

		int Deploys = 0;

		for (size_t i = 0; i < AllBots.size(); ++i)
		{
			auto& B = AllBots[i];
			auto Controller = (AController*)B.Controller.Get();

			if (!Controller)
				continue;

			if (!bWarmup && !B.bDeployed)
			{
				// po kilku na klatke, zeby nie przycielo
				if (Chests.size() > 0 && Deploys < 3)
				{
					Deploys++;
					Deploy(B, Controller, Z, Now);
				}

				continue;
			}

			auto Pawn = (AFortPawn*)Controller->GetPawn();

			if (!Pawn || Pawn->IsActorBeingDestroyed() || Pawn->GetHealth() <= 0.f)
			{
				// martwy po zrzucie = koniec; na wyspie czeka na zrzut
				if (B.bDeployed)
					B.Controller.Set(nullptr);

				B.bEngaging = false;
				continue;
			}

			if (Now >= B.NextThink)
			{
				B.NextThink = Now + 0.3f + (rand() % 10) * 0.01f;
				HoldPistol(Controller, Pawn);
				Think(B, Controller, Pawn, Z, Now);

				int Orient = B.bMoving && !B.bEngaging ? 1 : 0;

				if (Orient != B.Orient)
				{
					B.Orient = Orient;
					SetOrient(Pawn, Orient == 1);
				}
			}

			auto Target = (AFortPawn*)B.Target.Get();

			if (B.bEngaging && Target && IsAlive(Target) && IsAlive(Pawn))
			{
				Face(Controller, Pawn, Dir2D(Pawn->GetActorLocation(), Target->GetActorLocation()));

				if (Now >= B.NextShot)
				{
					// strzela tylko jesli dalej widzi (nie przez sciane)
					if (CanSee(Controller, Pawn, Target))
						Shoot(B, Controller, Pawn, Target, Now);
					else
						B.bEngaging = false;
				}
			}
			else if (B.bMoving)
			{
				SetAim(Controller, B.MoveDir);
				AddMovementInput(Pawn, B.MoveDir);
			}
		}
	}
}

// KONIEC PLIKU boty.h
