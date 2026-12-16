// wstawiany do namespace BotAI przez boty.h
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
		B.LandedAt = Now;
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

	static bool GetBus(FVector& Out)
	{
		auto State = Cast<AFortGameStateAthena>(GetWorld()->GetGameState());

		if (!State)
			return false;

		AActor* Bus = nullptr;
		static auto AircraftsOffset = State->GetOffset("Aircrafts", false);

		if (AircraftsOffset == -1)
		{
			static auto AircraftOffset = State->GetOffset("Aircraft");
			Bus = State->Get<AActor*>(AircraftOffset);
		}
		else
		{
			auto Aircrafts = State->GetPtr<TArray<AActor*>>(AircraftsOffset);
			Bus = Aircrafts->Num() > 0 ? Aircrafts->at(0) : nullptr;
		}

		if (!Bus)
			return false;

		Out = Bus->GetActorLocation();
		return true;
	}

	static void ZeroVelocity(APawn* Pawn)
	{
		static auto MovementOffset = Pawn->GetOffset("CharacterMovement");
		auto Movement = Pawn->Get<UObject*>(MovementOffset);

		if (!Movement)
			return;

		static auto VelocityOffset = Movement->GetOffset("Velocity");
		Movement->Get<FVector>(VelocityOffset) = FVector(0, 0, 0);
	}

	static ABuildingContainer* NearestChest(const FVector& Pos, const Zone& Z)
	{
		ABuildingContainer* Best = nullptr;
		float BestDistance = 1e9f;

		for (auto& Chest : Chests)
		{
			float Distance = Dist2D(Pos, Chest.Location);

			if (Distance >= BestDistance || !InZone(Z, Chest.Location, 0.95f))
				continue;

			auto Actor = (ABuildingContainer*)Chest.Actor.Get();

			if (!Actor || Actor->IsAlreadySearched())
				continue;

			Best = Actor;
			BestDistance = Distance;
		}

		return Best;
	}

	// brak obrazen w locie i krotko po ladowaniu (upadek nie zabija)
	static void SetGod(AFortPawn* Pawn, bool bGod)
	{
		static auto Offset = Pawn->GetOffset("bCanBeDamaged", false);

		if (Offset == -1)
			return;

		static auto Mask = GetFieldMask(Pawn->GetProperty("bCanBeDamaged"));
		Pawn->SetBitfieldValue(Offset, Mask, !bGod);
	}

	static void Protect(Bot& B, AFortPawn* Pawn, float Now)
	{
		bool bGod = !B.bDeployed || Now - B.LandedAt < 4.f;

		if (!bGod && !B.bWasGod)
			return;

		B.bWasGod = bGod;
		SetGod(Pawn, bGod);

		if (bGod && Pawn->GetHealth() < 100.f)
			Pawn->SetHealth(100);
	}

	static void Died(Bot& B, AFortPawn* Pawn, float Now)
	{
		LOG_INFO(LogDev, "[BotAI] bot zginal: po ladowaniu {}s, lecial={}, Z={}", Now - B.LandedAt, B.bJumped, Pawn ? (float)Pawn->GetActorLocation().Z : 0.f);
		B.Controller.Set(nullptr);
	}

	static void Land(Bot& B, AFortPawn* Pawn, const FVector& Location, float Now)
	{
		Pawn->SetMaxHealth(100);
		Pawn->SetHealth(100);
		ZeroVelocity(Pawn);

		B.bDeployed = true;
		B.LandedAt = Now;
		B.LastHealth = -1.f;
		B.LastAttacked = -100.f;
		B.Target.Set(nullptr);
		B.Chest.Set(B.GlideChest);
		B.ChestSince = Now;
		B.bHasWander = false;
		B.bEngaging = false;
		B.bMoving = false;
		B.Orient = -1;
		B.LastPos = Location;
		B.NextThink = Now + 0.5f;
	}

	// Jedzie busem, w losnym momencie wyskakuje i leci do najblizszej skrzynki
	static void Ride(Bot& B, AController* Controller, const Zone& Z, float Now, bool bBusOver)
	{
		auto Pawn = (AFortPawn*)Controller->GetPawn();

		if (!Pawn || Pawn->IsActorBeingDestroyed())
		{
			Deploy(B, Controller, Z, Now);
			return;
		}

		Protect(B, Pawn, Now);

		if (RandomSpawn)
		{
			Land(B, Pawn, Pawn->GetActorLocation(), Now);
			return;
		}

		FVector Bus;
		bool bHaveBus = GetBus(Bus);

		if (!B.bJumped)
		{
			if (B.JumpAt < 0.f)
				B.JumpAt = Now + 1.f + (rand() % 2200) * 0.01f;

			if (Now >= B.JumpAt || !bHaveBus || bBusOver)
			{
				B.bJumped = true;
				B.LastGlide = Now;
			}
			else
			{
				Pawn->TeleportTo(Bus, FRotator{});
				ZeroVelocity(Pawn);
				return;
			}
		}

		FVector Pos = Pawn->GetActorLocation();

		if (!B.bHasGlide)
		{
			auto Chest = NearestChest(Pos, Z);

			if (Chest)
			{
				B.GlideTarget = Chest->GetActorLocation();
				B.GlideTarget.Z += 150;
				B.GlideChest = Chest;
			}
			else
			{
				B.GlideTarget = PickDropLocation(Z);
				B.GlideChest = nullptr;
			}

			B.bHasGlide = true;
		}

		float dt = Now - B.LastGlide;
		B.LastGlide = Now;

		if (dt <= 0.f || dt > 0.5f)
			dt = 0.05f;

		float dx = (float)(B.GlideTarget.X - Pos.X);
		float dy = (float)(B.GlideTarget.Y - Pos.Y);
		float dz = (float)(B.GlideTarget.Z - Pos.Z);
		float Dist = std::sqrt(dx * dx + dy * dy + dz * dz);
		float Step = GlideSpeed * dt;

		if (Dist <= Step + 30.f)
		{
			Pawn->TeleportTo(B.GlideTarget, FRotator{});
			Land(B, Pawn, B.GlideTarget, Now);
			return;
		}

		FVector Next(Pos.X + dx / Dist * Step, Pos.Y + dy / Dist * Step, Pos.Z + dz / Dist * Step);
		Pawn->TeleportTo(Next, FRot
