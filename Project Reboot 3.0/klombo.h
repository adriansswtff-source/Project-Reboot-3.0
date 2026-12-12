#pragma once

// klombo.h v5 - AI Klombo dla Project Reboot 3.0 (S19.30). Header-only.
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
	inline float PullSec = 1.5f;        // czas wciagania jagody do pyska
	inline float ChewSec = 3.f;         // pauza po zjedzeniu
	inline float SeekTimeoutSec = 25.f; // po tylu sekundach rezygnuje z jednej jagody

	// skaly i stromizny
	inline float StuckSec = 1.2f;       // tyle bez postepu = "uderzyl w skale"
	inline float MinMovePerSec = 30.f;  // minimalny postep uznawany za ruch
	inline float ProbeDist = 120.f;     // co tyle drogi sprawdza nachylenie
	inline float MaxSlope = 0.65f;      // wysokosc/dystans; 0.65 = ok. 33 stopnie, mniej = ostrozniejszy
	inline float BackSec = 4.f;         // tyle sekund idzie do tylu po zawroceniu

	// animacja jedzenia: puste = sam szuka montage Klombo ze slowem eat/consume/feed.
	// Jak wybierze zla, wpisz tu nazwe z logu "[Klombo] montage: ..."
	inline std::string EatMontageName = "";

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

	// ---------- animacja jedzenia ----------
	inline std::string Lower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(), ::tolower);
		return s;
	}

	// Szuka wsrod zaladowanych montage tych od Klombo; loguje wszystkie, zeby dalo sie wybrac recznie
	inline UObject* FindEatMontage()
	{
		static UObject* Found = nullptr;
		static bool Searched = false;
		if (Searched) return Found;
		Searched = true;

		auto MontageClass = FindObject<UClass>(L"/Script/Engine.AnimMontage");
		for (auto M : GetAllObjectsOfClass<UObject>(MontageClass))
		{
			auto Name = M->GetName();
			auto L = Lower(Name);
			if (L.find("buttercake") == std::string::npos && L.find("butter_cake") == std::string::npos
				&& L.find("klombo") == std::string::npos) continue;

			LOG_INFO(LogDev, "[Klombo] montage: {}", Name);
			if (!EatMontageName.empty())
			{
				if (Name == EatMontageName) Found = M;
			}
			else if (!Found && (L.find("eat") != std::string::npos || L.find("consume") != std::string::npos
				|| L.find("feed") != std::string::npos) && L.find("death") == std::string::npos)
				Found = M;
		}

		if (Found)
		{
			LOG_INFO(LogDev, "[Klombo] Animacja jedzenia: {}", Found->GetName());
		}
		else
		{
			LOG_INFO(LogDev, "[Klombo] Nie znalazlem animacji jedzenia - zobacz liste montage wyzej");
		}
		return Found;
	}

	// Zeby animacje widzieli gracze (a nie tylko serwer), wpisujemy montage do replikowanych
	// danych AbilitySystemComponent. SPRAWDZ: to najmniej pewna czesc.
	inline void ReplicateMontage(AActor* Pawn, UObject* Montage)
	{
		auto AscOffset = Pawn->GetOffset("AbilitySystemComponent", false);
		if (AscOffset == -1) return;
		auto Asc = Pawn->Get<UObject*>(AscOffset);
		if (!Asc) return;

		auto RepOffset = Asc->GetOffset("RepAnimMontageInfo", false);
		auto LocalOffset = Asc->GetOffset("LocalAnimMontageInfo", false);
		static auto RepMontage = FindOffsetStruct("/Script/GameplayAbilities.GameplayAbilityRepAnimMontage", "AnimMontage", false);
		static auto RepRate = FindOffsetStruct("/Script/GameplayAbilities.GameplayAbilityRepAnimMontage", "PlayRate", false);
		static auto LocalMontage = FindOffsetStruct("/Script/GameplayAbilities.GameplayAbilityLocalAnimMontage", "AnimMontage", false);
		static auto RepStruct = FindObject<UObject>(L"/Script/GameplayAbilities.GameplayAbilityRepAnimMontage");
		static auto LocalStruct = FindObject<UObject>(L"/Script/GameplayAbilities.GameplayAbilityLocalAnimMontage");
		if (!RepStruct || !LocalStruct || RepOffset == -1 || LocalOffset == -1 || RepMontage < 0 || LocalMontage < 0)
		{
			LOG_INFO(LogDev, "[Klombo] Brak danych replikacji montage - gracze moga nie widziec animacji");
			return;
		}

		*(UObject**)(__int64(Asc) + LocalOffset + LocalMontage) = Montage;
		*(UObject**)(__int64(Asc) + RepOffset + RepMontage) = Montage;
		if (RepRate >= 0) *(float*)(__int64(Asc) + RepOffset + RepRate) = 1.f;
		Pawn->ForceNetUpdate();
	}

	inline void PlayEatAnim(Brain& b)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Character.PlayAnimMontage");
		auto Montage = FindEatMontage();
		if (!Fn || !Montage) return;

		struct { UObject* AnimMontage; float InPlayRate; unsigned char StartSectionName[8]; float ReturnValue; }
			Params{ Montage, 1.f, {}, 0.f };
		b.Pawn->ProcessEvent(Fn, &Params);

		LOG_INFO(LogDev, "[Klombo] Animacja jedzenia, dlugosc: {}", Params.ReturnValue);
		if (Params.ReturnValue > 0.f)
		{
			b.montage = Montage;
			ReplicateMontage(b.Pawn, Montage);
		}
	}

	inline void StopEatAnim(Brain& b)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Character.StopAnimMontage");
		if (!b.montage) return;
		if (Fn)
		{
			auto Montage = b.montage;
			b.Pawn->ProcessEvent(Fn, &Montage);
		}
		ReplicateMontage(b.Pawn, nullptr);
		b.montage = nullptr;
	}

	inline void DamagePlayer(AFortPawn* P, float Amount)
	{
		float remaining = Amount;
		if (DamageShieldFirst)
		{
			float sh = P->GetShield();
			float take = (std::min)(sh, remaining);
			if (take > 0.f) { P->SetShield(sh - take); remaining -= take; }
		}
		if (remaining > 0.f)
		{
			// zostawiamy minimum 1 HP: SetHealth(0) nie uruchamia normalnej smierci gracza
			P->SetHealth((std::max)(P->GetHealth() - remaining, 1.f));
		}
	}

	inline AFortPawn* NearestPlayer(const std::vector<AFortPawn*>& Players, const FVector& pos, float maxDist)
	{
		AFortPawn* best = nullptr;
		float bd = maxDist;
		for (auto P : Players)
		{
			float d = Dist2D(pos, P->GetActorLocation());
			if (d < bd) { bd = d; best = P; }
		}
		return best;
	}

	inline void SetState(Brain& b, State s)
	{
		b.state = s;
		b.timer = 0.f;
		b.probeTimer = 0.f;
		b.anchor = b.Pawn->GetActorLocation();
	}

	inline void StartWalk(Brain& b)
	{
		StopEatAnim(b);
		b.backTimer = 0.f;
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
	inline void TickBrain(Brain& b, float dt, const std::vector<AFortPickup*>& Berries, const std::vector<AFortPawn*>& Players)
	{
		if (!b.Pawn || b.Pawn->IsActorBeingDestroyed()) return;
		EnsureController(b);

		if (!b.damageSet) // Klombo musi dac sie ranic, zeby wykryc trafienie
		{
			b.damageSet = true;
			bool was = b.Pawn->CanBeDamaged();
			b.Pawn->SetCanBeDamaged(true);
			LOG_INFO(LogDev, "[Klombo] CanBeDamaged bylo: {}", was);
		}

		FVector pos = b.Pawn->GetActorLocation();

		// trafiony? (HP Klombo spadlo od ostatniego ticka) -> goni najblizszego gracza
		{
			float hp = ((AFortPawn*)b.Pawn)->GetHealth();
			float sh = ((AFortPawn*)b.Pawn)->GetShield();
			if (b.lastHealth < 0.f)
				LOG_INFO(LogDev, "[Klombo] HP Klombo: {}", hp);
			float dmg = 0.f;
			if (b.lastHealth >= 0.f && hp < b.lastHealth) dmg += b.lastHealth - hp;
			if (b.lastShield >= 0.f && sh < b.lastShield) dmg += b.lastShield - sh;

			if (dmg > 0.01f && hp > 0.f)
			{
				if (b.state == State::Chase)
					b.aggroTimer = 0.f; // dalej go bijesz - nie odpuszcza
				else
				{
					b.damageTaken += dmg;
					LOG_INFO(LogDev, "[Klombo] Dostal {} obrazen, razem {}/{}", dmg, b.damageTaken, AggroDamage);
					auto T = b.damageTaken >= AggroDamage - 0.01f ? NearestPlayer(Players, pos, LoseRange) : nullptr;
					if (T)
					{
						StopEatAnim(b);
						b.damageTaken = 0.f;
						b.target = T;
						b.berry = nullptr;
						b.aggroTimer = 0.f;
						b.attackCd = 0.f;
						b.pauseTimer = 0.f;
						b.backTimer = 0.f;
						SetState(b, State::Chase);
						LOG_INFO(LogDev, "[Klombo] Wkurzony! Gonie gracza");
					}
				}
			}
			b.lastHealth = hp;
			b.lastShield = sh;
		}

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
		if ((b.state == State::Walk || b.state == State::Rest) && Nearest && b.backTimer <= 0.f)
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

		b.sinceBack += dt;
		if (b.backTimer > 0.f) // zawraca po uderzeniu w skale
		{
			b.backTimer -= dt;
			FaceDirection(b.Pawn, b.backDir);
			MoveDir(b, b.backDir, b.state == State::Chase ? ChaseScale : WalkScale, dt);
		}
		else switch (b.state)
		{
		case State::Walk:
		{
			b.timer += dt;
			FaceDirection(b.Pawn, b.dir);
			MoveDir(b, b.dir, WalkScale, dt);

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

			if (d <= std::sqrt(HeadForward * HeadForward + HeadSide * HeadSide) + EatSlack)
			{
				b.pullStart = bp;
				SetState(b, State::Pull);
				FaceDirection(b.Pawn, Dir2D(pos, bp));
				PlayEatAnim(b);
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
			MoveDir(b, dir, SeekScale, dt);
			break;
		}

		case State::Pull:
		{
			if (!BerryStillThere(b.berry)) { b.berry = nullptr; StartWalk(b); break; }

			b.timer += dt;
			float t = (std::min)(b.timer / PullSec, 1.f);

			// punkt obok glowy: przed Klombo, z boku i w gore
			FVector fwd = b.Pawn->GetActorForwardVector();
			FVector right = b.Pawn->GetActorRightVector();
			FVector mouth((float)(pos.X + fwd.X * HeadForward + right.X * HeadSide),
			              (float)(pos.Y + fwd.Y * HeadForward + right.Y * HeadSide),
			              (float)(pos.Z + HeadUp));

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

		case State::Chase:
		{
			if (!b.target || std::find(Players.begin(), Players.end(), b.target) == Players.end())
			{
				b.target = nullptr;
				StartWalk(b);
				break;
			}

			b.aggroTimer += dt;
			b.attackCd -= dt;
			FVector tp = b.target->GetActorLocation();
			float d = Dist2D(pos, tp);

			if (d > LoseRange || b.aggroTimer > AggroSec)
			{
				b.target = nullptr;
				StartWalk(b);
				LOG_INFO(LogDev, "[Klombo] Odpuszczam poscig");
				break;
			}

			FVector dir = Dir2D(pos, tp);
			FaceDirection(b.Pawn, dir);

			if (b.pauseTimer > 0.f)
			{
				b.pauseTimer -= dt; // po ciosie chwile stoi, potem goni dalej
			}
			else if (d > AttackRange)
			{
				MoveDir(b, dir, ChaseScale, dt); // biegnie
			}
			else if (b.attackCd <= 0.f)
			{
				DamagePlayer(b.target, AttackDamage);
				b.attackCd = AttackCooldown;
				b.pauseTimer = HitPauseSec;
				b.aggroTimer = 0.f; // dopoki bije, nie odpuszcza
				LOG_INFO(LogDev, "[Klombo] Uderzenie: -{} HP", (int)AttackDamage);
			}
			break;
		}

		case State::Chew:
		{
			b.timer += dt; // stoi i "przezuwa"
			if (b.timer >= ChewSec) StartWalk(b); // StartWalk konczy tez animacje
			break;
		}
		}

		// skala albo stromizna? -> zawroc
		if (!b.wantedMove)
		{
			b.anchor = pos;
			b.probeTimer = 0.f;
		}
		else
		{
			b.probeTimer += dt;
			float dist = Dist2D(pos, b.anchor);
			bool blocked = b.probeTimer >= StuckSec && dist < MinMovePerSec * StuckSec;
			bool steep = false;
			if (dist >= ProbeDist)
			{
				// podczas cofania nie patrzymy na nachylenie, inaczej krecilby sie w kolko
				steep = b.backTimer <= 0.f && std::fabs((float)(pos.Z - b.anchor.Z)) / dist > MaxSlope;
				b.anchor = pos;
				b.probeTimer = 0.f;
			}

			// przy samym graczu to nie skala, tylko gracz
			if (b.state == State::Chase && b.target && Dist2D(pos, b.target->GetActorLocation()) < HeadForward + 300.f)
				blocked = steep = false;

			if (blocked || steep)
			{
				// drugi raz w krotkim czasie = utknal w rogu, wtedy losowy kierunek
				b.backDir = b.sinceBack < BackSec + 3.f ? RandomDir()
					: FVector((float)-b.moveDir.X, (float)-b.moveDir.Y, 0);
				b.backTimer = BackSec;
				b.sinceBack = 0.f;
				b.anchor = pos;
				b.probeTimer = 0.f;

				if (b.state == State::Seek) // tej jagody nie da sie dosiegnac
				{
					b.ignored.push_back(b.berry);
					b.berry = nullptr;
					SetState(b, State::Walk);
				}
				if (b.state == State::Walk) b.dir = b.backDir;
				LOG_INFO(LogDev, "[Klombo] {} - zawracam", blocked ? "Skala" : "Stromo");
			}
		}

		// chcielismy sie ruszac, a pionek stoi? -> przelacz na awaryjny ruch
		if (b.wantedMove)
		{
			b.moveWanted += dt;
			b.moveAccum += Dist2D(pos, b.lastPos);
			if (b.moveWanted >= MoveFallbackSec)
			{
				if (b.moveAccum < 40.f && !b.useMoveTo)
				{
					b.useMoveTo = true;
					LOG_INFO(LogDev, "[Klombo] AddMovementInput nie rusza pionka - przelaczam na MoveToLocation");
				}
				b.moveWanted = 0.f;
				b.moveAccum = 0.f;
			}
		}
		b.wantedMove = false;

		// log diagnostyczny co kilka sekund
		b.diagTimer += dt;
		if (b.diagTimer >= DiagIntervalSec)
		{
			b.diagTimer = 0.f;
			static const char* Names[] = { "Walk", "Rest", "Seek", "Pull", "Chew", "Chase" };
			auto NP = NearestPlayer(Players, pos, 1e9f);
			LOG_INFO(LogDev, "[Klombo] stan={} HP={} tarcza={} kontroler={} moveTo={} jagod={} graczy={} dystans_gracza={}",
				Names[(int)b.state], b.lastHealth, b.lastShield, (bool)((APawn*)b.Pawn)->GetController(),
				b.useMoveTo, Berries.size(), Players.size(), NP ? (int)Dist2D(pos, NP->GetActorLocation()) : -1);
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
		std::vector<std::string> OtherNames;
		auto Pickups = UGameplayStatics::GetAllActorsOfClass(GetWorld(), PickupClass);
		for (int i = 0; i < Pickups.Num(); i++)
		{
			auto Pk = (AFortPickup*)Pickups.at(i);
			if (Pk && !Pk->IsActorBeingDestroyed())
			{
				if (IsBerry(Pk)) Berries.push_back(Pk);
				else if (OtherNames.size() < 6)
				{
					auto E = Pk->GetPrimaryPickupItemEntry();
					auto D = E ? E->GetItemDefinition() : nullptr;
					if (D) OtherNames.push_back(D->GetName());
				}
			}
		}
		int PickupCount = Pickups.Num();
		Pickups.Free();

		static float PickupDiagTimer = 0.f;
		PickupDiagTimer += dt;
		if (PickupDiagTimer >= DiagIntervalSec)
		{
			PickupDiagTimer = 0.f;
			LOG_INFO(LogDev, "[Klombo] pickupow na mapie: {}, Klomberry: {}", PickupCount, Berries.size());
			if (Berries.empty())
				for (auto& n : OtherNames) LOG_INFO(LogDev, "[Klombo]   pickup: {}", n);
		}

		// zywi gracze (do poscigu)
		std::vector<AFortPawn*> Players;
		auto PlayerPawns = UGameplayStatics::GetAllActorsOfClass(GetWorld(), AFortPlayerPawn::StaticClass());
		for (int i = 0; i < PlayerPawns.Num(); i++)
		{
			auto PP = (AFortPawn*)PlayerPawns.at(i);
			if (PP && !PP->IsActorBeingDestroyed() && PP->GetHealth() > 0.f) Players.push_back(PP);
		}
		PlayerPawns.Free();

		for (auto& b : Brains) TickBrain(b, dt, Berries, Players);
	}

	// wywolywane z TickFlushHook
	inline void OnServerTick()
	{
		using clock = std::chrono::steady_clock;
		static auto Last = clock::now();
		auto Now = clock::now();
		float dt = std::chrono::duration<float>(Now - Last).count();
		Last = Now;

		if (dt <= 0.f || dt > 1.f) ret
		if (dt <= 0.f || dt > 1.f) return;
		Tick(dt);
	}
}
