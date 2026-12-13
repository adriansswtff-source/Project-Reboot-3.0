#pragma once

// klombo3.h - test prawdziwego AI. Includuje go klombo2.h.

namespace KlomboAI
{
	// true  = chodzeniem zajmuje sie tylko gra; jak nie ruszy, stoi
	// false = stare chodzenie z naszego kodu
	inline bool UseGameAI = true;

	inline void Steer(Brain& b, const FVector& dir, float scale, float dt)
	{
		if (!UseGameAI) MoveDir(b, dir, scale, dt);
	}

	inline void Face(AActor* Pawn, const FVector& Dir)
	{
		if (!UseGameAI) FaceDirection(Pawn, Dir);
	}

	// drzewo zachowan Klombo sposrod zaladowanych
	inline UObject* FindKlomboTree()
	{
		auto TreeClass = FindObject<UClass>(L"/Script/AIModule.BehaviorTree");
		UObject* Found = nullptr;
		for (auto T : GetAllObjectsOfClass<UObject>(TreeClass))
		{
			auto Path = T->GetPathName();
			std::string L = Path;
			std::transform(L.begin(), L.end(), L.begin(), ::tolower);
			if (L.find("buttercake") == std::string::npos && L.find("klombo") == std::string::npos) continue;
			LOG_INFO(LogDev, "[Klombo] drzewo zachowan: {}", Path);
			if (!Found) Found = T;
		}
		return Found;
	}

	struct GameAI
	{
		AActor* Pawn;
		FVector start;
		float timer;
		bool reported;
	};
	inline std::vector<GameAI> GameAIs;

	// uruchamia drzewo raz, a po 20 s pisze, czy Klombo sam sie ruszyl
	inline void TickGameAI(Brain& b, float dt)
	{
		if (!UseGameAI) return;

		for (auto& g : GameAIs)
		{
			if (g.Pawn != b.Pawn) continue;
			if (g.reported) return;
			g.timer += dt;
			if (g.timer < 20.f) return;
			g.reported = true;
			int Moved = (int)Dist2D(g.start, b.Pawn->GetActorLocation());
			LOG_INFO(LogDev, "[Klombo] TEST AI: przez 20 s przesunal sie o {} (100 = 1 m)", Moved);
			return;
		}

		auto Controller = ((APawn*)b.Pawn)->GetController();
		if (!Controller) return;
		GameAIs.push_back({ b.Pawn, b.Pawn->GetActorLocation(), 0.f, false });

		auto NavOffset = GetWorld()->GetOffset("NavigationSystem", false);
		bool HasNav = NavOffset != -1 && GetWorld()->Get<UObject*>(NavOffset);
		LOG_INFO(LogDev, "[Klombo] TEST AI: kontroler {}, system nawigacji: {}",
			Controller->ClassPrivate->GetName(), HasNav ? "jest" : "BRAK");

		static auto Fn = FindObject<UFunction>(L"/Script/AIModule.AIController.RunBehaviorTree");
		auto Tree = FindKlomboTree();
		if (!Fn || !Tree)
		{
			LOG_INFO(LogDev, "[Klombo] TEST AI: brak drzewa zachowan Klombo w pamieci");
			return;
		}

		struct { UObject* Tree; bool Result; } Params{ Tree, false };
		((AActor*)Controller)->ProcessEvent(Fn, &Params);
		LOG_INFO(LogDev, "[Klombo] TEST AI: drzewo {}", Params.Result ? "uruchomione" : "NIE uruchomilo sie");
	}
}
// KONIEC PLIKU klombo3.h
