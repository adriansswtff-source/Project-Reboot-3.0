#pragma once

// klombo2.h - druga czesc klombo.h. Nie includuj recznie, robi to klombo.h.

namespace KlomboAI
{
	// ---------- animacja jedzenia ----------
	inline std::string Lower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(), ::tolower);
		return s;
	}

	// Raz wypisuje do logu wszystko od Klombo, co moze byc animacja albo atakiem
	inline void DumpKlomboAssets()
	{
		static bool Done = false;
		if (Done) return;
		Done = true;

		auto ObjectClass = FindObject<UClass>(L"/Script/CoreUObject.Object");
		int Count = 0;
		std::ofstream File("klombo_zasoby.txt"); // laduje w folderze gry (Binaries\\Win64)
		for (auto O : GetAllObjectsOfClass<UObject>(ObjectClass))
		{
			if (!O->ClassPrivate) continue;
			// najpierw tani filtr po klasie, bo sciezka kazdego obiektu trwalaby za dlugo
			auto Class = O->ClassPrivate->GetName();
			if (Class.find("Anim") == std::string::npos && Class.find("Ability") == std::string::npos
				&& Class.find("Morph") == std::string::npos && O->GetName().find("GA_") == std::string::npos) continue;

			auto Path = O->GetPathName();
			auto L = Lower(Path);
			if (L.find("buttercake") == std::string::npos && L.find("klombo") == std::string::npos) continue;

			LOG_INFO(LogDev, "[Klombo] zasob: {} | {}", Class, Path);
			File << Class << " | " << Path << std::endl;
			if (++Count >= 1000) break;
		}
		LOG_INFO(LogDev, "[Klombo] znalezionych zasobow: {}", Count);
	}

	// Montage Klombo o podanej nazwie, a gdy nazwa pusta - pierwszy pasujacy do slow kluczowych
	inline UObject* FindMontage(const std::string& Wanted, const std::vector<std::string>& Keys)
	{
		static std::vector<std::pair<std::string, UObject*>> Cache; // szukamy tylko raz
		std::string Id = Wanted + "|" + Keys.front();
		for (auto& c : Cache) if (c.first == Id) return c.second;

		auto MontageClass = FindObject<UClass>(L"/Script/Engine.AnimMontage");
		UObject* Found = nullptr;
		for (auto M : GetAllObjectsOfClass<UObject>(MontageClass))
		{
			auto Name = M->GetName();
			auto L = Lower(M->GetPathName());
			if (L.find("buttercake") == std::string::npos && L.find("klombo") == std::string::npos) continue;

			if (!Wanted.empty())
			{
				if (Name == Wanted) { Found = M; break; }
				continue;
			}

			auto N = Lower(Name);
			if (N.find("death") != std::string::npos) continue;
			for (auto& Key : Keys)
				if (!Found && N.find(Key) != std::string::npos) Found = M;
			if (Found) break;
		}
		Cache.push_back({ Id, Found });
		return Found;
	}

	// Zeby animacje widzieli gracze (a nie tylko serwer), wpisujemy montage do replikowanych
	// danych AbilitySystemComponent. SPRAWDZ: to najmniej pewna czesc.
	inline void ReplicateMontage(AActor* Pawn, UObject* Montage)
	{
		auto AscOffset = Pawn->GetOffset("AbilitySystemComponent", false);
		if (AscOffset == -1)
		{
			LOG_INFO(LogDev, "[Klombo] Brak AbilitySystemComponent - gracze nie zobacza animacji");
			return;
		}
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
		// nowy numer odtworzenia, zeby gracze zobaczyli tez powtorke tej samej animacji
		static auto RepId = FindOffsetStruct("/Script/GameplayAbilities.GameplayAbilityRepAnimMontage", "PlayInstanceId", false);
		if (RepId > 0 && Montage) (*(unsigned char*)(__int64(Asc) + RepOffset + RepId))++;
		Pawn->ForceNetUpdate();
	}

	inline void PlayAnim(Brain& b, UObject* Montage)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Character.PlayAnimMontage");
		if (!Fn || !Montage)
		{
			LOG_INFO(LogDev, "[Klombo] Brak animacji (montage) - zobacz linie [Klombo] zasob");
			return;
		}

		struct { UObject* AnimMontage; float InPlayRate; unsigned char StartSectionName[8]; float ReturnValue; }
			Params{ Montage, 1.f, {}, 0.f };
		b.Pawn->ProcessEvent(Fn, &Params);

		LOG_INFO(LogDev, "[Klombo] Animacja {}, dlugosc: {}", Montage->GetName(), Params.ReturnValue);
		if (Params.ReturnValue > 0.f)
		{
			b.montage = Montage;
			ReplicateMontage(b.Pawn, Montage);
		}
	}

	inline void StopAnim(Brain& b)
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

	// Przechyl calego ciala: dodatni = przod w gore (staje na tylnych nogach)
	inline void SetTilt(Brain& b, float Pitch)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Actor.K2_SetActorRotation");
		if (!Fn || (!FakeAnim && b.tilt == 0.f)) return;
		if (Pitch == 0.f && b.tilt == 0.f) return;

		FRotator rot = b.Pawn->GetActorRotation();
		rot.Pitch = Pitch;
		rot.Roll = 0.f;
		struct { FRotator NewRotation; bool bTeleportPhysics; bool ReturnValue; } Params{ rot, false, false };
		b.Pawn->ProcessEvent(Fn, &Params);
		b.Pawn->ForceNetUpdate();
		b.tilt = Pitch;
	}

	// Jagoda domyslnie nie wysyla graczom swojego ruchu - bez tego nie widac wciagania
	inline void EnablePullReplication(AActor* Berry)
	{
		static auto Fn = FindObject<UFunction>(L"/Script/Engine.Actor.SetReplicateMovement");
		Berry->FlushNetDormancy();
		if (Fn)
		{
			bool Value = true;
			Berry->ProcessEvent(Fn, &Value);
		}
		Berry->ForceNetUpdate();
	}

	// Animacja po dokladnej nazwie (probuje tez z "_M")
	inline void PlayNamed(Brain& b, const std::string& Name)
	{
		for (auto& Try : { Name, Name + "_M" })
		{
			auto O = FindObject<UObject>(Try, nullptr, ANY_PACKAGE);
			if (!O || !O->ClassPrivate) continue;
			if (O->ClassPrivate->GetName() == "AnimMontage") { PlayAnim(b, O); return; }
			LOG_INFO(LogDev, "[Klombo] {} to {}, a nie montage", Try, O->ClassPrivate->GetName());
		}
		LOG_INFO(LogDev, "[Klombo] Nie moge odtworzyc: {}", Name);
	}

	// Przedmiot wylatuje z dziury na grzbiecie i spada obok Klombo
	inline void SpitItem(Brain& b, const std::vector<std::string>& Names, int Ammo, float Angle)
	{
		UObject* Def = nullptr;
		for (auto& N : Names)
			if (!Def) Def = FindObject<UObject>(N, nullptr, ANY_PACKAGE);
		if (!Def)
		{
			LOG_INFO(LogDev, "[Klombo] Nie ma w pamieci przedmiotu: {}", Names.front());
			return;
		}

		FVector pos = b.Pawn->GetActorLocation();
		PickupCreateData Data;
		Data.ItemEntry = FFortItemEntry::MakeItemEntry((UFortItemDefinition*)Def, 1, Ammo);
		Data.SpawnLocation = FVector(pos.X, pos.Y, (float)(pos.Z + BlowholeUp));
		Data.bShouldFreeItemEntryWhenDeconstructed = true;

		auto Pickup = AFortPickup::SpawnPickup(Data);
		if (!Pickup) return;

		FVector Dest((float)(pos.X + std::cos(Angle) * SpitDistance),
		             (float)(pos.Y + std::sin(Angle) * SpitDistance), b.groundZ);
		EnablePullReplication(Pickup);
		Pickup->TossPickup(Dest, nullptr, 0, true, 0, 0);
		LOG_INFO(LogDev, "[Klombo] Wypluwam: {}", Def->GetName());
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
		StopAnim(b);
		SetTilt(b, 0.f);
		b.slamTimer = -1.f;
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
		DumpKlomboAssets();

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
						StopAnim(b);
						SetTilt(b, 0.f);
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
			PlayNamed(b, LuredAnim);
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
				EnablePullReplication(b.berry);
				b.groundZ = (float)bp.Z;
				PlayNamed(b, VacuumAnim);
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
			if (b.seekTimer >= LuredSec) // najpierw mina, potem idzie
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
			b.berry->ForceNetUpdate();

			if (t >= 1.f)
			{
				b.berry->K2_DestroyActor(); // zjedzona
				b.berry = nullptr;
				SetState(b, State::Chew);
				b.chewStep = 0;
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

			if (b.slamTimer >= 0.f) // staje na tylnych nogach i uderza o ziemie
			{
				b.slamTimer += dt;
				if (b.slamTimer < RearSec)
					SetTilt(b, RearAngle * (b.slamTimer / RearSec));
				else if (b.slamTimer < RearSec + HoldSec)
					SetTilt(b, RearAngle);
				else if (b.slamTimer < RearSec + HoldSec + DropSec)
					SetTilt(b, RearAngle * (1.f - (b.slamTimer - RearSec - HoldSec) / DropSec));
				else // lapy dotknely ziemi
				{
					SetTilt(b, 0.f);
					b.slamTimer = -1.f;
					if (d <= SlamRadius)
					{
						DamagePlayer(b.target, AttackDamage);
						b.aggroTimer = 0.f; // dopoki bije, nie odpuszcza
						LOG_INFO(LogDev, "[Klombo] Uderzenie o ziemie: -{} HP", (int)AttackDamage);
					}
					b.pauseTimer = HitPauseSec;
				}
				break;
			}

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
				StopAnim(b);
				b.slamTimer = 0.f;
				b.attackCd = AttackCooldown + RearSec + HoldSec + DropSec;
				PlayAnim(b, FindMontage(SlamMontageName, { "stomp", "slam", "pound", "smash", "rear" }));
			}
			break;
		}

		case State::Chew:
		{
			b.timer += dt;
			if (b.chewStep == 0) { PlayNamed(b, ToHappyAnim); b.chewStep = 1; }
			else if (b.chewStep == 1 && b.timer >= HappyAt) { PlayNamed(b, HappyAnim); b.chewStep = 2; }
			else if (b.chewStep == 2 && b.timer >= SneezeAt) { PlayNamed(b, SneezeAnim); b.chewStep = 3; }
			else if (b.chewStep == 3 && b.timer >= SpitAt)
			{
				float ang = RandRange(0.f, 6.2831853f);
				SpitItem(b, { "WID_WestSausage_Parallel_L_M" }, 20, ang); // rekawice Spider-Mana
				SpitItem(b, { "WID_Assault_RedDotAR_Athena_UR_TheFoundation",
				              "WID_Kcckevd_RedDotAR_Athena_UR_TheFoundation" }, 35, ang + 1.2f); // karabin Fundamenta
				b.chewStep = 4;
			}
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

		if (dt <= 0.f || dt > 1.f) return;
		Tick(dt);
	}
}
// KONIEC PLIKU klombo2.h
