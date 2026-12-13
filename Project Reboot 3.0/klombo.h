#pragma once

// klombo.h v8 (krotka wersja - ta sama logika, mniej komentarzy)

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

	inline float StuckSec = 1.2f;       // tyle bez postepu = "uderzyl w skale"
	inline float MinMovePerSec = 30.f;  // minimalny postep uznawany za ruch
	inline float ProbeDist = 120.f;     // co tyle drogi sprawdza nachylenie
	inline float MaxSlope = 0.65f;      // wysokosc/dystans; 0.65 = ok. 33 stopnie, mniej = ostrozniejszy
	inline float BackSec = 4.f;         // tyle sekund idzie do tylu po zawroceniu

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

	inline bool FakeAnim = true;
	inline float RearAngle = 40.f;      // o ile stopni staje na tylnych nogach
	inline float RearSec = 0.8f;        // czas podnoszenia sie
	inline float HoldSec = 0.3f;        // chwila w gorze
	inline float DropSec = 0.15f;       // opadanie = uderzenie
	inline float SlamRadius = 800.f;    // w tej odleglosci uderzenie trafia

	inline float WalkScale = 0.3f;      // zwykle chodzenie - wolne
	inline float SeekScale = 0.4f;      // marsz po jagode
	inline float ChaseScale = 1.0f;     // poscig za graczem - biegnie

	inline float AggroDamage = 4.f;     // kazdy strzal zabiera mu 1 HP, po 4 sie wkurza
	inline float SpitChance = 0.5f;     // szansa, ze po zjedzeniu cos wypluje (0.4 = 40%)
	inline float CalmRadius = 2000.f;   // jagoda tak blisko uspokaja go w trakcie poscigu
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

		float lastHealth = -1.f;
		AFortPawn* target = nullptr;
		float aggroTimer = 0.f;
		float attackCd = 0.f;
		float pauseTimer = 0.f;
		float lastShield = -1.f;
		bool damageSet = false;
		float damageTaken = 0.f;

		FVector anchor{};
		float probeTimer = 0.f;
		FVector moveDir{};
		FVector backDir{};
		float backTimer = 0.f;
		float sinceBack = 100.f;

		UObject* montage = nullptr;
		float slamTimer = -1.f;
		float tilt = 0.f;
		int chewStep = 0;
		float groundZ = 0.f;
		bool willSpit = false;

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

	inline void AddMovementInput(AActor* Pawn, const FVector& Dir, float Scale = 1.f)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Pawn.AddMovementInput");
		if (!Fn || !Pawn) return;

		struct { FVector WorldDirection; float ScaleValue; bool bForce; } Params{ Dir, Scale, true };
		Pawn->ProcessEvent(Fn, &Params);
	}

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
		Buf[off++] = 0;
		Buf[off++] = 0;
		Buf[off++] = 0;
		Buf[off++] = 0;
		off = (off + 7) & ~(size_t)7;
		off += 8;
		Buf[off++] = 1;
		((AActor*)Controller)->ProcessEvent(Fn, Buf);
	}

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

	inline bool EnsureController(Brain& b)
	{
		auto Pawn = (APawn*)b.Pawn;
		if (Pawn->GetController()) return true;
		if (b.controllerTried) return false;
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

	inline bool IsKlombo(AActor* Actor)
	{
		if (!Actor || !Actor->ClassPrivate) return false;
		auto Name = Actor->ClassPrivate->GetName();
		std::transform(Name.begin(), Name.end(), Name.begin(), ::tolower);
		return Name.find("buttercake") != std::string::npos || Name.find("klombo") != std::string::npos;
	}

	inline bool IsBerry(AFortPickup* Pickup)
	{
		auto Entry = Pickup->GetPrimaryPickupIte
