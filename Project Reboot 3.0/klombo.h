#pragma once

// klombo.h - AI Klombo dla Project Reboot 3.0 (S19.30, UE 5.0, FVector = float)
// Zachowanie:
//   - szuka Klomberry (WID_Athena_ButterCakeFruit) w zasiegu i idzie do najblizszej
//   - po dojsciu "zjada" ja (niszczy pickup)
//   - bez jagod wedruje do losowych punktow
//   - gdy utknie / w cos uderzy (brak postepu w ruchu) zmienia kierunek
//
// NIEPRZETESTOWANE - nie mam jak uruchomic gry. Zalozenia do sprawdzenia sa
// oznaczone "SPRAWDZ". Plik jest header-only, laduje sie przez #include w NetDriver.cpp.

#include "reboot.h"
#include "Actor.h"
#include "Pawn.h"
#include "FortPickup.h"
#include "FortItem.h"
#include "GameplayStatics.h"
#include "Vector.h"
#include "Rotator.h"

#include <random>
#include <vector>
#include <string>
#include <chrono>
#include <cmath>
#include <algorithm>

namespace KlomboAI
{
	// --- ustawienia (jednostki Unreala: 100 uu = 1 m) ---
	inline float SenseRadius = 4000.f; // jak daleko widzi jagody
	inline float EatRadius = 200.f;    // z jakiej odleglosci zjada
	inline float WanderRange = 3000.f; // promien losowania celu wedrowki
	inline float WanderReach = 250.f;  // cel uznany za osiagniety
	inline float RetargetSec = 8.f;    // max czas na jeden cel
	inline float StuckSec = 0.6f;      // tyle bez postepu = "uderzyl w cos"
	inline float MinMovePerSec = 30.f; // minimalny postep uznawany za ruch

	// Ruch przez teleport malymi krokami - dziala nawet gdy AI Klombo blokuje AddMovementInput.
	// Ustaw false, jesli chcesz tylko AddMovementInput.
	inline bool UseTeleportMove = true;
	inline float MoveSpeed = 350.f; // uu na sekunde (350 = ok. 3,5 m/s)

	struct Brain
	{
		AActor* Pawn = nullptr;
		FVector WanderTarget{};
		bool HasTarget = false;
		float WanderTimer = 0.f;
		FVector LastPos{};
		float StuckTimer = 0.f;
	};

	inline std::vector<Brain> Brains;
	inline std::mt19937 Rng{ std::random_device{}() };

	inline float RandRange(float a, float b) { return std::uniform_real_distribution<float>(a, b)(Rng); }

	inline float Dist2D(const FVector& a, const FVector& b)
	{
		return std::sqrt((a.X - b.X) * (a.X - b.X) + (a.Y - b.Y) * (a.Y - b.Y));
	}

	inline FVector Dir2D(const FVector& from, const FVector& to)
	{
		float dx = to.X - from.X, dy = to.Y - from.Y;
		float l = std::sqrt(dx * dx + dy * dy);
		return l < 1e-3f ? FVector(0, 0, 0) : FVector(dx / l, dy / l, 0);
	}

	inline FVector RandomTarget(const FVector& from)
	{
		float ang = RandRange(0.f, 6.2831853f);
		float r = RandRange(600.f, WanderRange);
		return FVector(from.X + std::cos(ang) * r, from.Y + std::sin(ang) * r, from.Z);
	}

	// APawn::AddMovementInput(FVector WorldDirection, float ScaleValue, bool bForce)
	inline void AddMovementInput(AActor* Pawn, const FVector& Dir, float Scale = 1.f)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Pawn.AddMovementInput");
		if (!Fn || !Pawn) return;

		struct { FVector WorldDirection; float ScaleValue; bool bForce; } Params{ Dir, Scale, true };
		Pawn->ProcessEvent(Fn, &Params);
	}

	// Ruch: obrot w strone celu + maly krok teleportem
	inline void StepToward(AActor* Pawn, const FVector& Dir, float dt)
	{
		if (!Pawn) return;
		if (!UseTeleportMove) { AddMovementInput(Pawn, Dir); return; }
		if (Dir.X == 0 && Dir.Y == 0) return;

		FVector pos = Pawn->GetActorLocation();
		FVector np(pos.X + Dir.X * MoveSpeed * dt, pos.Y + Dir.Y * MoveSpeed * dt, pos.Z);

		FRotator rot = Pawn->GetActorRotation();
		rot.Yaw = std::atan2(Dir.Y, Dir.X) * 57.2957795f;
		Pawn->TeleportTo(np, rot);
	}

	// SPRAWDZ: pelna nazwa klasy pionka na 19.30 (powinna zawierac "ButterCake")
	inline bool IsKlombo(AActor* Actor)
	{
		if (!Actor || !Actor->ClassPrivate) return false;
		auto Name = Actor->ClassPrivate->GetName();
		std::transform(Name.begin(), Name.end(), Name.begin(), ::tolower);
		// wewnetrzna nazwa Klombo to "ButterCake"; zostawiam tez "klombo" na wszelki wypadek
		return Name.find("buttercake") != std::string::npos || Name.find("klombo") != std::string::npos;
	}

	// SPRAWDZ: czy pickup ma ItemDefinition o nazwie WID_Athena_ButterCakeFruit
	inline bool IsBerry(AFortPickup* Pickup)
	{
		auto Entry = Pickup->GetPrimaryPickupItemEntry();
		if (!Entry) return false;
		auto Def = Entry->GetItemDefinition();
		return Def && Def->GetName() == "WID_Athena_ButterCakeFruit";
	}

	inline void RefreshBrains()
	{
		static auto PawnClass = FindObject<UClass>(L"/Script/Engine.Pawn");
		auto Pawns = UGameplayStatics::GetAllActorsOfClass(GetWorld(), PawnClass);

		// usun mozgi dla zniszczonych pionkow
		Brains.erase(std::remove_if(Brains.begin(), Brains.end(), [&](const Brain& b)
		{
			for (int i = 0; i < Pawns.Num(); i++) if (Pawns.at(i) == b.Pawn) return false;
			return true;
		}), Brains.end());

		for (int i = 0; i < Pawns.Num(); i++)
		{
			auto P = Pawns.at(i);
			if (!IsKlombo(P)) continue;

			bool known = false;
			for (auto& b : Brains) if (b.Pawn == P) { known = true; break; }
			if (!known)
			{
				Brain nb; nb.Pawn = P; nb.LastPos = P->GetActorLocation(); Brains.push_back(nb);
				LOG_INFO(LogDev, "[Klombo] Znaleziono: {}", P->GetFullName());
			}
		}

		static int LastLogged = -1;
		if ((int)Pawns.Num() != LastLogged)
		{
			LastLogged = Pawns.Num();
			LOG_INFO(LogDev, "[Klombo] Pionkow na mapie: {}, sterowanych Klombo: {}", Pawns.Num(), Brains.size());

			// nie znaleziono Klombo? wypisz klasy pionkow, zebysmy dopasowali nazwe
			if (Brains.empty())
			{
				for (int i = 0; i < Pawns.Num() && i < 25; i++)
					if (Pawns.at(i) && Pawns.at(i)->ClassPrivate)
						LOG_INFO(LogDev, "[Klombo]   pionek: {}", Pawns.at(i)->ClassPrivate->GetName());
			}
		}
		Pawns.Free();
	}

	inline void Tick(float dt)
	{
		static auto PickupClass = FindObject<UClass>(L"/Script/FortniteGame.FortPickup");

		static float RefreshTimer = 0.f;
		RefreshTimer += dt;
		if (RefreshTimer > 2.f) { RefreshBrains(); RefreshTimer = 0.f; }
		if (Brains.empty()) return;

		// jagody szukamy raz na tick (wspolne dla wszystkich Klombo)
		std::vector<AFortPickup*> Berries;
		auto Pickups = UGameplayStatics::GetAllActorsOfClass(GetWorld(), PickupClass);
		for (int i = 0; i < Pickups.Num(); i++)
		{
			auto Pk = (AFortPickup*)Pickups.at(i);
			if (Pk && !Pk->IsActorBeingDestroyed() && IsBerry(Pk)) Berries.push_back(Pk);
		}
		Pickups.Free();

		for (auto& b : Brains)
		{
			if (!b.Pawn || b.Pawn->IsActorBeingDestroyed()) continue;
			FVector pos = b.Pawn->GetActorLocation();

			// najblizsza jagoda
			AFortPickup* Nearest = nullptr;
			float Best = SenseRadius;
			for (auto Berry : Berries)
			{
				float d = Dist2D(pos, Berry->GetActorLocation());
				if (d < Best) { Best = d; Nearest = Berry; }
			}

			if (Nearest)
			{
				if (Best <= EatRadius)
				{
					Nearest->K2_DestroyActor(); // "zjedzenie"
					Berries.erase(std::find(Berries.begin(), Berries.end(), Nearest));
					b.HasTarget = false;
					continue;
				}
				StepToward(b.Pawn, Dir2D(pos, Nearest->GetActorLocation()), dt);
			}
			else
			{
				b.WanderTimer += dt;
				if (!b.HasTarget || Dist2D(pos, b.WanderTarget) <= WanderReach || b.WanderTimer > RetargetSec)
				{
					b.WanderTarget = RandomTarget(pos);
					b.HasTarget = true;
					b.WanderTimer = 0.f;
				}
				StepToward(b.Pawn, Dir2D(pos, b.WanderTarget), dt);
			}

			// wykrywanie kolizji: prawie sie nie przesunal mimo ruchu -> nowy kierunek
			float moved = Dist2D(pos, b.LastPos);
			if (moved < MinMovePerSec * dt) b.StuckTimer += dt; else b.StuckTimer = 0.f;
			b.LastPos = pos;

			if (b.StuckTimer > StuckSec)
			{
				b.WanderTarget = RandomTarget(pos);
				b.HasTarget = true;
				b.WanderTimer = 0.f;
				b.StuckTimer = 0.f;
			}
		}
	}

	// wywolywane z TickFlushHook
	inline void OnServerTick()
	{
		using clock = std::chrono::steady_clock;
		static auto Last = clock::now();
		auto Now = clock::now();
		float dt = std::chrono::duration<float>(Now - Last).count();
		Last = Now;

		if (dt <= 0.f || dt > 1.f) return;
		Tick(dt);
	}
}
