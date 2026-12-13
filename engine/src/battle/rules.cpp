#include "battle/rules.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>

namespace cr2 {

namespace {

// BtlCalc::DamageResist: a fighter's resistance value (1 weak, 2 resists) as a factor
float resistFactor(int v) { return v == 1 ? 1.25f : v == 2 ? 0.75f : 1.0f; }

// BtlCalc::CheckResult's steps (Hit, Critical): the first threshold the difference doesn't pass
int step(int diff) {
    static const int kThresholds[5] = {-101, -50, -1, 49, 100};
    int i = 0;
    while (i < 5 && kThresholds[i] < diff) ++i;
    return i;
}

} // namespace

BattleRules::BattleRules(const BattleData& data, uint32_t seed) : data_(data) {
    if (seed) rand_.seed48(seed);
}

namespace {

// Cr3UtilCheck3on3Peace: kinds a, b, c against a combination's x, y, z (z 0: any third)
bool threeOnThree(int a, int b, int c, int x, int y, int z) {
    if (a == x) {
        if (b != y) {
            if (b != z && z != 0) return false;
            return y == c;
        }
        return c == z || z == 0;
    }
    if (a == y) {
        if (b == x) return c == z || z == 0;
        if (b != z && z != 0) return false;
    } else {
        if (a != z && z != 0) return false;
        if (b == x) return y == c;
        if (b != y) return false;
    }
    return x == c;
}

int calcValue(int v, int percent) { return percent * v / 100 + v; } // (BtlCalcValue)

} // namespace

int BattleRules::sopiaCombo(const BattleData& data, const int* equip, const short* items) {
    // (the table at 0x534bb8: {the item it needs, the auto skill, three kinds} x 8)
    static const unsigned char kCombos[8][5] = {{53, 75, 4, 4, 4}, {54, 76, 1, 1, 1}, {57, 79, 3, 3, 3}, {58, 80, 2, 2, 2},
                                                {51, 73, 1, 1, 0}, {52, 74, 4, 4, 0}, {55, 77, 2, 2, 0}, {56, 78, 3, 3, 0}};
    int kinds[3] = {0, 0, 0}, n = 0;
    for (int k = 5; k < 8; ++k)
        if (equip[k] > 0) {
            const BattleData::Sopia* so = data.sopia(equip[k]);
            if (!so) return -1;
            kinds[n++] = so->kind;
        }
    if (n < 2) return -1;
    for (const auto& c : kCombos)
        if (items && items[c[0]] > 0 && threeOnThree(kinds[0], kinds[1], kinds[2], c[2], c[3], c[4])) return c[1];
    return -1;
}

BattleRules::PlayerStats BattleRules::playerStats(const BattleData& data, int id, int level, const int* equip, const signed char* sopiaLevel,
                                                  const short* seed, const short* items, const int* bonus) {
    PlayerStats st;
    const BattleData::Character* c = data.character(id);
    if (!c) return st;
    int eq[8];
    for (int e = 0; e < 8; ++e) eq[e] = equip ? equip[e] : c->equip[e];
    st.maxHp = std::clamp(c->hp + c->hpGrowth * level * 50 / 100, 1, 99999);
    st.maxMp = std::clamp(c->mp + c->mpGrowth * level * 5 / 100, 0, 9999);
    for (int n = 0; n < 5; ++n) st.param[n] = std::clamp(c->param[n] + c->paramGrowth[n] * level * 5 / 100, 0, 9999) + (seed ? seed[n] : 0);
    const int past = std::max(level - 20, 0); // (Cr3UpdatePlayerBonusData: with none given, this level's alone)
    st.maxHp += bonus ? bonus[0] : std::min(past * 10, 99999), st.maxMp += bonus ? bonus[1] : std::min(past, 9999);
    for (int n = 0; n < 5; ++n) st.param[n] += bonus ? bonus[2 + n] : std::min(past, 9999);
    for (int e = 0; e < 3; ++e)
        if (const BattleData::Item* it = eq[e] > 0 ? data.item(eq[e]) : nullptr) {
            st.maxHp += it->hp, st.maxMp += it->mp;
            for (int n = 0; n < 5; ++n) st.param[n] += it->param[n];
        }
    auto apply = [&](const BattleData::AutoSkill& a) {
        st.maxHp = calcValue(st.maxHp, a.rate[0]), st.maxMp = calcValue(st.maxMp, a.rate[1]);
        for (int n = 0; n < 5; ++n) st.param[n] = calcValue(st.param[n], a.rate[2 + n]);
    };
    for (int k = 3; k < 8; ++k) { // (each sopia: its skills' percent added up, up to its level)
        const BattleData::Sopia* so = eq[k] > 0 ? data.sopia(eq[k]) : nullptr;
        if (!so) continue;
        const int lv = sopiaLevel && eq[k] < 32 ? sopiaLevel[eq[k]] : so->startLevel;
        BattleData::AutoSkill sum;
        for (int s = 0; s < lv && s < 5; ++s)
            if (const BattleData::AutoSkill* a = so->skills[s] > 0 ? data.autoSkill(so->skills[s]) : nullptr)
                for (int r = 0; r < 7; ++r) sum.rate[r] += a->rate[r];
        apply(sum);
    }
    if (const int combo = sopiaCombo(data, eq, items); combo > 0)
        if (const BattleData::AutoSkill* a = data.autoSkill(combo)) apply(*a);
    st.maxHp = std::clamp(st.maxHp, 1, 99999), st.maxMp = std::clamp(st.maxMp, 0, 9999);
    for (int& p : st.param) p = std::clamp(p, 0, 9999);
    return st;
}

bool BattleRules::start(int coupling, const int party[2], int dungeonLevel, std::string* error, const signed char* sopiaLevel, const short (*equip)[8], const int* level, const int* mp,
                        const short (*seed)[5], const short* items, const int (*bonus)[7]) {
    BattleSetup setup;
    if (!setupBattle(data_, coupling, party, setup, error)) return false;
    for (Fighter& f : fighters_) f = Fighter();
    turn_ = 0;
    // the party (Cr3InitWorkFromBattleData, Cr3UpdatePlayerData): the level's HP, MP and
    // parameters, plus what the weapon, armour and accessory add and the auto skills they give
    int levels = 0, count = 0;
    for (int k = 0; k < 2; ++k) {
        if (party[k] <= 0) continue;
        const BattleData::Character* c = data_.character(party[k]);
        if (!c) continue;
        int eq[8];
        for (int e = 0; e < 8; ++e) eq[e] = equip && c->id >= 1 && c->id <= 9 ? equip[c->id - 1][e] : c->equip[e];
        Fighter& f = fighters_[size_t(k)];
        f.present = f.alive = true;
        f.side = 0, f.id = c->id, f.name = c->name[1], f.level = level && c->id >= 1 && c->id <= 9 && level[c->id - 1] > 0 ? level[c->id - 1] : c->level;
        const PlayerStats st = playerStats(data_, c->id, f.level, eq, sopiaLevel, seed && c->id >= 1 && c->id <= 9 ? seed[c->id - 1] : nullptr, items,
                                           bonus && c->id >= 1 && c->id <= 9 ? bonus[c->id - 1] : nullptr);
        f.maxHp = st.maxHp, f.maxMp = st.maxMp;
        for (int n = 0; n < 5; ++n) f.param[n] = st.param[n];
        for (int e = 0; e < 3; ++e) {
            const BattleData::Item* it = data_.item(eq[e]);
            if (!it) continue;
            for (int s : it->skills)
                if (const BattleData::AutoSkill* a = data_.autoSkill(s)) {
                    for (int g = 0; g < 7; ++g) f.skills[g] |= a->groups[g];
                    for (int r = 0; r < 7; ++r) f.resist[r] = std::max(f.resist[r], a->resist[r]);
                    for (int r = 0; r < 5; ++r) f.stateResist[r] = std::max(f.stateResist[r], a->stateResist[r]);
                }
        }
        f.hp = f.maxHp, f.mp = f.maxMp;
        if (mp && c->id >= 1 && c->id <= 9 && mp[c->id - 1] >= 0) f.mp = std::min(mp[c->id - 1], f.maxMp); // (cr3_player_data +0x10)
        f.attack = c->attack, f.pairAttack = c->pairAttack;
        for (int k = 0; k < 5; ++k) f.sopia[k] = eq[3 + k];
        // BtlWork::SetupPlayerSkill: the element of the first sopia with one, and each sopia's auto
        // skills up to its level - the element they lend in its place, if they agree on one
        for (int s : f.sopia)
            if (const BattleData::Sopia* so = data_.sopia(s); so && so->element) {
                f.element = so->element;
                break;
            }
        int attach = 0;
        bool agree = true;
        for (int s : f.sopia) {
            const BattleData::Sopia* so = data_.sopia(s);
            if (!so) continue;
            const int level = sopiaLevel && s >= 0 && s < 32 ? sopiaLevel[s] : so->startLevel;
            for (int k = 0; k < level && k < 5; ++k)
                if (const BattleData::AutoSkill* a = data_.autoSkill(so->skills[k])) {
                    for (int g = 0; g < 7; ++g) f.skills[g] |= a->groups[g];
                    for (int r = 0; r < 7; ++r) f.resist[r] = std::max(f.resist[r], a->resist[r]);
                    for (int r = 0; r < 5; ++r) f.stateResist[r] = std::max(f.stateResist[r], a->stateResist[r]);
                    if (agree && a->attach) {
                        if (!attach) attach = a->attach;
                        else if (attach != a->attach) agree = false, attach = 0;
                    }
                }
        }
        if (attach) f.element = attach;
        // (InitializePlayer: +0xf8d 1; BtlWork: skill 5, 8 the state 33 - back up once - from the start)
        f.firstCrit = 1;
        if (f.has(5, 8)) f.addState(33, 0, 1);
        levels += f.level, ++count;
    }
    // BtlWork::CheckChargeSkill: the charge at 100 when either standing has the skill (5, 4) - the
    // first, else the second
    charge_ = 0;
    exp_ = sp_ = oz_ = 0;
    std::fill(std::begin(drops_), std::end(drops_), short(0)), std::fill(std::begin(sopiaDrops_), std::end(sopiaDrops_), false); // (InitializeDrop)
    for (int k = 0; k < 2; ++k)
        if (fighters_[size_t(k)].alive && fighters_[size_t(k)].has(5, 4)) charge_ = 100;
    const int average = count ? levels / count : 1;
    // the monsters (BtlWork::SetupEnemy): their own level, else near the party's within the
    // dungeon level's band
    const int lo0 = dungeonLevel == 10 ? 101 : dungeonLevel * 10 + 1, hi0 = dungeonLevel == 10 ? 200 : (dungeonLevel + 1) * 10;
    const BattleData::Coupling* cp = data_.coupling(coupling);
    for (size_t k = 0; k < setup.monsters.size() && k < 3; ++k) {
        const BattleData::Monster* m = data_.monster(setup.monsters[k].id);
        Fighter& f = fighters_[2 + k];
        f.present = f.alive = true;
        f.side = 1, f.id = m->id, f.name = m->name[1], f.monster = m;
        int level = m->level;
        if (level == 0) {
            const int avg = std::clamp(average, 1, 200);
            int lo = lo0, hi = hi0;
            if (avg < lo) level = lo;
            else if (avg >= hi) level = hi;
            else {
                if (lo < avg - 4) lo = avg - 5;
                if (avg + 1 < hi) hi = avg + 2;
                level = lo + rand_.below(hi - lo);
            }
        }
        f.level = level;
        static const int kGrowth[5] = {7, 6, 4, 6, 6}; // (0x535d90; 0x535d84 the same)
        const bool own = cp && cp->flag; // (the coupling's flag: no limits)
        f.maxHp = m->hp + level * 25;
        if (!own) f.maxHp = std::clamp(f.maxHp, 1, 99999);
        for (int n = 0; n < 5; ++n) {
            f.param[n] = m->param[n] + level * kGrowth[n];
            if (!own) f.param[n] = std::clamp(f.param[n], 0, 9999);
        }
        f.hp = f.maxHp;
        for (int r = 0; r < 7; ++r) f.resist[r] = m->resist[r];
        for (int r = 0; r < 5; ++r) f.stateResist[r] = m->stateResist[r];
        f.element = m->element;
        // SetupEnemySkill: its flags as skill bits
        const uint32_t s = m->skills;
        const struct {
            uint32_t flag;
            int group, bit;
        } kMap[] = {{1, 5, 9},     {2, 5, 2},     {4, 1, 3},     {8, 1, 4},     {0x10, 1, 0},    {0x20, 1, 1},  {0x40, 1, 2},
                    {0x80, 1, 5},  {0x100, 2, 1}, {0x200, 2, 4}, {0x400, 5, 6}, {0x800, 5, 10}, {0x1000, 5, 11}};
        for (const auto& e : kMap)
            if (s & e.flag) f.skills[e.group + 1] |= 1u << e.bit;
    }
    pattern_ = setup.pattern; // (BtlWork::SetSizePattern: +0x51)
    advantage_ = startState(); // (StepBattleIn: drawn, then none where the coupling's flag says)
    if (cp && cp->flag) advantage_ = 0;
    else if (cheats.firstStrike) advantage_ = 1; // (Cheats: Always First Strike - never an assault either)
    storyLoss_ = storyLoss(coupling), idleRounds_ = 0, foeHp_ = foeHp();
    // (One-Hit Kills not in the opening's Neron - 221: unwinnable in the original, Darwin alone at the script's
    // stats, Neron's 20000 HP back each turn, its script's Gehenna Flame ending it on the third -, so the story
    // starts as the original's does)
    if (coupling == 221) cheats.oneHit = false;
    applyCheats();
    return true;
}

void BattleRules::applyCheats() {
    for (int k = 0; k < 2; ++k) {
        Fighter& f = fighters_[size_t(k)];
        if (!f.present || !f.alive) continue;
        if (cheats.hp) f.hp = f.maxHp;
        if (cheats.mp) f.mp = f.maxMp;
    }
    if (cheats.fullCharge) charge_ = 300;
    if (cheats.fullBreak) gauge_ = 4, break_ = 1; // (the party's turn break: +100 to its power, half the damage to it)
}

// BtlCalc::StartState: the party first by the levels apart (its mean less the monsters' mean:
// under -4 10 in 100, under 5 20, else 30; +10 with skill 4, 1 on either), else the monsters by 10
// in 100 unless either has skill 4, 2
int BattleRules::startState() {
    int mean = 0, sum = 0;
    levels(mean, sum);
    const int d = mean - sum;
    int chance = d < -4 ? 10 : d < 5 ? 20 : 30;
    if (fighters_[0].has(4, 1) || fighters_[1].has(4, 1)) chance += 10;
    if (rand_.below(100) < chance) return 1;
    if (rand_.below(100) > 9) return 0;
    return fighters_[0].has(4, 2) || fighters_[1].has(4, 2) ? 0 : 2;
}

int BattleRules::outcome() const {
    bool party = false, monsters = false;
    for (const Fighter& f : fighters_)
        if (f.present && f.alive) (f.side == 0 ? party : monsters) = true;
    return !party ? 2 : !monsters ? 1 : 0;
}

// BtlUtilStatus::GetCharaParam: raised (state 5 + n) x 1.25, lowered (13 + n) x 0.75 - a use each
int BattleRules::param(int f, int n) const {
    const Fighter& x = fighters_[size_t(f)];
    const int v = x.param[n];
    if (n < 0 || n > 4) return v;
    if (x.hasState(5 + n)) return x.useState(5 + n), v * 125 / 100;
    if (x.hasState(13 + n)) return x.useState(13 + n), v * 75 / 100;
    return v;
}

// (BtlUtilStatus::IsPairAction: a pair, both alive, and neither with state 3)
bool BattleRules::isPairAction(int f) const {
    const Fighter& a = fighters_[size_t(f)];
    return a.alive && a.partner >= 0 && fighters_[size_t(a.partner)].alive && !a.hasState(3) && !fighters_[size_t(a.partner)].hasState(3);
}

bool BattleRules::hit(int actor, int target, const BattleData::Command& c) {
    if (c.magic == 1 && !fighters_[size_t(target)].has(1, 5)) return true; // (a sopia sure but on one dodging them, skill 1, 5)
    if (c.specials & 1) return true;
    int speed = param(actor, 3);
    if (isPairAction(actor)) speed += param(fighters_[size_t(actor)].partner, 3);
    static const int kChance[6] = {60, 70, 80, 90, 95, 99};
    int chance = kChance[step(speed - param(target, 4))];
    if (c.kind == 15) chance = 75;
    // blind (state 1, the actor's or its partner's in a pair: CheckCharaStatePair) halves it
    const Fighter& a = fighters_[size_t(actor)];
    const bool pairBlind = isPairAction(actor) && fighters_[size_t(a.partner)].hasState(1);
    if (a.hasState(1) || pairBlind) {
        a.useState(1);
        if (isPairAction(actor)) fighters_[size_t(a.partner)].useState(1);
        chance /= 2;
    }
    return rand_.below(100) < chance;
}

// BtlCalc::Critical: none for a sopia without skill 2, 4 (a pair's), none without the command's
// special 8, sure with 9; the first-strike skill, state 32; else the luck apart's table (>>8), 100 for
// kinds 4 and 15, kinds 13 and 14's bonuses, skill 2, 2's +10, state 11's +50
bool BattleRules::critical(int actor, int target, const BattleData::Command& c) {
    const Fighter& a = fighters_[size_t(actor)];
    auto hasPair = [&](int group, int bit) {
        return a.has(group, bit) || (isPairAction(actor) && fighters_[size_t(a.partner)].has(group, bit));
    };
    if (c.magic == 1 && !hasPair(2, 4)) return false;
    if (!(c.specials >> 8 & 1)) return false;
    if (c.specials >> 9 & 1) return true;
    // skill 2, 1: the first attack able to strike critically does (+0xf8d 1, or 2 within the action
    // it struck in), the actor's own else its partner's in a pair
    if ((a.firstCrit == 1 || a.firstCrit == 2) && a.has(2, 1)) return a.firstCrit = 2, true;
    if (isPairAction(actor)) {
        const Fighter& p = fighters_[size_t(a.partner)];
        if ((p.firstCrit == 1 || p.firstCrit == 2) && p.has(2, 1)) {
            p.firstCrit = 2;
            if (a.firstCrit == 1) a.firstCrit = 2;
            return true;
        }
    }
    // state 32 (the actor's, or its partner's in a pair): sure, a use
    if (a.hasState(32)) return a.useState(32), true;
    if (isPairAction(actor) && fighters_[size_t(a.partner)].hasState(32)) return fighters_[size_t(a.partner)].useState(32), true;
    // the luck (GetCharaParam: raised / lowered, a use) - a pair's the two's mean, on either side
    auto paired = [&](int f, int n) {
        const Fighter& x = fighters_[size_t(f)];
        const int v = param(f, n);
        return isPairAction(f) ? (v + param(x.partner, n)) / 2 : v;
    };
    static const int kChance[6] = {5, 10, 15, 20, 25, 50};
    const int luckActor = paired(actor, 4);
    int chance = kChance[step(luckActor - paired(target, 4))] * 100 >> 8;
    if (c.kind == 4 || c.kind == 15) chance = 100;
    else if (c.kind == 13 || c.kind == 14) {
        int bonus = 0;
        if (c.kind == 13) { // (Last-Ditch Effort: the actor's HP rate, a pair's mean - over 74 +40, 50 +60, 25 +80, else +100)
            auto rate = [&](int f) { return fighters_[size_t(f)].hp * 100 / std::max(fighters_[size_t(f)].maxHp, 1); };
            int r = rate(actor);
            if (isPairAction(actor)) r = (rate(a.partner) + r) / 2;
            bonus = r > 74 ? 40 : r > 50 ? 60 : r > 25 ? 80 : 100;
        } else { // (Quick Draw: the speed apart - the actor's, a pair's mean, less the target's own: under -50 +40, 51 +60, 101 +80, else +90)
            const int d = paired(actor, 3) - param(target, 3);
            bonus = d < -50 ? 40 : d < 51 ? 60 : d < 101 ? 80 : 90;
        }
        chance = std::min(chance + bonus, 100);
    }
    if (hasPair(2, 2)) chance = chance < 91 ? chance + 10 : 100;
    // state 11 (CheckCharaStatePair: the actor's or its pair partner's) +50, a use off each
    if (a.hasState(11) || (isPairAction(actor) && fighters_[size_t(a.partner)].hasState(11))) {
        const bool pair = isPairAction(actor);
        a.useState(11);
        if (pair) fighters_[size_t(a.partner)].useState(11);
        chance = chance < 51 ? chance + 50 : 100;
    }
    return rand_.below(100) < chance;
}

int BattleRules::damage(int actor, int target, const BattleData::Command& c, bool crit, bool* weak) {
    if (weak) *weak = false;
    lastBurst_ = 0, lastMpLoss_ = 0, lastDrain_ = 0, lastSacrifice_ = false;
    const Fighter& a = fighters_[size_t(actor)];
    const Fighter& t = fighters_[size_t(target)];
    const bool pair = isPairAction(actor);
    auto hasPair = [&](int group, int bit) { return a.has(group, bit) || (pair && fighters_[size_t(a.partner)].has(group, bit)); };
    const int y = commandY(actor, crit);
    // Damage1
    float d;
    if (c.kind == 7) {
        d = float(a.maxHp - a.hp) * float(c.power + y) / 100.0f - float(param(target, 1) * 3 / 2); // (Damage1: the actor's HP lost)
    } else {
        int atk = param(actor, c.magic ? 1 : 0);
        if (pair) atk += param(a.partner, c.magic ? 1 : 0);
        int def = c.magic ? param(target, 1) * 2 / 3 : param(target, 2);
        if (crit && hasPair(2, 0)) def = 0;
        if (c.specials & 2) def = 0;
        d = float(atk) * float(c.power + y) / 100.0f - float(def);
    }
    // Damage2: the elements (DamageAttribute)
    float m = 1;
    int elem = c.element;
    if (elem == 0 && (c.specials >> 5 & 1)) elem = a.element;
    if (pair && c.element == 0 && (c.specials >> 5 & 1)) { // (a pair's: the partner's when the actor has none, none when the two differ)
        const int other = fighters_[size_t(a.partner)].element;
        if (elem == 0) elem = other;
        else if (other != 0 && other != elem) elem = 0;
    }
    if (elem >= 1 && elem <= 3 && hasPair(0, elem - 1)) m = 1.25f;
    if (c.magic == 0 && hasPair(0, 5)) m *= 1.25f;
    if (c.magic == 1 && hasPair(0, 6)) m *= 1.25f;
    if (elem == 4 && hasPair(0, 3)) m *= 1.25f;
    if (elem == 5 && hasPair(0, 4)) m *= 1.25f;
    static const int kBeats[4] = {0, 3, 1, 2}, kLoses[4] = {0, 2, 3, 1}; // (the cycle: 1 on 3, 2 on 1, 3 on 2)
    if (elem >= 1 && elem <= 3) {
        if (t.element == kLoses[elem]) m *= 0.75f;
        else if (t.element == kBeats[elem]) {
            m *= 1.5f;
            if (weak) *weak = true; // (+0xf7d)
            lastBurst_ = elem;      // (+0xf74)
        }
    }
    if (elem >= 1 && elem <= 5) m *= resistFactor(t.resist[elem - 1]);
    if (c.magic == 0) m *= resistFactor(t.resist[5]);
    if (c.magic == 1) m *= resistFactor(t.resist[6]);
    d *= m;
    // Damage3
    if (c.kind == 5) return int(std::ceil(float(c.power * t.hp) / 100.0f));
    if (c.kind == 12) return t.hp - 1;
    if (c.kind == 32) { // (Starving for Succor: the target's MP by the power's percent, no HP)
        lastMpLoss_ = int(std::ceil(float(c.power * t.mp) / 100.0f));
        return 0;
    }
    const Fighter* partner = pair ? &fighters_[size_t(a.partner)] : nullptr;
    auto magic = [&] { // (the actor's magic, a pair's both)
        int v = param(actor, 1);
        if (pair) v += param(a.partner, 1);
        return float(v);
    };
    if (c.kind == 8) { // (Sacrifice: the power's percent of the actor's HP - a pair's both -, each down to 1)
        d = float(c.power * (a.hp + (partner ? partner->hp : 0))) / 100.0f;
        lastSacrifice_ = true;
    }
    if (c.kind == 16) d = magic() * float(c.power + y) / 100.0f - float(param(target, 1) * 2 / 3); // (the drains)
    if (d < 0) d = 0;
    if (c.kind == 17) d = magic() * float(c.power + y) / 100.0f; // (MP drain: no defence)
    if (c.spread) d = d * float((100 - c.spread) + rand_.below(c.spread * 2 + 1)) / 100.0f;
    if (c.kind == 6) { // (Empathy Attack: the actor's HP lost, a pair's both, after the spread)
        d += float(a.maxHp - a.hp);
        if (partner) d += float(partner->maxHp - partner->hp);
    }
    if (t.guarding || t.hasState(4)) d *= 0.5f;
    if (breakBonus(target)) d *= 0.5f;
    if (!pair && t.has(5, 9) && !a.has(5, 0) && !(c.specials >> 2 & 1)) d *= 0.1f; // (armour)
    if (hasPair(0, 10) && c.mp > 0) d *= 1.5f; // (the power boost)
    // state 35, physical strength doubled (CheckCharaStatePair): a physical command's damage
    // twice, a use of it - the partner's too in a pair
    if (c.magic == 0 && (a.hasState(35) || (pair && fighters_[size_t(a.partner)].hasState(35)))) {
        a.useState(35);
        if (pair) fighters_[size_t(a.partner)].useState(35);
        d += d;
    }
    if (c.kind == 16) lastDrain_ = int(std::ceil(d)); // (+0xf64, the actor's - and its partner's)
    if (c.kind == 17) return lastMpLoss_ = int(std::ceil(d)), 0; // (+0xf60, no HP)
    return int(std::ceil(d));
}

int BattleRules::commandY(int actor, bool crit) const {
    const Fighter& a = fighters_[size_t(actor)];
    const bool pair = isPairAction(actor);
    auto hasPair = [&](int group, int bit) { return a.has(group, bit) || (pair && fighters_[size_t(a.partner)].has(group, bit)); };
    int y = 0;
    if (breakBonus(actor)) y += 100;
    if (pair) y += 25;
    if (actor > 1) y += 50;
    if (crit) y += hasPair(2, 3) ? 100 : 50;
    return y;
}

void BattleRules::restore(int actor, int target, const BattleData::Command& c, Event& e) {
    Fighter& a = fighters_[size_t(actor)];
    Fighter& t = fighters_[size_t(target)];
    const bool pair = isPairAction(actor);
    auto hasPair = [&](int group, int bit) { return a.has(group, bit) || (pair && fighters_[size_t(a.partner)].has(group, bit)); };
    int magic = param(actor, 1);
    if (pair) magic += param(a.partner, 1);
    auto formula = [&] {
        float v = float(magic) * float(c.power + commandY(actor, false)) / 100.0f;
        if (c.spread) // (CommandSwing: BtlRand(2s), 0 .. 2s - 1, and the factor's float first - asm 0x327d80)
            v = v * ((float(100 - c.spread) + float(rand_.below(c.spread * 2))) / 100.0f);
        return int(std::ceil(v));
    };
    int hp = -1, mp = -1;
    bool doubles = true;
    switch (c.kind) {
    case 18: hp = formula(); break;
    case 19: mp = formula(); break;
    case 20: hp = c.power; break;
    case 21: mp = c.power; break;
    case 22: case 25: hp = t.maxHp, doubles = false; break;
    case 23: hp = t.maxHp, mp = t.maxMp, doubles = false; break;
    case 24: {
        const int y = commandY(actor, false);
        const int p = y < -49 ? 1 : std::min(y + 50, 100);
        hp = p * t.maxHp / 100;
        break;
    }
    default: return;
    }
    if (c.mp > 0 && hasPair(0, 10)) { // (the power boost)
        if (hp >= 0) hp += hp * 50 / 100;
        if (mp >= 0) mp += mp * 50 / 100;
    }
    if (doubles && hasPair(0, 9)) {
        if (hp >= 0) hp *= 2;
        if (mp >= 0) mp *= 2;
    }
    const bool revive = c.kind == 24 || c.kind == 25;
    if (revive && !t.alive && t.present) t.alive = true, t.hp = 0, e.revived = true;
    if (!t.alive) return;
    if (hp > 0) e.heal = std::min(hp, t.maxHp - t.hp), t.hp += e.heal;
    if (mp > 0) e.healMp = std::min(mp, t.maxMp - t.mp), t.mp += e.healMp;
    e.hit = true;
}

int BattleRules::orderPoint(int f, int partner) const {
    int p = param(f, 3);
    if (partner >= 0) p = (p + param(partner, 3)) / 2;
    if (turn_ == 0 && (fighters_[size_t(f)].has(5, 2) || (partner >= 0 && fighters_[size_t(partner)].has(5, 2)))) p += 5000;
    return p;
}

int BattleRules::liveTarget(int side, int wanted) {
    if (wanted >= 0 && wanted < 5 && fighters_[size_t(wanted)].alive && fighters_[size_t(wanted)].side == side) return wanted;
    for (int i = side == 0 ? 0 : 2; i < (side == 0 ? 2 : 5); ++i)
        if (fighters_[size_t(i)].alive) return i;
    return -1;
}

bool BattleRules::buffed(int f) const {
    const Fighter& x = fighters_[size_t(f)];
    if (!x.present || !x.alive) return false;
    for (int s = 5; s <= 12; ++s)
        if (x.hasState(s)) return true;
    return false;
}

bool BattleRules::debuffed(int f) const {
    const Fighter& x = fighters_[size_t(f)];
    if (!x.present || !x.alive) return false;
    for (int s : {0, 1, 2, 13, 14, 15, 16, 17, 18, 19, 20})
        if (x.hasState(s)) return true;
    return false;
}

// (BtlWork::SetupEnemy: +0x22 the monsters' levels added up, +0x26 that over their count - asm
// 0x341870 `__divsi3` by +0x1d; StartState, Escape, CheckDropItem / Sopia and Cond8 take the
// party's mean, +0x24, less +0x26)
void BattleRules::levels(int& mean, int& monsters) const {
    int sum = 0, count = 0, monsterSum = 0, monsterCount = 0;
    for (int k = 0; k < 5; ++k) {
        const Fighter& f = fighters_[size_t(k)];
        if (!f.present) continue;
        if (k < 2) sum += f.level, ++count;
        else monsterSum += f.level, ++monsterCount;
    }
    mean = count ? sum / count : 0;
    monsters = monsterCount ? monsterSum / monsterCount : 0;
}

// BtlEnemy::Cond0..16 - the slot's condition, its value the slot's (monster +0x94); the party
// is fighters 0 .. its count - 1 (BtlWork +0x1c), the monsters 2 .. (+0x1d)
bool BattleRules::enemyCondition(int mi, int k) const {
    const Fighter& self = fighters_[size_t(mi)];
    const BattleData::Monster& m = *self.monster;
    const int v = m.conditionValue[k];
    int party = 0, monsters = 0;
    for (int i = 0; i < 2; ++i) party += fighters_[size_t(i)].present;
    for (int i = 2; i < 5; ++i) monsters += fighters_[size_t(i)].present;
    auto alive = [&](int f) { return fighters_[size_t(f)].present && fighters_[size_t(f)].alive; };
    switch (m.condition[k]) {
    case 0: return true;
    case 1: // a monster standing at this share of its HP or less
        for (int i = 0; i < monsters; ++i)
            if (alive(2 + i) && hpRate(2 + i) <= v) return true;
        return false;
    case 2: // no monster with a raised parameter
        for (int i = 0; i < monsters; ++i)
            if (buffed(2 + i)) return false;
        return true;
    case 3: // none of the party with a lowered one (or poison, blindness, a seal)
        for (int i = 0; i < party; ++i)
            if (debuffed(i)) return false;
        return true;
    case 4:
        for (int i = 0; i < monsters; ++i)
            if (debuffed(2 + i)) return true;
        return false;
    case 5:
        for (int i = 0; i < party; ++i)
            if (buffed(i)) return true;
        return false;
    case 6: return self.hasState(35);
    case 7: { // the one monster left
        int n = 0;
        for (int i = 0; i < monsters; ++i) n += alive(2 + i);
        return n == 1;
    }
    case 8: { // the levels apart by this or more: the party's mean, the monsters'
        int mean = 0, sum = 0;
        levels(mean, sum);
        return v <= std::abs(mean - sum);
    }
    case 9: return v <= turn_;
    case 10: return v != 0 && (turn_ + 1) % v == 0; // (each v-th turn)
    case 11: return turn_ + 1 == v;
    case 12: return hpRate(mi) <= v;
    case 13: // no monster standing with an element lent (+0xfba)
        for (int i = 0; i < monsters; ++i)
            if (alive(2 + i) && fighters_[size_t(2 + i)].element != 0) return false;
        return true;
    case 14:
        for (int i = 0; i < party; ++i)
            if (alive(i) && fighters_[size_t(i)].element != 0) return false;
        return true;
    case 15: return self.hasState(37);
    case 16: return break_ == 2; // (BtlUtilSituation::IsTurnBreakEnemy: the monsters' turn break)
    }
    return false;
}

// BtlEnemy::Target0..14 by the slot's rule (monster +0x76); `type` the command's +0x4b
int BattleRules::enemyTarget(int mi, int k, int type) {
    const BattleData::Monster& m = *fighters_[size_t(mi)].monster;
    int party = 0, monsters = 0;
    for (int i = 0; i < 2; ++i) party += fighters_[size_t(i)].present;
    for (int i = 2; i < 5; ++i) monsters += fighters_[size_t(i)].present;
    auto hp = [&](int f) { return fighters_[size_t(f)].hp; };
    // of those that qualify: BtlRand(n - 1) when there are several - never the last -, the one,
    // else any of the side's at random
    auto pick = [&](const std::vector<int>& c, int base, int count) {
        if (c.size() > 1) return c[size_t(rand_.below(int(c.size()) - 1))];
        if (c.size() == 1) return c[0];
        return base + rand_.below(count);
    };
    std::vector<int> c;
    auto party_if = [&](auto test) {
        for (int i = 0; i < party; ++i)
            if (test(i)) c.push_back(i);
        return pick(c, 0, party);
    };
    auto monsters_if = [&](auto test) {
        for (int i = 0; i < monsters; ++i)
            if (test(2 + i)) c.push_back(2 + i);
        return pick(c, 2, monsters);
    };
    switch (m.targetRule[k]) {
    case 0: // at random, of the side its type says
        if (type == 4) return rand_.below(party);
        if (type == 7 && rand_.below(party + monsters) < party) return rand_.below(party);
        if (type == 7 || type == 2) return 2 + rand_.below(monsters);
        return 0;
    case 1: return mi;
    case 2: case 4: { // the party's most HP (2), least (4); the first of equals
        int best = 0;
        if (party >= 2)
            for (int i = 1; i < party; ++i)
                if (m.targetRule[k] == 2 ? hp(i) > hp(best) : hp(i) < hp(best)) best = i;
        return best;
    }
    case 3: { // the monsters' most HP
        int best = 2;
        if (monsters >= 2)
            for (int i = 3; i < 2 + monsters; ++i)
                if (hp(i) > hp(best)) best = i;
        return best;
    }
    case 5: { // the monster most hurt: the least HP (one down passed over) if short of its most,
              // else the first short of its most, else that one
        int best = 2;
        if (monsters >= 2)
            for (int i = 3; i < 2 + monsters; ++i)
                if (hp(best) <= 0 || hp(i) < hp(best)) best = i;
        if (hp(best) < fighters_[size_t(best)].maxHp || monsters <= 0) return best;
        for (int i = 2; i < 2 + monsters; ++i)
            if (hp(i) < fighters_[size_t(i)].maxHp) return i;
        return best;
    }
    case 6: return party_if([&](int f) { return buffed(f); });
    case 7: return party_if([&](int f) { return !debuffed(f); });
    case 8: return monsters_if([&](int f) { return debuffed(f); });
    case 9: return monsters_if([&](int f) { return !buffed(f); });
    case 10: return party_if([&](int f) { return fighters_[size_t(f)].element == 0; });
    case 11: return monsters_if([&](int f) { return fighters_[size_t(f)].element == 0; });
    case 12: case 13: case 14: {
        const int want = m.targetRule[k] - 11; // (an element lent: 1 .. 3)
        return party_if([&](int f) { return fighters_[size_t(f)].element == want; });
    }
    }
    return 0;
}

// BtlEnemy::SetCommandTarget (+0x4b: 1 itself, 2 / 7 by the rule, 4 by the rule then provoked,
// the groups none) and SetCommand (kind 2 guards at once)
static void enemyTargetAndGuard(BattleRules::Order& o, const BattleData::Command& c, int k, Fighter* fighters,
                                const std::function<int(int)>& rule) {
    o.target = -1;
    if (c.target == 1) o.target = o.actor;
    else if (c.target == 2 || c.target == 7) o.target = rule(k);
    else if (c.target == 4) {
        o.target = rule(k);
        // CheckProvoke: kept on a pair standing together, else the one of the two standing
        // provoking (state 30), if only one is
        const bool paired = o.target >= 0 && o.target < 2 && fighters[o.target].partner >= 0 && fighters[fighters[o.target].partner].alive;
        if (!paired) {
            const bool p0 = fighters[0].alive && fighters[0].hasState(30), p1 = fighters[1].alive && fighters[1].hasState(30);
            if (p0 != p1) o.target = p0 ? 0 : 1;
        }
    }
    if (c.kind == 2) fighters[o.actor].guarding = true;
}

// SetPreActionCommand: of the commands first or last in the turn, the first whose condition holds
// that it must take, or that its weight in 100 gives (command 410 none - the monster pair's alone)
BattleRules::Order BattleRules::enemyPreChoice(int mi) {
    Order o;
    o.actor = mi;
    Fighter& f = fighters_[size_t(mi)];
    const BattleData::Monster* m = f.monster;
    if (!m) return o;
    for (int k = 0; k < 10; ++k) {
        const BattleData::Command* c = data_.command(m->commands[k]);
        if (m->commands[k] <= 0 || !c || !(c->kind == 4 || (c->specials & 0x80))) continue;
        if ((f.hasState(2) && c->magic == 1) || !enemyCondition(mi, k)) continue; // (a sopia sealed)
        bool take = m->must[k] == 1;
        if (!take) {
            const int weight = m->commands[k] == 0x19a && !pairMode_ ? 0 : m->weight[k];
            take = rand_.below(100) < weight;
        }
        if (take) {
            o.command = m->commands[k];
            f.usedSlots |= 1u << k, lastSlot_ = k;
            enemyTargetAndGuard(o, *c, k, fighters_, [&](int s) { return enemyTarget(mi, s, c->target); });
            return o;
        }
    }
    return o;
}

// SetPreEnemyAction() for the huge pair (pattern 11, the turn not the script's, both standing and
// the first with no "must" holding - CheckPairAction): its pre-action weighed with command 410;
// 410 makes the two one pair this turn - the first's choice of the pair's commands (+0x73), else
// its attack (+0x4c, at the 410 slot's target), the second joining it - else the second's own
// pre-action. True when it chose for them (the third none)
bool BattleRules::enemyPairChoice() {
    if (pattern_ != 11 || scripted_.reserved || !fighters_[2].alive || !fighters_[3].alive || !fighters_[2].monster) return false;
    const BattleData::Monster& m2 = *fighters_[2].monster;
    for (int k = 0; k < 10; ++k) { // (CheckPairAction(2))
        const BattleData::Command* c = data_.command(m2.commands[k]);
        if (m2.commands[k] <= 0 || !c || (fighters_[2].hasState(2) && c->magic == 1)) continue;
        if (enemyCondition(2, k) && m2.must[k] == 1) return false;
    }
    pairMode_ = true;
    Order first = fighters_[2].hasState(21) ? Order{2, 0, -1} : enemyPreChoice(2);
    pairMode_ = false;
    if (first.command != 0x19a) {
        pairPre_[0] = first;
        pairPre_[1] = fighters_[3].hasState(21) ? Order{3, 0, -1} : enemyPreChoice(3);
        pairFormed_ = false;
        return true;
    }
    pairOnly_ = true;
    const int slot410 = lastSlot_;
    first = fighters_[2].hasState(21) ? Order{2, 0, -1} : enemyChoice(2); // (SetEnemyAction: none with time stopped)
    pairOnly_ = false;
    if (first.command <= 0) {
        first = {2, m2.counter, -1};
        fighters_[2].clearState(37);
        if (const BattleData::Command* c = data_.command(first.command))
            enemyTargetAndGuard(first, *c, slot410, fighters_, [&](int s) { return enemyTarget(2, s, c->target); });
    }
    fighters_[2].partner = 3, fighters_[3].partner = 2;
    // (BtlActionCtrl::ActionAttackStandby: the attack - SetCommand's +0x524 0 - taken as the
    // pair's, +0x54)
    if (first.command == m2.counter && m2.pairAttack > 0) first.command = m2.pairAttack;
    pairPre_[0] = first;
    pairPre_[1] = {3, first.command, first.target};
    pairFormed_ = true;
    return true;
}

// SetActionCommand: of the rest - not taken this turn, a sopia none while sealed, a `bx01` one
// only as its last action of the turn - those whose condition holds; the last that must, else one
// by weight; state 37 cleared on the one choosing
BattleRules::Order BattleRules::enemyChoice(int mi) {
    Order o;
    o.actor = mi;
    Fighter& f = fighters_[size_t(mi)];
    const BattleData::Monster* m = f.monster;
    if (!m) return o;
    int used = 0;
    for (int k = 0; k < 32; ++k) used += f.usedSlots >> k & 1;
    bool ok[10] = {};
    int chosen = -1;
    for (int k = 0; k < 10; ++k) {
        const BattleData::Command* c = data_.command(m->commands[k]);
        if (m->commands[k] <= 0 || !c || c->kind == 4 || (c->specials & 0x80)) continue;
        if (pairOnly_ && !c->pairable) continue;
        if ((f.hasState(2) && c->magic == 1) || (f.usedSlots >> k & 1)) continue;
        if (c->motion == "bx01" && m->actions > used + 1) continue;
        ok[k] = enemyCondition(mi, k);
        if (ok[k] && m->must[k] == 1) chosen = k;
    }
    if (chosen < 0) {
        int sum = 0;
        for (int k = 0; k < 10; ++k)
            if (ok[k]) sum += m->weight[k];
        if (sum == 0) return o;
        const int r = rand_.below(sum);
        int acc = 0;
        for (int k = 0; k < 10 && chosen < 0; ++k)
            if (ok[k] && r < (acc += m->weight[k])) chosen = k;
    }
    if (chosen < 0) return o;
    o.command = m->commands[chosen];
    f.clearState(37);
    f.usedSlots |= 1u << chosen, lastSlot_ = chosen;
    const BattleData::Command* c = data_.command(o.command);
    enemyTargetAndGuard(o, *c, chosen, fighters_, [&](int s) { return enemyTarget(mi, s, c->target); });
    return o;
}

void BattleRules::act(const Order& o, std::vector<Event>& out) {
    mirrors_.clear();
    Fighter& a = fighters_[size_t(o.actor)];
    if (!a.alive) return;
    if (a.canceled || a.hasState(21)) return; // (its action cancelled this turn; time stopped)
    const BattleData::Command* c = data_.command(o.command);
    if (!c) return;
    // an action that can't be done (SetActionTable, then ActionDontActionAnnounce): its kind
    // sealed - an attack by state 22, a sopia by 2 or 23, an item by 25 (none on an awakening) -,
    // or its MP short (below), on the banner
    auto fail = [&](int note) {
        Event e;
        e.actor = o.actor, e.command = o.command, e.target = o.actor, e.failed = true;
        e.notes.push_back({note, o.actor});
        out.push_back(e);
    };
    if (c->kind != 2 && c->awaken == 0) {
        const bool attack = o.actor < 2 ? o.command == a.attack || o.command == a.pairAttack : c->magic == 0;
        if (o.item > 0 && a.hasState(25)) return fail(0x55);
        if (o.item <= 0 && attack && a.hasState(22)) return fail(0x53);
        if (o.item <= 0 && !attack && (a.hasState(2) || a.hasState(23))) return fail(0x48);
    }
    if (c->kind == 2) { // defend
        a.guarding = true;
        // (StepNextCheck: a pair's guard is state 4 on both)
        if (o.actor < 2 && a.partner >= 0) fighters_[size_t(a.partner)].guarding = true;
        Event e;
        e.actor = o.actor, e.command = o.command, e.target = o.actor;
        out.push_back(e);
        return;
    }
    const int foes = 1 - a.side;
    std::vector<int> targets;
    if (c->target == 6) {
        for (int i = 0; i < 5; ++i)
            if (fighters_[size_t(i)].alive && fighters_[size_t(i)].side == foes) targets.push_back(i);
    } else if (c->target == 4 || c->target == 7) {
        // (7 anyone: a monster's rule may name its own side - Target0, Target1)
        const bool any = c->target == 7 && o.target >= 0 && o.target < 5 && fighters_[size_t(o.target)].alive;
        const int t = any ? o.target : liveTarget(foes, o.target);
        if (t >= 0) {
            targets.push_back(t);
            // a pair struck: both (CalcCommandAction: the target and its partner)
            const int p = fighters_[size_t(t)].partner;
            if (p >= 0 && fighters_[size_t(p)].alive) targets.push_back(p);
        }
    } else if (c->target == 1) {
        targets.push_back(o.actor);
    } else if (c->target == 2 || c->target == 3) { // (an ally, the allies: the revivals' those down)
        const bool revive = c->kind == 24 || c->kind == 25;
        for (int i = 0; i < 5; ++i) {
            const Fighter& f = fighters_[size_t(i)];
            if (!f.present || f.side != a.side || f.alive == revive) continue;
            if (c->target == 2 && i != o.target) continue;
            targets.push_back(i);
        }
        if (targets.empty() && c->target == 2 && !revive) targets.push_back(o.actor);
    }
    // an item's: one gone (short of it, nothing)
    if (o.item > 0) {
        const BattleData::Item* it = data_.item(o.item);
        if (itemCount(o.item) <= 0) return;
        if (it && it->usedUp) --items_[o.item];
    }
    // its MP (ActionCommonCommandStart: the party's, both a pair's - short of it, the action fails)
    if (o.actor < 2 && c->mp > 0) {
        const int partner = isPairAction(o.actor) ? a.partner : -1;
        const int cost = useMp(o.actor, partner, c->mp);
        if (!cheats.mp) { // (Cheats: Infinite MP - nothing paid)
            if (a.mp < cost || (partner >= 0 && fighters_[size_t(partner)].mp < cost)) return fail(0x4c);
            a.mp -= cost;
            if (partner >= 0) fighters_[size_t(partner)].mp -= cost;
        }
    }
    // an awakening's charge (BtlActionCtrl::ActionAwakeStandby: 100 / 200 / 300 by its level, none
    // with the script's switch 42 on - the prologue's)
    if (o.actor < 2 && c->awaken >= 1 && c->awaken <= 3 && !scriptSwitch(42)) {
        static const int kCost[3] = {100, 200, 300};
        charge_ = std::max(charge_ - kCost[c->awaken - 1], 0);
    }
    // an advent's: all of it (ActionAdventStandby, the same switch)
    if (o.actor < 2 && c->awaken == 4 && !scriptSwitch(42)) charge_ = 0;
    // state 29, a magic barrier (BtlActionCtrl::ActionSopiaLaunch, ActionSopiaMirror*): a sopia
    // on one holding it - or its partner - unless it pierces (+0x4e bit 3) turns back on the
    // caster (and its partner; the caster's side for one on all), a use of it on each holding it
    bool mirrored = false;
    if (c->magic == 1 && c->target != 1 && !(c->specials >> 3 & 1u)) {
        for (int t : targets) {
            const Fighter& tf = fighters_[size_t(t)];
            mirrored = mirrored || tf.hasState(29) || (tf.partner >= 0 && fighters_[size_t(tf.partner)].hasState(29));
        }
        if (mirrored) {
            for (int t : targets) {
                const Fighter& tf = fighters_[size_t(t)];
                if (tf.hasState(29)) tf.useState(29), mirrors_.push_back(t);
                if (tf.partner >= 0 && fighters_[size_t(tf.partner)].hasState(29)) fighters_[size_t(tf.partner)].useState(29), mirrors_.push_back(tf.partner);
            }
            targets.clear();
            if (c->target == 6) {
                for (int i = 0; i < 5; ++i)
                    if (fighters_[size_t(i)].alive && fighters_[size_t(i)].side == a.side) targets.push_back(i);
            } else {
                targets.push_back(o.actor);
                if (isPairAction(o.actor) && fighters_[size_t(a.partner)].alive) targets.push_back(a.partner);
            }
        }
    }
    if (c->kind >= 18 && c->kind <= 25) { // the restores
        for (int t : targets) {
            Event e;
            e.actor = o.actor, e.partner = isPairAction(o.actor) ? a.partner : -1, e.command = o.command, e.target = t;
            restore(o.actor, t, *c, e);
            // (CalcRestore: Restore, then CalcStatus - the cures, the states and the element lent;
            // a dead one only for the revives, 24 / 25)
            if (fighters_[size_t(t)].alive) calcStatus(o.actor, t, *c, e);
            out.push_back(e);
        }
        return;
    }
    // CalcCommand: kinds 1, 2, 3, 26, 28 states alone (a sure "hit", CalcStatus); 0, 4..17, 27,
    // 29, 32 damage, CalcStatus after a hit
    if (c->kind == 1 || c->kind == 3 || c->kind == 26 || c->kind == 28) {
        for (int t : targets) {
            Fighter& tf = fighters_[size_t(t)];
            if (!tf.alive) continue;
            Event e;
            e.actor = o.actor, e.partner = isPairAction(o.actor) ? a.partner : -1, e.command = o.command, e.target = t;
            e.hit = true; // (+0xf78: sure)
            calcStatus(o.actor, t, *c, e);
            out.push_back(e);
        }
        return;
    }
    if (!(c->kind == 0 || (c->kind >= 4 && c->kind <= 17) || c->kind == 27 || c->kind == 29 || c->kind == 32)) return;
    // BtlActionCtrl::Hit, one group of targets: CalcCommandAction - each target's CalcDamage (the
    // hit, the auto guard, the blocks, the critical, the damage, then CalcStatus on a hit, before
    // any HP is taken: a killing blow's statuses rolled too) - and then ExecCommandAction: the
    // actor's and its partner's own Damage, each target's Damage (its HP and MP, CheckDead - the
    // drops -, CheckThrowBack, CheckCounter and the gauges, all on a hit alone), in that order
    struct Pending {
        Event e;
        int mpLoss = 0, drain = 0;
        bool sacrifice = false;
    };
    std::vector<Pending> pend;
    const bool both = isPairAction(o.actor);
    for (int t : targets) {
        Fighter& tf = fighters_[size_t(t)];
        if (!tf.alive) continue;
        Pending p;
        Event& e = p.e;
        e.actor = o.actor, e.partner = both ? a.partner : -1, e.command = o.command, e.target = t;
        e.counter = o.counter;
        e.hit = hit(o.actor, t, *c);
        if (e.hit) {
            // CheckSkillAutoGuard: at a quarter of its HP or under, not defending, its skill 1, 0
            // guards that blow (state 4) at 20% (40% in its side's turn break) - "Auto Defend"
            const int chance = breakBonus(t) ? 20 : 10;
            if (!tf.guarding && tf.hp * 100 / std::max(tf.maxHp, 1) <= 25 && tf.has(1, 0) && int(rand_.below(100)) < chance * 2)
                tf.addState(4, 1, 0), e.autoGuard = true, e.notes.push_back({0x57, t});
            // CheckAttackBlock / CheckMagicBlock: a blow on one with state 31, either on one with
            // skill 5, 11 (a full guard), else by its blocking skill (1, 3 / 1, 4: 10%, 20% in its
            // side's turn break) unless the command gets through (+0x4e bit 6) - no damage
            if (c->magic == 0)
                e.blocked = tf.hasState(31) || tf.has(5, 11) || (!(c->specials >> 6 & 1u) && tf.has(1, 3) && int(rand_.below(100)) < chance);
            else if (c->magic == 1)
                e.blocked = tf.has(5, 11) || (!(c->specials >> 6 & 1u) && tf.has(1, 4) && int(rand_.below(100)) < chance);
            if (e.blocked) e.notes.push_back({c->magic ? 0x46 : 0x45, t}); // ("Neutralized physical / magical damage!")
            if (!e.blocked) {
                e.critical = critical(o.actor, t, *c);
                e.damage = damage(o.actor, t, *c, e.critical, &e.weak), e.burst = lastBurst_;
                p.mpLoss = lastMpLoss_, p.drain = lastDrain_, p.sacrifice = lastSacrifice_; // (+0xf60, +0xf64, the actor's +0xf5c)
            }
            calcStatus(o.actor, t, *c, e);
        }
        pend.push_back(p);
    }
    for (const Pending& p : pend) pendingDamage_[size_t(p.e.target)] = p.e.hit ? p.e.damage : 0;
    for (Pending& p : pend) // (Damage on the actor and its partner: Sacrifice's own, the drains' HP back)
        for (int f : {o.actor, both ? a.partner : -1}) {
            if (f < 0) continue;
            Fighter& x = fighters_[size_t(f)];
            if (p.sacrifice && x.hp > 1) x.hp = 1;
            if (p.drain > 0 && x.alive) {
                const int back = std::min(p.drain, x.maxHp - x.hp);
                x.hp += back;
                if (f == o.actor) p.e.drained = back;
            }
        }
    for (Pending& p : pend) {
        Event& e = p.e;
        const int t = e.target;
        Fighter& tf = fighters_[size_t(t)];
        pendingDamage_[size_t(t)] = 0;
        if (e.hit) {
            // (Cheats: One-Hit Kills - a party blow that lands, not blocked, takes all a monster's HP - even one
            // that did none, the first party against a band far over it)
            if (cheats.oneHit && t >= 2 && o.actor < 2 && !e.blocked) e.damage = std::max(e.damage, tf.hp);
            if (p.mpLoss > 0) e.mpLoss = std::min(p.mpLoss, tf.mp), tf.mp -= e.mpLoss;
            if (cheats.mp && t < 2) tf.mp = tf.maxMp;
            tf.hp = std::max(tf.hp - e.damage, 0);
            if (cheats.hp && t < 2) tf.hp = tf.maxHp, tf.canceled = false; // (Cheats: Infinite HP - the number shown, the HP back at once; no instant death)
            if (tf.hp > 0 && tf.canceled) tf.hp = 0, e.instantDeath = true, tf.canceled = false; // (CheckDead: +0xf7a, its HP whatever it was; the command's alone - ClearCommandResult)
            if (tf.hp == 0) {
                tf.alive = false, e.defeated = true;
                // (CheckDead: its states gone - but for 21, time stopped, 33, revived once, 34
                // and 36..40)
                tf.states.erase(std::remove_if(tf.states.begin(), tf.states.end(), [](const Fighter::State& st) {
                                    return !(st.id == 21 || st.id == 33 || st.id == 34 || st.id >= 36);
                                }), tf.states.end());
                tf.element = tf.monster ? tf.monster->element : tf.element;
                if (const BattleData::Monster* m = tf.side == 1 ? data_.monster(tf.id) : nullptr) {
                    // (Cheats: the EXP and SP times as much)
                    exp_ = int(std::min<int64_t>(exp_ + int64_t(tf.level * tf.level + m->exp) * std::max(cheats.exp, 1), 9999999));
                    sp_ = int(std::min<int64_t>(sp_ + int64_t(m->sp) * std::max(cheats.sp, 1), 9999999));
                    oz_ = std::min(oz_ + tf.level * 10 + m->oz, 9999999);
                    checkDrops(tf, *m);
                }
            } else {
                // (CheckThrowBack: standing and not blocked, an auto guard's state 4 cleared -
                // it guards that blow alone, +0xf7f - before the counter and the gauges)
                if (e.autoGuard && !e.blocked) tf.clearState(4);
                checkCounter(o, *c, t);
            }
            moveGauge(e, *c);
            chargeFor(e, *c, t == targets.front());
        }
        out.push_back(e);
    }
}

// BtlActionCtrl::UpdateChargeGauge, for each one struck (Damage: on a hit alone, after
// CheckThrowBack has taken an auto guard's state 4 off): the party striking a monster 15 a hit, 30
// a critical (none on a blow blocked or on one with state 4 - defending); the party struck by the
// damage it took - half its HP or more 30, over a fifth 20, else 15 (half with state 4); the party's
// awakenings and advents none. State 12 on the party's one - or its pair partner
// (CheckCharaStatePair) - x 1.5, a use of it off each.
void BattleRules::chargeFor(const Event& e, const BattleData::Command& c, bool first) {
    if (c.awaken && e.actor < 2) return;
    const Fighter& t = fighters_[size_t(e.target)];
    auto charged = [&](int f) {
        const Fighter& x = fighters_[size_t(f)];
        const bool pair = isPairAction(f);
        if (!x.hasState(12) && !(pair && fighters_[size_t(x.partner)].hasState(12))) return false;
        x.useState(12);
        if (pair) fighters_[size_t(x.partner)].useState(12);
        return true;
    };
    int n = 0;
    if (e.target >= 2) {
        if (e.actor >= 2) return;
        n = e.blocked || t.guarding || t.hasState(4) ? 0 : e.critical ? 30 : e.hit ? 15 : 0; // (state 4: an auto guard's too)
        if (charged(e.actor)) n = calcValue(n, 50);
    } else {
        if (!e.hit) return; // (Damage calls it on a hit alone)
        n = e.damage >= t.maxHp / 2 ? 30 : e.damage > t.maxHp / 5 ? 20 : 15;
        if (t.guarding || t.hasState(4)) n = n / 2;
        if (charged(e.target)) n = calcValue(n, 50);
    }
    addCharge(n);
}

void BattleRules::moveGauge(const Event& e, const BattleData::Command& c) {
    if (break_ != 0) return; // (a break now, or one coming)
    int points = (e.hit && c.kind == 27) + e.weak + e.critical + e.defeated;
    // (UpdateBreakGauge: none on a blow blocked, +0xf7b, or on one with state 4 - guarding, an auto guard's)
    if (e.blocked || fighters_[size_t(e.target)].guarding || fighters_[size_t(e.target)].hasState(4)) points = 0;
    if (e.target == e.actor) points = -points;
    gauge_ = std::clamp(gauge_ + (e.actor < 2 ? points : -points), -4, 4);
    if (gauge_ == 4 || gauge_ == -4) break_ = 3;
}

void BattleRules::beginTurn() {
    for (Fighter& f : fighters_) f.guarding = false, f.canceled = false, f.usedSlots = 0; // (ClearEnemyAction)
    scripted_ = Scripted(); // (BtlCommand::StepInit: none given yet)
    callScript("Turn_Start");
    applyCheats();
}

void BattleRules::chooseTurn(bool pair, const std::vector<Order>& party) {
    // the turn the script gave (BtlCommand::StepEvent: ReserveCommand's commands, targets, pair)
    std::vector<Order> given = party;
    if (scripted_.reserved) {
        pair = scripted_.pair;
        given.clear();
        for (int k = 0; k < 2; ++k)
            if (scripted_.command[k] > 0) given.push_back({k, scripted_.command[k], scripted_.target[k]});
    }
    // the party's formation this turn
    const bool canPair = pair && fighters_[0].alive && fighters_[1].alive;
    fighters_[0].partner = canPair ? 1 : -1, fighters_[1].partner = canPair ? 0 : -1;
    std::vector<Turn> turns;
    for (int f = 0; f < 5; ++f) current_[f] = 0;
    for (const Order& o : given) {
        if (o.actor < 0 || o.actor > 1 || !fighters_[size_t(o.actor)].alive) continue;
        if (turn_ == 0 && advantage_ == 2) continue; // (CheckActionable: the monsters' assault)
        if (canPair && o.actor == 1) continue; // (a pair acts once)
        const BattleData::Command* c = data_.command(o.command);
        if (c && c->kind == 2) { // (StepNextCheck: state 4 on it - on both, a pair)
            fighters_[size_t(o.actor)].guarding = true;
            if (canPair) fighters_[size_t(1 - o.actor)].guarding = true;
        }
        int point = orderPoint(o.actor, canPair ? 1 - o.actor : -1);
        if (c && (c->specials >> 7 & 1)) point += 10000;
        if (c && c->kind == 4) point -= 5000;
        turns.push_back({o, point});
        current_[o.actor] = o.command;
    }
    // the monsters (BtlActionCtrl::StepSetAction): their commands first or last in the turn
    // (BtlEnemy::SetPreEnemyAction - none in the first turn of one the party starts, nor for one
    // whose time stopped), the rest chosen as their actions come (SetActive: SetEnemyAction)
    for (int m = 2; m < 5; ++m) fighters_[size_t(m)].partner = -1; // (ClearEnemyAction: +0xb02)
    const bool pairChosen = !(turn_ == 0 && advantage_ == 1) && enemyPairChoice();
    for (int m = 2; m < 5; ++m) {
        Fighter& f = fighters_[size_t(m)];
        if (!f.alive || (turn_ == 0 && advantage_ == 1)) continue; // (CheckActionable)
        if (pairChosen && pairFormed_ && m == 3) continue; // (the pair acts once)
        Order o{m, 0, -1};
        if (scripted_.reserved && scripted_.command[m] > 0) o = {m, scripted_.command[m], scripted_.target[m]};
        else if (pairChosen) o = m < 4 ? pairPre_[m - 2] : Order{m, 0, -1};
        else if (!f.hasState(21)) o = enemyPreChoice(m);
        const BattleData::Command* c = data_.command(o.command);
        int point = orderPoint(m, f.partner);
        if (c && (c->specials >> 7 & 1)) point += 10000;
        if (c && c->kind == 4) point -= 5000;
        turns.push_back({o, point});
        current_[m] = o.command;
    }
    // SetActionOrder's sort: each against those after it, swapped for a greater (equals may change
    // places); SetActionQueue: a monster's further actions (+0x4e) straight after its first
    for (size_t i = 0; i + 1 < turns.size(); ++i)
        for (size_t j = i + 1; j < turns.size(); ++j)
            if (turns[i].point < turns[j].point) std::swap(turns[i], turns[j]);
    turnOrder_.clear();
    for (const Turn& t : turns) {
        turnOrder_.push_back(t.o);
        if (const BattleData::Monster* m = t.o.actor >= 2 ? fighters_[size_t(t.o.actor)].monster : nullptr)
            for (int k = 1; k < m->actions; ++k) turnOrder_.push_back({t.o.actor, 0, -1});
    }
    next_ = 0;
}

void BattleRules::startAction() {
    // a monster's action without its command yet: chosen now, as things stand (SetActive)
    Order& o = turnOrder_[next_];
    if (o.actor >= 2 && o.command <= 0 && !o.counter) {
        const Fighter& f = fighters_[size_t(o.actor)];
        if (f.alive && !f.hasState(21)) {
            const Order chosen = enemyChoice(o.actor);
            o.command = chosen.command, o.target = chosen.target;
            current_[o.actor] = o.command;
        }
    }
    commandActor_ = nextAction().actor;
    callScript("Command_Start");
}

// BtlActionCtrl::CheckCounter, on one struck and standing (Damage, after CheckDead and
// CheckThrowBack): none on a command with +0x4e bit 4, nor twice an action (+0xf8f), nor on a
// counter. A pair's partner counts with it: gone - downed by this command (its HP less the damage
// still to come, or its death mark) and not to come back (state 33) - or not. Neither counters when
// both are stunned (state 3). A physical blow: sure on one with state 26 or 27; its counter skill
// (Has 1, 1) rolls (10%, 20% in its side's turn break - the struck one's) even when a state makes it
// sure; without either, the partner's skill (when there is a partner still there) rolls. A sopia:
// sure with 28 (a use of it), the skill Has 1, 2 the same way. Then the counters: the struck one
// alone (no partner there); with a partner and neither stunned, both - the lower place first -, each
// with its own attack; the struck one stunned, the partner alone. Each strikes back with its attack
// (a character's +0x44, a monster's +0x4c) first in the turn
void BattleRules::checkCounter(const Order& o, const BattleData::Command& c, int target) {
    const Fighter& t = fighters_[size_t(target)];
    if (o.counter || !t.alive || t.side == fighters_[size_t(o.actor)].side || (c.specials >> 4 & 1u)) return;
    for (const Order& k : counters_)
        if (k.target == o.actor) return; // (+0xf8f: once)
    const bool stunned = t.hasState(3);
    const bool pair = t.partner >= 0;
    bool partnerStunned = false, partnerGone = false;
    if (pair) {
        const Fighter& p = fighters_[size_t(t.partner)];
        partnerStunned = p.hasState(3);
        const bool standing = p.alive && !p.canceled && p.hp - pendingDamage_[size_t(t.partner)] > 0;
        if (!standing) { // (one coming back - state 33 - is taken as not stunned)
            const bool comesBack = p.hasState(33);
            partnerGone = !comesBack;
            if (comesBack) partnerStunned = false;
        }
    }
    if (stunned && partnerStunned) return;
    const int chance = breakBonus(target) ? 20 : 10;
    auto partnerHas = [&](int bit) { return pair && !partnerGone && fighters_[size_t(t.partner)].has(1, bit); };
    bool counter = false, skill = false;
    if (c.magic == 0) {
        counter = t.hasState(26) || t.hasState(27);
        skill = t.has(1, 1);
        if (!counter && !skill) {
            if (!partnerHas(1)) return;
            skill = true;
        }
    } else if (c.magic == 1) {
        if (t.hasState(28)) t.useState(28), counter = true;
        skill = t.has(1, 2);
        if (!counter && !skill) {
            if (!partnerHas(2)) return;
            skill = true;
        }
    } else {
        return;
    }
    if (skill && int(rand_.below(100)) < chance) counter = true;
    if (!counter) return;
    auto queue = [&](int f) {
        const Fighter& x = fighters_[size_t(f)];
        Order k;
        k.actor = f, k.target = o.actor, k.counter = true;
        k.command = x.monster ? x.monster->counter : x.attack;
        if (k.command > 0) counters_.push_back(k);
    };
    const bool withPartner = pair && !partnerGone;
    if (!stunned) {
        if (!withPartner || partnerStunned) queue(target);
        else queue(std::min(target, t.partner)), queue(std::max(target, t.partner));
    } else if (withPartner) {
        queue(t.partner);
    }
}

void BattleRules::doAction(std::vector<Event>& out) {
    const size_t first = out.size();
    counters_.clear();
    act(nextAction(), out);
    for (size_t k = first; k < out.size(); ++k) out[k].mirrors = mirrors_;
    // (BtlActionCtrl::PostCommandAction, CheckAttachSelf: the command's +0x71 1..3 lends the one
    // acting - and its partner in a pair - that element, 4 takes it; none for an action not done)
    const BattleData::Command* done = data_.command(nextAction().command);
    const Fighter& doer = fighters_[size_t(nextAction().actor)];
    if (done && done->attachSelf >= 1 && done->attachSelf <= 4 && !(out.size() > first && out[first].failed) && !doer.canceled &&
        !doer.hasState(21))
        for (int f : {nextAction().actor, isPairAction(nextAction().actor) ? fighters_[size_t(nextAction().actor)].partner : -1})
            if (f >= 0 && fighters_[size_t(f)].alive) fighters_[size_t(f)].element = done->attachSelf == 4 ? 0 : done->attachSelf;
    // (PostCommandAction: CheckFirstAttack - a sure first critical struck, spent; its partner's too)
    if (Fighter& f = fighters_[size_t(nextAction().actor)]; f.firstCrit == 2) {
        f.firstCrit = 0;
        if (isPairAction(nextAction().actor)) fighters_[size_t(f.partner)].firstCrit = 0;
    }
    // (PostCommandAction: CheckSteal - the pair's once)
    if (done && done->kind == 29 && out.size() > first && !out[first].failed) steal(nextAction(), out, first);
    for (size_t k = first; k < out.size(); ++k) // (BtlActionCtrl::ActionDeadEvent: each downed)
        if (out[k].defeated) {
            commandActor_ = out[k].target;
            callScript("Dead");
            // (ActionDeadWaitDeadMotion: one of the party with state 33 - a use of it - back with a
            // quarter of its most HP, ActionReviveMain)
            Fighter& t = fighters_[size_t(out[k].target)];
            if (out[k].target < 2 && !t.alive && t.hasState(33)) {
                t.useState(33);
                t.alive = true, t.hp = t.maxHp / 4;
                out[k].regenerated = true, out[k].regenHp = t.hp;
            }
        }
    commandActor_ = nextAction().actor;
}

// (ActionCommonEventCommandEnd, step 8 of the actor's table - after its return and standby
// motion, while the downed may still be on their way down: its script's Command_End)
void BattleRules::commandEnd() {
    commandActor_ = nextAction().actor;
    callScript("Command_End");
    commandEnded_ = true;
}
void BattleRules::endAction() {
    if (!commandEnded_) commandEnd();
    commandEnded_ = false;
    ++next_;
    turnOrder_.insert(turnOrder_.begin() + std::ptrdiff_t(next_), counters_.begin(), counters_.end()); // (the counters next)
    counters_.clear();
}

void BattleRules::endTurn() {
    callScript("Turn_End");
    // BtlTurnEnd: each standing one's HP by the poison's damage (ceil a tenth of the most HP, one
    // left) less its life pool's (skill 5, 6: ceil a twentieth), all of it back with the full one
    // (5, 10) - a heal if that comes to less than none -, its MP up by its mana pool (5, 7: ceil a
    // twentieth of the most), then each standing one's states a turn on (BtlStateManager::Turn:
    // those counting turns, gone at none left)
    turnEnd_.clear();
    for (int k = 0; k < 5; ++k) {
        Fighter& f = fighters_[size_t(k)];
        if (!f.alive) continue;
        int d = f.hasState(0) ? (f.maxHp + 9) / 10 : 0;
        if (f.has(5, 6)) d -= (f.maxHp + 19) / 20;
        if (f.has(5, 10)) d = -f.maxHp;
        Event e;
        e.target = k;
        if (d > 0) e.hit = true, e.damage = d, f.hp = std::max(f.hp - d, 1);
        else if (d < 0) e.heal = -d, f.hp = std::min(f.hp - d, f.maxHp); // (the number the whole of it)
        if (f.has(5, 7) && f.maxMp > 0) {
            e.healMp = (f.maxMp + 19) / 20;
            f.mp = std::min(f.mp + e.healMp, f.maxMp);
        }
        if (d != 0 || e.healMp > 0) turnEnd_.push_back(e);
    }
    for (Fighter& f : fighters_) {
        if (!f.alive) continue;
        for (size_t s = 0; s < f.states.size();) {
            Fighter::State& st = f.states[s];
            if (st.turns > 0 && --st.turns == 0) f.states.erase(f.states.begin() + std::ptrdiff_t(s));
            else ++s;
        }
    }
    // BtlTurnEnd: a break ends, or one coming begins
    if (break_ == 1 || break_ == 2) break_ = 0, gauge_ = 0;
    else if (break_ == 3) break_ = gauge_ == 4 ? 1 : 2;
    // (Cheats: Infinite HP in the story's losses lapses once no foe can fall - three turns in a row ending with no
    // foe's HP down, the life pools' refills counted: Neron, Amon -, so the party falls and the script goes on)
    if (storyLoss_ && cheats.hp) {
        const int hp = foeHp();
        idleRounds_ = hp < foeHp_ ? 0 : idleRounds_ + 1;
        foeHp_ = hp;
        if (idleRounds_ >= 3) cheats.hp = false;
    }
    applyCheats(); // (the poison's HP back, the gauges full again for the next turn)
    ++turn_;
}

std::vector<BattleRules::Event> BattleRules::playTurn(bool pair, const std::vector<Order>& party) {
    std::vector<Event> out;
    beginTurn();
    chooseTurn(pair, party);
    while (actionsLeft()) {
        startAction();
        doAction(out);
        endAction();
    }
    if (!exited()) endTurn();
    return out;
}

// the fighter record a SetParamI / GetParamI id names, and the field in it: 0 HP, 1 MP, 2..6 the
// parameters, 7 max HP, 8 max MP (-1: none)
static bool paramSlot(int id, int& f, int& field) {
    if (id >= 10 && id <= 23) return f = (id - 10) / 7, field = (id - 10) % 7, true;
    if (id >= 24 && id <= 41) {
        f = 2 + (id - 24) / 6, field = (id - 24) % 6;
        field = field == 0 ? 0 : field + 1; // (no MP)
        return true;
    }
    if (id >= 48 && id <= 51) return f = (id - 48) / 2, field = 7 + (id - 48) % 2, true;
    if (id >= 52 && id <= 54) return f = 2 + id - 52, field = 7, true;
    return false;
}

int BattleRules::paramI(int id) const {
    int f, field;
    if (id >= 10 && id <= 41 && paramSlot(id, f, field)) {
        const Fighter& x = fighters_[size_t(f)];
        return field == 0 ? x.hp : field == 1 ? x.mp : x.param[field - 2];
    }
    if (id == 55) return gauge_;
    if (id == 56) return break_ == 1;
    if (id == 57) return break_ == 2;
    return 0; // (the rest read nothing back: Cr3BattleEvent_GetParamI)
}

void BattleRules::setParamI(int id, int value) {
    int f, field;
    if (id >= 5 && id <= 9) ints_[id - 5] = value;
    else if (id >= 42 && id <= 47) switches_[id - 42] = value == 1;
    else if (id == 58) exitTimer_ = float(value) * 0.05f;
    else if (paramSlot(id, f, field)) {
        Fighter& x = fighters_[size_t(f)];
        switch (field) {
        case 0: x.hp = value < 0 ? x.maxHp : value; break;
        case 1: x.mp = (value & 0x8000) ? x.maxMp : value; break;
        case 7: x.maxHp = value; break;
        case 8: x.maxMp = value; break;
        default: x.param[field - 2] = value; break;
        }
    }
}

int BattleRules::useMp(int f, int partner, int mp) const {
    auto has = [&](int group, int bit) {
        return fighters_[size_t(f)].has(group, bit) || (partner >= 0 && fighters_[size_t(partner)].has(group, bit));
    };
    if (has(5, 3)) mp -= mp * 50 / 100; // (BtlCalcValue(mp, -50))
    if (has(0, 10)) mp += mp * 50 / 100;
    return mp;
}

bool BattleRules::tryEscape() {
    bool sure = break_ == 1;
    for (int k = 0; k < 2; ++k)
        if (fighters_[size_t(k)].alive && fighters_[size_t(k)].has(4, 3)) sure = true;
    if (advantage_ == 1 && turn_ == 0) sure = true; // (BtlCalc::Escape: the party's first strike, its first turn - +0x14 1, +0x10 0)
    if (!sure) {
        int mean = 0, monsters = 0;
        levels(mean, monsters);
        static const int kThresholds[3] = {-50, -1, 49}, kChance[4] = {40, 50, 60, 70};
        int i = 0;
        while (i < 3 && kThresholds[i] < mean - monsters) ++i; // (CheckResult)
        sure = rand_.below(100) < kChance[i];
    }
    return escaped_ = sure;
}

void BattleRules::checkDrops(const Fighter& monster, const BattleData::Monster& m) {
    int mean = 0, monsters = 0;
    levels(mean, monsters);
    static const int kThresholds[3] = {-5, 0, 4}, kChance[4] = {20, 30, 40, 50};
    int i = 0;
    while (i < 3 && kThresholds[i] < mean - monsters) ++i; // (CheckResult)
    const int band = monster.level < 20 ? 0 : monster.level < 40 ? 1 : 2; // (BtlUtilData::GetDropIndex)
    // the item: ItemUp (skill 3, 3) of either +20 in 100; RareGetter (3, 4) the first's - either's,
    // a pair - 45 in 90 the rare one
    const Fighter &a = fighters_[0], &b = fighters_[1];
    const bool itemUp = (a.present && a.has(3, 3)) || (b.present && b.has(3, 3));
    const bool rare = (a.present && a.has(3, 4)) || (a.partner >= 0 && b.present && b.has(3, 4));
    if (rand_.below(100) < kChance[i] + (itemUp ? 20 : 0)) {
        const int item = rand_.below(90) < (rare ? 45 : 30) ? m.rareDrops[band] : m.drops[band];
        if (item > 0 && item < 300 && itemCount(item) + drops_[item] < 99) ++drops_[item];
    }
    // the sopia
    const int s = m.sopia;
    if (s > 0 && s < 32 && monster.level >= m.sopiaLevel && !(sopiaOwned_ >> s & 1) && !sopiaDrops_[s] && rand_.below(100) < kChance[i])
        sopiaDrops_[s] = true;
}

// BtlActionCtrl::CheckSteal (a command of kind 29 done): of its two targets, in an order BtlRand(100)
// under 50 keeps, each monster struck - not blocked - while nothing has been taken: one with
// nothing (+0xa8 0) or stolen from already "nothing"; else the Luck apart (the actor's, a pair's
// mean, less the target's: past -101 / -50 / -1 / 49 / 100) 40 .. 90 in 100, +20 with skill (5, 1)
// on either, takes: the rare one 45 in 90 with RareGetter (3, 4) on either, else 30 - by its level
// as the drops -, short of 99 had; a miss "Steal failed!"
void BattleRules::steal(const Order& o, std::vector<Event>& out, size_t first) {
    std::vector<int> targets;
    for (size_t k = first; k < out.size(); ++k)
        if (std::find(targets.begin(), targets.end(), out[k].target) == targets.end() && targets.size() < 2) targets.push_back(out[k].target);
    while (targets.size() < 2) targets.push_back(-1);
    if (rand_.below(100) >= 50) std::swap(targets[0], targets[1]);
    unsigned flags = 0;
    int item = 0;
    const Fighter& a = fighters_[size_t(o.actor)];
    const bool pair = isPairAction(o.actor);
    for (int t : targets) {
        if (t < 2 || flags & 0x20) continue;
        Fighter& tf = fighters_[size_t(t)];
        const BattleData::Monster* m = tf.monster;
        const Event* ev = nullptr;
        for (size_t k = first; k < out.size(); ++k)
            if (out[k].target == t) ev = &out[k];
        if (!m || !ev || !ev->hit || ev->blocked) continue;
        if (m->steals[0] == 0) tf.stolen = true;
        flags &= ~0xc0u;
        if (!tf.stolen) {
            int luck = param(o.actor, 4);
            if (pair) luck = (luck + param(a.partner, 4)) / 2;
            static const int kThresholds[5] = {-101, -50, -1, 49, 100}, kChance[6] = {40, 50, 60, 70, 80, 90};
            int i = 0;
            while (i < 5 && kThresholds[i] < luck - param(t, 4)) ++i; // (CheckResult)
            const bool thief = a.has(5, 1) || (pair && fighters_[size_t(a.partner)].has(5, 1)); // (HasPair 5, 1)
            if (rand_.below(100) >= kChance[i] + (thief ? 20 : 0)) {
                flags |= 0x80;
                continue;
            }
            tf.stolen = true;
            const bool rare = (fighters_[0].present && fighters_[0].has(3, 4)) || (fighters_[1].present && fighters_[1].has(3, 4));
            const int band = tf.level < 40 ? tf.level / 20 : 2;
            const int got = rand_.below(90) < (rare ? 45 : 30) ? m->rareSteals[band] : m->steals[band];
            if (got > 0 && got < 300 && itemCount(got) < 99) {
                ++items_[got], item = got, flags |= 0x20;
                continue;
            }
        }
        flags |= 0x40;
    }
    Event& e = out[first];
    if (flags & 0x20) e.stealNote = 63, e.stolen = item;
    else if (flags & 0x40) e.stealNote = 64;
    else if (flags & 0x80) e.stealNote = 65;
}

// BtlCalc::BadStatus: whether bad state k (0 poison, 1 blind, 2 seal, 3 the action's cancel, 4 the
// fifth) takes - the command's (+0x50 + k is 1), or for a physical one the attacker's (its
// partner's in a pair) auto skill lending it (skill group -1, bit k); `chance` in 100,
// `breakChance` in its side's turn break; the target resisting halves it, immune none
bool BattleRules::badStatus(int actor, int target, const BattleData::Command& c, int k, int breakChance, int chance) {
    const Fighter& a = fighters_[size_t(actor)];
    const bool inflicts = c.bad[k] == 1;
    if (!inflicts) {
        if (c.magic != 0) return false;
        const bool lent = (a.skills[0] >> k & 1u) || (isPairAction(actor) && (fighters_[size_t(a.partner)].skills[0] >> k & 1u));
        if (!lent) return false;
    }
    if (breakBonus(actor)) chance = breakChance;
    const int r = k < 5 ? fighters_[size_t(target)].stateResist[k] : 0; // (+0x43: the first five)
    if (r == 2) chance = 0, resisted_ = true; // (immune: the announcement's bit, and the roll all the same)
    else if (r == 1) chance /= 2;
    return int(rand_.below(100)) < chance; // (BtlRand(100) once past the command's own test, at 0 too)
}

// BtlActionCtrl::CalcStatus on one hit (or a states' command's target): CheckBadStatus,
// CheckCureStatus, CheckParamStatus, CheckSpecialStatus, CheckAttachTarget - each noting its
// announcement (announcebattle: the one hit's name the %s; a state on the party, one on a monster)
void BattleRules::calcStatus(int actor, int target, const BattleData::Command& c, Event& e) {
    Fighter& t = fighters_[size_t(target)];
    if (!t.alive) return;
    const Fighter& a = fighters_[size_t(actor)];
    const bool party = target < 2;
    const int bonus = (a.has(5, 5) || (isPairAction(actor) && fighters_[size_t(a.partner)].has(5, 5))) ? 1 : 0; // (HasPair 5, 5)
    auto note = [&](int id) { if (id > 0) e.notes.push_back({id, target}); };
    // the states' length by the command (+0x6c / +0x6d): one use, a turn, turns, for good
    auto length = [&](int& turns, int& count) {
        turns = count = 0;
        if (c.durationMode == 1) count = 1;
        else if (c.durationMode == 2) turns = 1;
        else if (c.durationMode == 3) turns = c.turns + bonus;
    };
    // CheckBadStatus: death (slot 3, 70 / 50 - on a blow not blocked, +0xf7b: +0xf7a set, the
    // battle post's +0x118 bit 2, and the rest not rolled; CheckDead then takes its HP to 0), else
    // poison, blind, seal (100 / 80; the command's turns, else 3), the next turn's action cancelled
    // (state 3, a turn), then time stopped and the seals (100 / 100: the command's turns)
    bool took[5] = {}, resisted[3] = {};
    if (badStatus(actor, target, c, 3, 70, 50) && !e.blocked) t.canceled = took[3] = true;
    for (int k = 0; k < 3 && !took[3]; ++k)
        if (!t.hasState(k)) {
            resisted_ = false;
            if (badStatus(actor, target, c, k, 100, 80)) t.addState(k, (c.bad[k] == 1 ? c.turns : 3) + bonus, 0), took[k] = true;
            if (resisted_) resisted[k] = true;
        }
    if (!took[3] && !t.hasState(3) && badStatus(actor, target, c, 4, 100, 80)) t.addState(3, 1, 0), took[4] = true;
    // (ShowAnnounceStatus1: more than one of poison, blind, seal "hit with status effects", else
    // the first of poison, blind, (the cancel: none, nor the rest), seal, state 3 - the party's
    // announcement or a monster's -, then the first resisted)
    if (took[0] + took[1] + took[2] > 1) note(0x58);
    else {
        static const int kBadNote[3][2] = {{0x1e, 0x19}, {0x1f, 0x1a}, {0x20, 0x1b}};
        if (took[0]) note(kBadNote[0][party ? 0 : 1]);
        else if (took[1]) note(kBadNote[1][party ? 0 : 1]);
        else if (took[3]) {
        } else if (took[2]) note(kBadNote[2][party ? 0 : 1]);
        else if (took[4]) note(party ? 0x1d : 0x18);
        if (resisted[0]) note(0x21);
        else if (resisted[1]) note(0x22);
        else if (resisted[2]) note(0x23);
    }
    // (0x525d38: the command's byte, the state, ShowAnnounceStatus3's announcement)
    static const int kMore[5][3] = {{5, 21, 0x59}, {6, 22, 0x52}, {7, 23, 0x20}, {8, 25, 0x54}, {9, 24, 0x56}};
    for (const auto& m : kMore)
        if (!took[3] && !t.hasState(m[1]) && badStatus(actor, target, c, m[0], 100, 100))
            t.addState(m[1], c.turns + bonus, 0), note(m[1] == 23 && !party ? 0x1b : m[2]);
    // CheckCureStatus: +0x50 + k of 2 cures it
    for (int k = 0; k < 3; ++k)
        if (c.bad[k] == 2 && t.hasState(k)) t.clearState(k);
    // CheckParamStatus: +0x5c + k - 1 lowers (a raise there undone), 2 raises (a lowering undone)
    static const int kUp[8] = {0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0, 0x2f, 0x2e}, kDown[8] = {0x31, 0x32, 0x33, 0x34, 0x35, 0, 0, 0},
                     kBack[8] = {0x36, 0x37, 0x38, 0x39, 0x3a, 0, 0, 0};
    for (int k = 0; k < 8; ++k) {
        const int up = 5 + k, down = 13 + k;
        int turns, count;
        length(turns, count);
        if (c.change[k] == 1) {
            if (t.hasState(up)) t.clearState(up);
            else if (!t.hasState(down)) t.addState(down, turns, count), note(kDown[k]);
        } else if (c.change[k] == 2) {
            if (t.hasState(down)) t.clearState(down), note(kBack[k]);
            else if (!t.hasState(up)) t.addState(up, turns, count), note(kUp[k]);
        }
    }
    // CheckSpecialStatus: +0x64's bit b the state 26 + b (0x535c08, with its announcement's bit -
    // ShowAnnounceStatus3's: 26..28 counters, 29 a magic barrier, 30 provoking, 31 blocking
    // attacks, 32 sure criticals, 33 revived once, 35 physical strength doubled, 37 thrown back,
    // 38..40 EXP / SP / Oz doubled)
    static const int kSpecialNote[15] = {0, 0, 0, 0x3e, 0x3d, 0, 0x30, 0x3c, 0, 0x3b, 0, 0, 0x26, 0x27, 0x28};
    for (int b = 0; b < 15; ++b)
        if (c.special >> b & 1u) {
            int turns, count;
            length(turns, count);
            t.addState(26 + b, turns, count), note(kSpecialNote[b]);
        }
    // CheckAttachTarget: +0x70 1..3 lends that element, 4 takes it
    if (c.attach >= 1 && c.attach <= 3) t.element = c.attach, note(0x41 + c.attach);
    else if (c.attach == 4) t.element = 0;
}

// (Cr3BattleEvent_Invoke(0): each one alive, state 33 - back up once when downed - cleared)
void BattleRules::clearStates() {
    for (Fighter& f : fighters_)
        if (f.present && f.alive) f.clearState(33);
}

} // namespace cr2
