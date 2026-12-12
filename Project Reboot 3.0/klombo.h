#pragma once

// klombo.h v4 - AI Klombo dla Project Reboot 3.0 (S19.30). Header-only.
//
// Zachowanie (jak w prosbie):
//   - chodzi WalkSec (30 s) w jedna strone, potem stoi RestSec (30 s) i losuje nowy kierunek
//   - gdy w pobliskim zasiegu jest Klomberry (WID_Athena_ButterCakeFruit) - przerywa
//     i idzie do niej, potem "wciaga" ja do pyska i zjada
//   - gdy w cos uderzy (brak postepu) - zmienia kierunek
//   - NIE TELEPORTUJE sie: ruch to prawdziwe AddMovementInput na pionku z kontrolerem AI,
//     wiec animacje chodzenia graja same (zalezne od predkosci pionka).
//     Teleportowana jest tylko jagoda, ktora jest wciagana do pyska.
//
// NIEPRZETESTOWANE w grze. Miejsca do sprawdzenia: SPRAWDZ.

#include "reboot.h"
#include "Actor.h"
#include "Pawn.h"
#include "Controller.h"
#include "AIController.h"
#include "World.h"
#include "FortPickup.h"
#include "FortItem.h"
#include "GameplayStatics.h"
#include "Vector.h"
#include "Rotator.h"

#include <random>
#include <vector>
#include <string>
#include <cmath>
#include <chrono>
#include <algorithm>

namespace KlomboAI
{
	// --- ustawienia (100 uu = 1 m) ---
	inline float WalkSec = 30.f;        // tyle chodzi w jedna strone
	inline float RestSec = 30.f;        // tyle stoi miedzy marszami
	inline float SenseRadius = 4000.f;  // jak daleko "widzi" jagody
	inline float EatRadius = 500.f;     // od tej odleglosci zaczyna wciagac (Klombo jest duzy)
	inline float PullSec = 1.5f;        // czas wciagania jagody do pyska
	inline float ChewSec = 3.f;         // pauza po zjedzeniu
	inline float SeekTimeoutSec = 25.f; // po tylu sekundach rezygnuje z jednej jagody
	inline float MouthForward = 350.f;  // gdzie jest "pysk": przed Klombo ...
	inline float MouthUp = 150.f;       // ... i ponad ziemia
	inline float StuckSec = 1.0f;       // tyle bez postepu = "uderzyl w cos"
	inline float MinMovePerSec = 30.f;  // minimalny postep uznawany za ruch

	enum class State { Walk, Rest, Seek, Pull, Chew };

	struct Brain
	{
		AActor* Pawn = nullptr;
		State state = State::Walk;
		float timer = 0.f;
		FVector dir{};
		bool hasDir = false;

		AFortPickup* berry = nullptr;
		FVector pullStart{};
		float seekTimer = 0.f;
		std::vector<AActor*> ignored;

		FVector lastPos{};
		float stuckTimer = 0.f;
		bool controllerTried = false;
	};

	inline std::vector<Brain> Brains;
	inline std::mt19937 Rng{ std::random_device{}() };

	inline float RandRange(float a, float b) { return std::uniform_real_distribution<float>(a, b)(Rng); }

	inline float Dist2D(const FVector& a, const FVector& b)
	{
		return (float)std::sqrt((a.X - b.X) * (a.X - b.X) + (a.Y - b.Y) * (a.Y - b.Y));
	}

	inline FVector Dir2D(const FVector& from, const FVector& to)
	{
		float dx = (float)(to.X - from.X), dy = (float)(to.Y - from.Y);
		float l = std::sqrt(dx * dx + dy * dy);
		return l < 1e-3f ? FVector(0, 0, 0) : FVector(dx / l, dy / l, 0);
	}

	inline FVector RandomDir()
	{
		float ang = RandRange(0.f, 6.2831853f);
		return FVector(std::cos(ang), std::sin(ang), 0);
	}

	// ---------- operacje silnika ----------

	// APawn::AddMovementInput(FVector WorldDirection, float ScaleValue, bool bForce)
	// Dziala tylko, gdy pionek ma kontroler - patrz EnsureController.
	inline void AddMovementInput(AActor* Pawn, const FVector& Dir, float Scale = 1.f)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Pawn.AddMovementInput");
		if (!Fn || !Pawn) return;

		struct { FVector WorldDirection; float ScaleValue; bool bForce; } Params{ Dir, Scale, true };
		Pawn->ProcessEvent(Fn, &Params);
	}

	// Obrot pionka w strone kierunku (przez kontroler)
	inline void FaceDirection(AActor* Pawn, const FVector& Dir)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Controller.SetControlRotation");
		if (!Fn || !Pawn || (Dir.X == 0 && Dir.Y == 0)) return;

		auto Controller = ((APawn*)Pawn)->GetController();
		if (!Controller) return;

		FRotator rot{};
		rot.Yaw = std::atan2(Dir.Y, Dir.X) * 57.2957795f;
		((AActor*)Controller)->ProcessEvent(Fn, &rot);
	}

	// Pionek przywolany komenda "summon" nie ma kontrolera AI, a bez niego ruch i animacje
	// nie dzialaja. Tworzymy kontroler z klasy zapisanej w pionku i go "possessujemy".
	inline bool EnsureController(Brain& b)
	{
		auto Pawn = (APawn*)b.Pawn;
		if (Pawn->GetController()) return true;
		if (b.controllerTried) return false; // juz probowalismy, nie spamuj
		b.controllerTried = true;

		UClass* ControllerClass = Pawn->GetAIControllerClass().Get();
		if (!ControllerClass)
			ControllerClass = FindObject<UClass>(L"/Script/AIModule.AIController");

		if (!ControllerClass)
		{
			LOG_INFO(LogDev, "[Klombo] Brak klasy kontrolera AI - ruch nie bedzie dzialal");
			return false;
		}

		auto Controller = GetWorld()->SpawnActor<AAIController>(ControllerClass);
		if (!Controller)
		{
			LOG_INFO(LogDev, "[Klombo] Nie udalo sie zrespic kontrolera AI");
			return false;
		}

		Controller->Possess(Pawn);
		LOG_INFO(LogDev, "[Klombo] Kontroler AI nadany: {}", ControllerClass->GetName());
		return Pawn->GetController() != nullptr;
	}

	// Nazwa klasy Klombo: NPC_Pawn_ButterCake_A_C
	inline bool IsKlombo(AActor* Actor)
	{
		if (!Actor || !Actor->ClassPrivate) return false;
		auto Name = Actor->ClassPrivate->GetName();
		std::transform(Name.begin(), Name.end(), Name.begin(), ::tolower);
		return Name.find("buttercake") != std::string::npos || Name.find("klombo") != std::string::npos;
	}

	inline bool IsBerry(AFortPickup* Pickup)
	{
		auto Entry = Pickup->GetPrimaryPickupItemEntry();
		if (!Entry) return false;
		auto Def = Entry->GetItemDefinition();
		return Def && Def->GetName() == "WID_Athena_ButterCakeFruit";
	}

	inline void SetState(Brain& b, State s)
	{
		b.state = s;
		b.timer = 0.f;
		b.stuckTimer = 0.f;
	}

	inline void StartWalk(Brain& b)
	{
		b.dir = RandomDir();
		b.hasDir = true;
		SetState(b, State::Walk);
	}

	// ---------- lista Klombo na mapie ----------
	inline void RefreshBrains()
	{
		static auto PawnClass = FindObject<UClass>(L"/Script/Engine.Pawn");
		auto Pawns = UGameplayStatics::GetAllActorsOfClass(GetWorld(), PawnClass);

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
				Brain nb; nb.Pawn = P; nb.lastPos = P->GetActorLocation();
				StartWalk(nb);
				Brains.push_back(nb);
				LOG_INFO(LogDev, "[Klombo] Znaleziono: {}", P->GetFullName());
			}
		}

		static int LastLogged = -1;
		if ((int)Pawns.Num() != LastLogged)
		{
			LastLogged = Pawns.Num();
			LOG_INFO(LogDev, "[Klombo] Pionkow na mapie: {}, sterowanych Klombo: {}", Pawns.Num(), Brains.size());

			if (Brains.empty())
			{
				for (int i = 0; i < Pawns.Num() && i < 25; i++)
					if (Pawns.at(i) && Pawns.at(i)->ClassPrivate)
						LOG_INFO(LogDev, "[Klombo]   pionek: {}", Pawns.at(i)->ClassPrivate->GetName());
			}
		}
		Pawns.Free();
	}

	// ---------- logika jednego Klombo ----------
	inline void TickBrain(Brain& b, float dt, const std::vector<AFortPickup*>& Berries)
	{
		if (!b.Pawn || b.Pawn->IsActorBeingDestroyed()) return;
		EnsureController(b);

		FVector pos = b.Pawn->GetActorLocation();

		// najblizsza jagoda (pomijamy te, z ktorych zrezygnowalismy)
		AFortPickup* Nearest = nullptr;
		float Best = SenseRadius;
		for (auto Berry : Berries)
		{
			if (std::find(b.ignored.begin(), b.ignored.end(), (AActor*)Berry) != b.ignored.end()) continue;
			float d = Dist2D(pos, Berry->GetActorLocation());
			if (d < Best) { Best = d; Nearest = Berry; }
		}

		// jagoda ma pierwszenstwo przed chodzeniem i odpoczynkiem
		if ((b.state == State::Walk || b.state == State::Rest) && Nearest)
		{
			b.berry = Nearest;
			b.seekTimer = 0.f;
			SetState(b, State::Seek);
			LOG_INFO(LogDev, "[Klombo] Widze Klomberry, ide po nia");
		}

		auto BerryStillThere = [&](AFortPickup* p)
		{
			return p && std::find(Berries.begin(), Berries.end(), p) != Berries.end();
		};

		switch (b.state)
		{
		case State::Walk:
		{
			b.timer += dt;
			FaceDirection(b.Pawn, b.dir);
			AddMovementInput(b.Pawn, b.dir);

			// uderzyl w cos? (prawie sie nie przesunal mimo ruchu)
			float moved = Dist2D(pos, b.lastPos);
			if (moved < MinMovePerSec * dt) b.stuckTimer += dt; else b.stuckTimer = 0.f;
			if (b.stuckTimer > StuckSec)
			{
				b.dir = RandomDir();
				b.stuckTimer = 0.f;
			}

			if (b.timer >= WalkSec)
			{
				SetState(b, State::Rest);
				LOG_INFO(LogDev, "[Klombo] Odpoczywam {} s", (int)RestSec);
			}
			break;
		}

		case State::Rest:
		{
			b.timer += dt; // brak ruchu - pionek stoi
			if (b.timer >= RestSec)
			{
				StartWalk(b); // nowy kierunek
				LOG_INFO(LogDev, "[Klombo] Ruszam w nowym kierunku");
			}
			break;
		}

		case State::Seek:
		{
			if (!BerryStillThere(b.berry)) { b.berry = nullptr; StartWalk(b); break; }

			b.seekTimer += dt;
			FVector bp = b.berry->GetActorLocation();
			float d = Dist2D(pos, bp);

			if (d <= EatRadius)
			{
				b.pullStart = bp;
				SetState(b, State::Pull);
				FaceDirection(b.Pawn, Dir2D(pos, bp));
				LOG_INFO(LogDev, "[Klombo] Wciagam jagode");
				break;
			}

			if (b.seekTimer > SeekTimeoutSec) // nie moze dojsc - odpuszcza
			{
				b.ignored.push_back(b.berry);
				b.berry = nullptr;
				StartWalk(b);
				break;
			}

			FVector dir = Dir2D(pos, bp);
			FaceDirection(b.Pawn, dir);
			AddMovementInput(b.Pawn, dir);
			break;
		}

		case State::Pull:
		{
			if (!BerryStillThere(b.berry)) { b.berry = nullptr; StartWalk(b); break; }

			b.timer += dt;
			float t = std::min(b.timer / PullSec, 1.f);

			// punkt "pyska": przed Klombo i lekko w gore
			FVector fwd = b.Pawn->GetActorForwardVector();
			FVector mouth((float)(pos.X + fwd.X * MouthForward),
			              (float)(pos.Y + fwd.Y * MouthForward),
			              (float)(pos.Z + MouthUp));

			FVector np((float)(b.pullStart.X + (mouth.X - b.pullStart.X) * t),
			           (float)(b.pullStart.Y + (mouth.Y - b.pullStart.Y) * t),
			           (float)(b.pullStart.Z + (mouth.Z - b.pullStart.Z) * t));

			// teleportujemy tylko jagode (wciagana), nie Klombo
			b.berry->TeleportTo(np, b.berry->GetActorRotation());

			if (t >= 1.f)
			{
				b.berry->K2_DestroyActor(); // zjedzona
				b.berry = nullptr;
				SetState(b, State::Chew);
				LOG_INFO(LogDev, "[Klombo] Zjedzone");
			}
			break;
		}

		case State::Chew:
		{
			b.timer += dt; // stoi i "przezuwa"
			if (b.timer >= ChewSec) StartWalk(b);
			break;
		}
		}

		b.lastPos = pos;
	}

	inline void Tick(float dt)
	{
		static auto PickupClass = FindObject<UClass>(L"/Script/FortniteGame.FortPickup");

		static float RefreshTimer = 0.f;
		RefreshTimer += dt;
		if (RefreshTimer > 2.f) { RefreshBrains(); RefreshTimer = 0.f; }
		if (Brains.empty()) return;

		std::vector<AFortPickup*> Berries;
		auto Pickups = UGameplayStatics::GetAllActorsOfClass(GetWorld(), PickupClass);
		for (int i = 0; i < Pickups.Num(); i++)
		{
			auto Pk = (AFortPickup*)Pickups.at(i);
			if (Pk && !Pk->IsActorBeingDestroyed() && IsBerry(Pk)) Berries.push_back(Pk);
		}
		Pickups.Free();

		for (auto& b : Brains) TickBrain(b, dt, Berries);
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
