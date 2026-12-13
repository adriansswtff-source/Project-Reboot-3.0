#pragma once

// klombo.h v7 - AI Klombo dla Project Reboot 3.0 (S19.30). Header-only.
//
// Zachowanie (jak w prosbie):
//   - chodzi WalkSec (30 s) w jedna strone, potem stoi RestSec (30 s) i losuje nowy kierunek
//   - gdy w pobliskim zasiegu jest Klomberry (WID_Athena_ButterCakeFruit) - przerywa
//     i idzie do niej, potem "wciaga" ja do pyska i zjada
//   - gdy uderzy w skale/sciane albo trafi na stromizne - zawraca
//   - jagode zjada przy glowie (nie wchodzi na nia) i odpala animacje jedzenia
//   - jest WOLNY (WalkScale / SeekScale); gdy zadasz mu lacznie 150 obrazen, BIEGNIE na gracza
//     (ChaseScale) i zadaje AttackDamage (50) HP co AttackCooldown sekund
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
#include "FortPawn.h"
#include "FortPlayerPawn.h"
#include "FortPickup.h"
#include "FortItem.h"
#include "GameplayStatics.h"
#include "Vector.h"
#include "Rotator.h"

#include <random>
#include <vector>
#include <string>
#include <cmath>
#include <cstring>
#include <chrono>
#include <algorithm>
#include <fstream>

namespace KlomboAI
{
	// --- ustawienia (100 uu = 1 m) ---
	inline float WalkSec = 30.f;        // tyle chodzi w jedna strone
	inline float RestSec = 30.f;        // tyle stoi miedzy marszami
	inline float SenseRadius = 4000.f;  // jak daleko "widzi" jagody
	inline float HeadForward = 900.f;   // glowa: tyle przed srodkiem Klombo (wieksze = staje dalej)
	inline float HeadSide = 300.f;      // ... tyle w prawo (ujemne = w lewo), jagoda jest OBOK glowy
	inline float HeadUp = 200.f;        // ... i tyle w gore
	inline float EatSlack = 150.f;      // zapas, z ktorego zaczyna wciagac
	inline float PullSec = 2.f;          // czas wciagania jagody do pyska
	inline float ChewSec = 6.f;         // po zjedzeniu: radosc, kichniecie, przedmioty
	inline float SeekTimeoutSec = 25.f; // po tylu sekundach rezygnuje z jednej jagody

	// skaly i stromizny
	inline float StuckSec = 1.2f;       // tyle bez postepu = "uderzyl w skale"
	inline float MinMovePerSec = 30.f;  // minimalny postep uznawany za ruch
	inline float ProbeDist = 120.f;     // co tyle drogi sprawdza nachylenie
	inline float MaxSlope = 0.65f;      // wysokosc/dystans; 0.65 = ok. 33 stopnie, mniej = ostrozniejszy
	inline float BackSec = 4.f;         // tyle sekund idzie do tylu po zawroceniu

	// animacje Klombo (nazwy z plikow gry)
	inline const char* LuredAnim = "ButterCake_Lured_Start_M";     // zobaczyl jagode
	inline const char* VacuumAnim = "ButterCake_Ability_Vacuum_M"; // wciaganie
	inline const char* ToHappyAnim = "ButterCake_Facial_Neutral_To_Happy";
	inline const char* HappyAnim = "ButterCake_Facial_Happy_Idle";
	inline const char* SneezeAnim = "ButterCake_Ability_Sneeze_M"; // wyplucie
	inline std::string SlamMontageName = ""; // uderzenie o ziemie: puste = szuka sam

	inline float LuredSec = 2.f;        // tyle stoi i robi mine, zanim podejdzie
	inline float HappyAt = 1.f;         // po zjedzeniu: kiedy Happy_Idle
	inline float SneezeAt = 2.5f;       // kiedy kicha
	inline float SpitAt = 3.7f;         // kiedy wylatuja przedmioty (dopasuj do kichniecia)
	inline float BlowholeUp = 900.f;    // wysokosc, z ktorej wylatuja
	inline float SpitDistance = 1000.f; // jak daleko od Klombo spadaja

	// uderzenie o ziemie: przechyl calego ciala, bo nie ma nazwy prawdziwej animacji
	inline bool FakeAnim = true;
	inline float RearAngle = 40.f;      // o ile stopni staje na tylnych nogach
	inline float RearSec = 0.8f;        // czas podnoszenia sie
	inline float HoldSec = 0.3f;        // chwila w gorze
	inline float DropSec = 0.15f;       // opadanie = uderzenie
	inline float SlamRadius = 800.f;    // w tej odleglosci uderzenie trafia

	// predkosc: 1.0 = pelna, mniej = wolniej (analogowy input)
	inline float WalkScale = 0.3f;      // zwykle chodzenie - wolne
	inline float SeekScale = 0.4f;      // marsz po jagode
	inline float ChaseScale = 1.0f;     // poscig za graczem - biegnie

	// walka
	inline float AggroDamage = 150.f;   // tyle obrazen (lacznie) musi dostac, zeby zaatakowac
	inline float AttackDamage = 50.f;   // HP zadawane graczowi
	inline float AttackRange = 450.f;   // z tej odleglosci bije
	inline float AttackCooldown = 2.f;  // sekundy miedzy ciosami
	inline float AggroSec = 30.f;       // tyle goni bez trafienia, potem odpuszcza
	inline float LoseRange = 10000.f;   // dalej niz to - odpuszcza
	inline bool DamageShieldFirst = false; // true = najpierw tarcza, potem HP
	inline float HitPauseSec = 1.5f;    // po ciosie stoi tyle sekund, potem goni dalej
	inline float DiagIntervalSec = 5.f; // co ile sekund log diagnostyczny [Klombo]
	inline float MoveFallbackSec = 4.f; // tyle bez ruchu -> przelacza na MoveToLocation

	enum class State { Walk, Rest, Seek, Pull, Chew, Chase };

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
		bool controllerTried = false;

		// walka
		float lastHealth = -1.f;
		AFortPawn* target = nullptr;
		float aggroTimer = 0.f;
		float attackCd = 0.f;
		float pauseTimer = 0.f;
		float lastShield = -1.f;
		bool damageSet = false;
		float damageTaken = 0.f; // zebrane obrazenia do progu AggroDamage

		// skaly / stromizny
		FVector anchor{};
		float probeTimer = 0.f;
		FVector moveDir{};
		FVector backDir{};
		float backTimer = 0.f;
		float sinceBack = 100.f;

		// animacja
		UObject* montage = nullptr;
		float slamTimer = -1.f; // >= 0 = trwa uderzenie o ziemie
		float tilt = 0.f;
		int chewStep = 0;
		float groundZ = 0.f;

		// diagnostyka i awaryjny ruch
		float diagTimer = 0.f;
		float moveWanted = 0.f;
		float moveAccum = 0.f;
		bool wantedMove = false;
		bool useMoveTo = false;
		float moveToTimer = 0.f;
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

	// Awaryjny ruch: AAIController::MoveToLocation w prostej linii (bez navmesha).
	// Uzywany tylko, gdy AddMovementInput nie rusza pionka. Bufor z zapasem, zeby zly
	// rozmiar parametrow nie zapisal poza pamiecia.
	inline void MoveToPoint(AActor* Pawn, const FVector& Dest)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/AIModule.AIController.MoveToLocation");
		if (!Fn || !Pawn) return;
		auto Controller = ((APawn*)Pawn)->GetController();
		if (!Controller) return;

		alignas(16) unsigned char Buf[256] = {};
		size_t off = 0;
		std::memcpy(Buf + off, &Dest, sizeof(FVector)); off += sizeof(FVector);
		float Accept = 80.f;
		std::memcpy(Buf + off, &Accept, sizeof(float)); off += sizeof(float);
		Buf[off++] = 0; // bStopOnOverlap
		Buf[off++] = 0; // bUsePathfinding (prosta linia)
		Buf[off++] = 0; // bProjectDestinationToNavigation
		Buf[off++] = 0; // bCanStrafe
		off = (off + 7) & ~(size_t)7;
		off += 8;       // FilterClass = null
		Buf[off++] = 1; // bAllowPartialPath
		((AActor*)Controller)->ProcessEvent(Fn, Buf);
	}

	// Ruch w kierunku: zwykle AddMovementInput, a gdy ten nie dziala - MoveToLocation
	inline void MoveDir(Brain& b, const FVector& dir, float scale, float dt)
	{
		if (dir.X == 0 && dir.Y == 0) return;
		b.wantedMove = true;
		b.moveDir = dir;

		if (!b.useMoveTo) { AddMovementInput(b.Pawn, dir, scale); return; }

		b.moveToTimer -= dt;
		if (b.moveToTimer <= 0.f)
		{
			FVector pos = b.Pawn->GetActorLocation();
			FVector dest((float)(pos.X + dir.X * 800.f), (float)(pos.Y + dir.Y * 800.f), (float)pos.Z);
			MoveToPoint(b.Pawn, dest);
			b.moveToTimer = 0.4f;
		}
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

	// Na
		return Def && Def->GetName() == "WID_Athena_ButterCakeFruit";
	}
}

#include "klombo2.h"
// KONIEC PLIKU klombo.h
