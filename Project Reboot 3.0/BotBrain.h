// BotBrain.h — logika botów (C++17), niezależna od silnika.
// Zasady:
//  * Bot widzi 360°, ale NIE przez ściany (LOS trace) -> zauważa też kogoś za plecami.
//  * Celność: pierwszy strzał w danego przeciwnika chybia, kolejne trafiają.
//  * Skrzynie: widzi je przez ściany, idzie po najbliższą, po drodze skacze/niszczy przeszkody.
//  * Pełny ekwipunek -> nie szuka skrzyń. Skrzynia w burzy -> ignoruje ją.
//  * Po ataku: nie szuka skrzyń, NIE ucieka, stoi i strzela do atakującego.
//  * Bez walki i w burzy: biegnie w stronę bezpiecznej strefy.
//
// Wszystko co zależy od gry siedzi w IGameApi — tę klasę musisz zaimplementować
// pod swojego Reboota (funkcje silnika/SDK z Twojego forka dla buildu 19.30).

#pragma once
#include <cmath>
#include <cstdint>
#include <memory>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct Vec3 { float x = 0, y = 0, z = 0; };
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline float Dist(Vec3 a, Vec3 b) {
    Vec3 d = a - b;
    return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
}

using ActorId = uint64_t;
constexpr ActorId kNoActor = 0;

struct ObstacleHit {
    bool  hit = false;
    bool  destructible = false;  // budynek/drzewo/ściana do rozbicia kilofem
    float height = 0.f;          // wysokość przeszkody (cm)
};

// ---------------------------------------------------------------- adapter gry
struct IGameApi {
    virtual ~IGameApi() = default;
    virtual float Now() = 0;                                   // czas gry w sek.
    virtual bool  IsAlive(ActorId a) = 0;
    virtual Vec3  GetLocation(ActorId a) = 0;

    // gracze/boty w promieniu (bez `ignore`)
    virtual std::vector<ActorId> GetPlayersInRadius(Vec3 c, float r, ActorId ignore) = 0;
    virtual bool HasLineOfSight(ActorId from, ActorId to) = 0; // trace — ściany blokują

    virtual bool IsInventoryFull(ActorId bot) = 0;
    virtual std::vector<ActorId> GetChestsInRadius(Vec3 c, float r) = 0; // nieotwarte, bez LOS
    virtual void OpenChest(ActorId bot, ActorId chest) = 0;

    virtual bool  IsInStorm(Vec3 p) = 0;
    virtual Vec3  GetSafeZoneCenter() = 0;
    virtual float GetSafeZoneRadius() = 0;

    virtual ObstacleHit TraceForward(ActorId bot, float dist) = 0;
    virtual void MoveTo(ActorId bot, Vec3 target, bool sprint) = 0;
    virtual void Strafe(ActorId bot, int dir) = 0;             // -1 lewo, +1 prawo
    virtual void Jump(ActorId bot) = 0;
    virtual void EquipPickaxe(ActorId bot) = 0;
    virtual void SwingPickaxe(ActorId bot) = 0;

    // Strzał w cel z offsetem celowania w stopniach (0,0 = idealnie w cel).
    virtual void Fire(ActorId bot, ActorId target, float yawOffsetDeg, float pitchOffsetDeg) = 0;
};

// --------------------------------------------------------------------- config
struct BotConfig {
    float visionRange       = 8000.f;  // cm — jak daleko widzi wrogów (z LOS)
    float chestSeeRadius    = 6000.f;  // cm — skrzynie widzi przez ściany
    float chestOpenDist     = 200.f;
    float jumpableHeight    = 130.f;   // niższe przeszkody przeskakuje
    float preferredFightDist= 4000.f;  // dalej niż to -> podchodzi
    float lostTargetTime    = 4.f;     // po ilu s bez LOS gubi cel
    float attackedMemory    = 8.f;     // tyle s po ataku nie szuka skrzyń
    float firstShotMissMin  = 4.f;     // stopnie
    float firstShotMissMax  = 9.f;
};

// ---------------------------------------------------------------------- brain
class BotBrain {
public:
    BotBrain(ActorId self, IGameApi& api, uint32_t seed = std::random_device{}())
        : self_(self), api_(api), rng_(seed) {}

    ActorId Self() const { return self_; }

    // Wołaj ~10 razy na sekundę (nie co klatkę — przy 99 botach oszczędza CPU).
    void Tick() {
        if (!api_.IsAlive(self_)) return;
        now_ = api_.Now();
        pos_ = api_.GetLocation(self_);

        UpdateTarget();
        if (target_ != kNoActor) { Combat(); return; }       // walka ma priorytet

        if (api_.IsInStorm(pos_)) { GoToZone(true); return; } // w burzy -> do strefy
        if (TryLoot()) return;
        Roam();
    }

    // Podepnij pod zdarzenie "bot dostał obrażenia".
    void OnDamaged(ActorId instigator) {
        if (instigator == kNoActor || instigator == self_) return;
        lastAttacker_ = instigator;
        lastAttackedAt_ = api_.Now();
        lootBlockedUntil_ = lastAttackedAt_ + cfg.attackedMemory;
    }

    BotConfig cfg;

private:
    // ---- wybór celu
    void UpdateTarget() {
        // 1) ktoś nas zaatakował -> to jest cel (nawet bez LOS), nie uciekamy
        if (lastAttacker_ != kNoActor && now_ - lastAttackedAt_ < cfg.attackedMemory &&
            api_.IsAlive(lastAttacker_)) {
            SetTarget(lastAttacker_);
            return;
        }
        // 2) utrzymaj obecny cel dopóki żyje i nie zgubiliśmy go
        if (target_ != kNoActor) {
            if (!api_.IsAlive(target_) || now_ - lastSeenAt_ > cfg.lostTargetTime) {
                target_ = kNoActor;
            } else if (api_.HasLineOfSight(self_, target_)) {
                lastSeenAt_ = now_;
                lastKnownPos_ = api_.GetLocation(target_);
                return;
            } else {
                return; // chwilowo bez LOS — jeszcze go pamięta
            }
        }
        // 3) skan 360° — widzi tylko to, na co ma czystą linię (nie przez ściany)
        ActorId best = kNoActor;
        float bestD = cfg.visionRange;
        for (ActorId o : api_.GetPlayersInRadius(pos_, cfg.visionRange, self_)) {
            if (!api_.IsAlive(o)) continue;
            float d = Dist(pos_, api_.GetLocation(o));
            if (d < bestD && api_.HasLineOfSight(self_, o)) { best = o; bestD = d; }
        }
        if (best != kNoActor) SetTarget(best);
    }

    void SetTarget(ActorId t) {
        if (t != target_) { target_ = t; firstShotDone_ = false; }
        if (api_.IsAlive(t)) {
            lastKnownPos_ = api_.GetLocation(t);
            if (api_.HasLineOfSight(self_, t)) lastSeenAt_ = now_;
            else if (lastSeenAt_ == 0.f) lastSeenAt_ = now_;
        }
    }

    // ---- walka: stoi i strzela, nie ucieka (też w burzy)
    void Combat() {
        if (!api_.IsAlive(target_)) { target_ = kNoActor; return; }
        Vec3 tp = api_.GetLocation(target_);
        float d = Dist(pos_, tp);

        if (api_.HasLineOfSight(self_, target_)) {
            lastSeenAt_ = now_;
            lastKnownPos_ = tp;

            float yaw = 0.f, pitch = 0.f;
            if (!firstShotDone_) {               // pierwszy strzał chybia
                yaw   = RandSign() * Rand(cfg.firstShotMissMin, cfg.firstShotMissMax);
                pitch = RandSign() * Rand(1.f, 3.f);
                firstShotDone_ = true;
            }                                    // kolejne: idealnie w cel
            api_.Fire(self_, target_, yaw, pitch);

            if (d > cfg.preferredFightDist) api_.MoveTo(self_, tp, false);
            if (now_ >= nextStrafeSwitch_) {
                strafeDir_ = -strafeDir_;
                nextStrafeSwitch_ = now_ + Rand(0.6f, 1.6f);
            }
            api_.Strafe(self_, strafeDir_);
        } else {
            // bez LOS (np. ktoś strzela zza rogu) — idzie do ostatniej pozycji
            api_.MoveTo(self_, lastKnownPos_, true);
            HandleObstacle();
        }
    }

    // ---- skrzynie
    bool TryLoot() {
        if (now_ < lootBlockedUntil_) return false;       // niedawno zaatakowany
        if (api_.IsInventoryFull(self_)) return false;    // pełny ekwipunek

        ActorId best = kNoActor;
        Vec3 bestPos{};
        float bestD = 1e18f;
        for (ActorId c : api_.GetChestsInRadius(pos_, cfg.chestSeeRadius)) { // przez ściany
            if (visited_.count(c)) continue;
            Vec3 cp = api_.GetLocation(c);
            if (api_.IsInStorm(cp)) continue;             // skrzynia w burzy — pomija
            float d = Dist(pos_, cp);
            if (d < bestD) { best = c; bestPos = cp; bestD = d; }
        }
        if (best == kNoActor) return false;

        if (bestD <= cfg.chestOpenDist) {
            api_.OpenChest(self_, best);
            visited_.insert(best);
            return true;
        }
        api_.MoveTo(self_, bestPos, true);
        HandleObstacle();
        return true;
    }

    // ---- ruch do strefy / wędrowanie po strefie
    void GoToZone(bool sprint) {
        api_.MoveTo(self_, api_.GetSafeZoneCenter(), sprint);
        HandleObstacle();
    }

    void Roam() {
        Vec3 c = api_.GetSafeZoneCenter();
        float r = api_.GetSafeZoneRadius();
        if (now_ >= nextRoamPick_ || Dist(pos_, roamPos_) < 300.f) {
            float ang = Rand(0.f, 6.2831853f), rad = r * 0.7f * std::sqrt(Rand(0.f, 1.f));
            roamPos_ = {c.x + std::cos(ang) * rad, c.y + std::sin(ang) * rad, c.z};
            nextRoamPick_ = now_ + Rand(8.f, 15.f);
        }
        api_.MoveTo(self_, roamPos_, false);
        HandleObstacle();
    }

    // ---- przeszkody: niskie przeskakuje, rozwalalne niszczy kilofem
    void HandleObstacle() {
        ObstacleHit h = api_.TraceForward(self_, 150.f);
        if (!h.hit) return;
        if (h.height <= cfg.jumpableHeight) { api_.Jump(self_); return; }
        if (h.destructible) { api_.EquipPickaxe(self_); api_.SwingPickaxe(self_); return; }
        api_.Strafe(self_, strafeDir_);                   // nie do ruszenia — obchodzi
    }

    // ---- util
    float Rand(float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng_); }
    float RandSign() { return (rng_() & 1) ? 1.f : -1.f; }

    ActorId self_;
    IGameApi& api_;
    std::mt19937 rng_;

    float now_ = 0.f;
    Vec3 pos_{};
    ActorId target_ = kNoActor, lastAttacker_ = kNoActor;
    float lastSeenAt_ = 0.f, lastAttackedAt_ = -1e9f, lootBlockedUntil_ = 0.f;
    Vec3 lastKnownPos_{}, roamPos_{};
    float nextRoamPick_ = 0.f, nextStrafeSwitch_ = 0.f;
    int strafeDir_ = 1;
    bool firstShotDone_ = false;
    std::unordered_set<ActorId> visited_;
};

// ------------------------------------------------------------------- manager
// 99 botów, tick rozłożony w czasie (co ~100 ms każdy bot, ale nie wszystkie naraz).
class BotManager {
public:
    explicit BotManager(IGameApi& api) : api_(api) {}

    void Add(ActorId bot) {
        brains_[bot] = std::make_unique<BotBrain>(bot, api_, (uint32_t)bot * 2654435761u);
    }
    void Remove(ActorId bot) { brains_.erase(bot); }

    // wołaj co klatkę/tick serwera; dt w sek.
    void Tick(float dt) {
        accum_ += dt;
        if (accum_ < 0.1f) return;
        accum_ = 0.f;
        for (auto& [id, brain] : brains_) brain->Tick();
    }

    // podepnij pod hook obrażeń serwera
    void OnPlayerDamaged(ActorId victim, ActorId instigator) {
        auto it = brains_.find(victim);
        if (it != brains_.end()) it->second->OnDamaged(instigator);
    }

private:
    IGameApi& api_;
    std::unordered_map<ActorId, std::unique_ptr<BotBrain>> brains_;
    float accum_ = 0.f;
};

/* ----------------------------- użycie (przykład) -----------------------------
   MyRebootApi api;                    // Twoja implementacja IGameApi pod 19.30
   BotManager mgr(api);
   for (int i = 0; i < 99; ++i) mgr.Add(api.SpawnBot());   // spawn zależy od Twojego forka
   // w pętli serwera:        mgr.Tick(deltaSeconds);
   // w hooku obrażeń:        mgr.OnPlayerDamaged(victimId, instigatorId);
-------------------------------------------------------------------------------*/
