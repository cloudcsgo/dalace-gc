#pragma once

#include "gc_const_csgo.h"
#include "item_schema.h" // rarity constants
#include "music_kit.h"

struct RarityWeight
{
    uint32_t rarity;
    float weight;
};

// case opening pity: the gold chance climbs after softStart gold-less cases
// and the guaranteedAt-th gold-less case is always a gold
struct CasePityConfig
{
    bool enabled{ true };
    uint32_t softStart{ 25 };
    uint32_t guaranteedAt{ 50 };
    // while waiting for a gold, Restricted/Classified/Covert get more likely:
    // their weight is multiplied by up to this much, climbing steadily from
    // the first gold-less case to guaranteed_at (1 = no boost)
    std::vector<RarityWeight> rarityBoost{
        { 4, 3.0f }, // restricted (purple)
        { 5, 5.0f }, // classified (pink)
        { 6, 8.0f }, // covert (red)
    };
};

// end-of-match item drops, modeled on old CS:GO weekly drops
struct MatchDropConfig
{
    bool enabled{ true };
    float dropChance{ 1.0f }; // chance of a drop when a match ends
    float caseChance{ 0.35f }; // chance that a drop is a case rather than a skin
    float customCaseChance{ 0.5f }; // chance that a dropped case is one from custom_cases.vt
    uint32_t dropsPerMatch{ 1 }; // separate drops rolled when a match ends
    // skin drop rarity weights (old CS:GO drops were almost always Consumer/Industrial)
    std::vector<RarityWeight> skinRarityWeights{
        { ItemSchema::RarityCommon, 45 },
        { ItemSchema::RarityUncommon, 30 },
        { ItemSchema::RarityRare, 17 },
        { ItemSchema::RarityMythical, 6 },
        { ItemSchema::RarityLegendary, 1.5f },
        { ItemSchema::RarityAncient, 0.5f },
    };
};

// experience earned from playing (bot matches too). every xpPerLevel fills a
// player level and a level-up can drop an item. max level can be reset for a
// service medal, like the real game
// competitive ranks, Silver I (1) to The Global Elite (18). a won match in a competitive, wingman or danger zone
// match earns rank points and a lost one costs some; every rank needs more points than the one before
struct RankSystemConfig
{
    bool enabled{ true };
    uint32_t winPoints{ 25 };
    uint32_t lossPoints{ 15 };
    uint32_t startRank{ 1 };
    // show your rank and level, and bots near yours, on the scoreboard (Tab) in competitive and wingman matches
    bool scoreboard{ true };
};

struct XpConfig
{
    bool enabled{ true };
    uint32_t perKill{ 5 };
    uint32_t perHeadshot{ 3 }; // on top of the kill
    uint32_t perMvp{ 25 };
    uint32_t perPlant{ 25 };
    uint32_t perDefuse{ 25 };
    uint32_t perMatch{ 600 };
    uint32_t perLevel{ 5000 };
    bool levelUpDrops{ true };
};

// stars earned from playing, spent in the Case Store. a case (or other
// container) costs casePrice stars with its key included
struct StarShopConfig
{
    bool enabled{ true };
    uint32_t casePrice{ 10 };
    uint32_t capsulePrice{ 5 };
    uint32_t souvenirPrice{ 25 };
    uint32_t customCasePrice{ 100 }; // cases from custom_cases.vt
    uint32_t agentPrice{ 50 }; // a random agent
    // how many of each the star store sells, newest first (0 = all of them).
    // the rest can only be found through match drops
    uint32_t maxCases{ 12 };
    uint32_t maxCapsules{ 10 };
    uint32_t maxSouvenirPackages{ 0 };
    // how many sticker capsules SkinStop lists: the most popular ones (0 = all of them)
    uint32_t shopCapsules{ 20 };
    // make the game think the operation is running so its page shows
    // (moves quest_schedule's start in items_game.txt)
    bool operationActive{ true };

    // what deleting a skin pays, by rarity (0 = pays nothing). only skins, knives and
    // gloves are bought back; cases, stickers, agents and the like pay nothing
    bool sellEnabled{ true };
    uint32_t sellConsumer{ 1 };
    uint32_t sellIndustrial{ 2 };
    uint32_t sellMilSpec{ 5 };
    uint32_t sellRestricted{ 10 };
    uint32_t sellClassified{ 25 };
    uint32_t sellCovert{ 50 };
    uint32_t sellKnifeOrGlove{ 150 };
    // stickers, patches and graffiti pay this percent of the skin price of the same rarity
    uint32_t sellStickerPercent{ 50 };
    uint32_t sellMusicKit{ 10 };
    // cases, capsules, souvenir packages and agents pay this percent of what the star store charges for them
    uint32_t sellContainerPercent{ 30 };
    uint32_t sellAgentPercent{ 50 };
    uint32_t perKill{ 1 };
    uint32_t perHeadshot{ 1 }; // on top of the kill
    uint32_t perMvp{ 3 };
    uint32_t perPlant{ 2 };
    uint32_t perDefuse{ 3 };
    uint32_t perMatch{ 5 }; // finishing a match
};

// random popular skins for bots, set on their weapons by a hook in server.dll
// (listen servers, i.e. bot matches started from the game; experimental)
struct BotSkinsConfig
{
    bool enabled{ false };
    bool knives{ true }; // also give bots a themed knife (off: weapon skins only)
};

// how much of the career's star rewards are paid, in percent. opening cases is what most of the achievements and the
// collection goals are about, and the stars they pay buy more cases, so those pay less
struct CareerRewardsConfig
{
    uint32_t caseAchievementsPercent{ 15 }; // cases, pulls, golds, knives and gloves, collecting, trade-ups
    uint32_t matchAchievementsPercent{ 100 }; // matches (kills, MVPs, ...) and stars earned
    uint32_t goalPercent{ 30 }; // a completed collection
};

struct BotChatConfig
{
    bool enabled{ false };
};

// a cooldown that never ends is this long (the game counts it down from now)
constexpr uint32_t InfiniteBanSeconds = 315360000;

enum class MatchBanRuleId : uint32_t
{
    LeaveMatch, // left a competitive or wingman match before it ended
    TeamKillRoundStart, // killed a teammate in the first seconds of a round
    TeamKill, // killed a teammate any other time
    Count
};

// a cooldown the game gives for something done in a match
struct MatchBanRule
{
    bool enabled{ true };
    uint32_t seconds{ 0 };
    uint32_t minutes{ 0 };
    uint32_t hours{ 0 };
    bool infinite{ false };
    uint32_t reason{ 1 }; // 1-14, the game shows its own text for it
    bool kick{ false }; // throws the player out of the match as well

    uint64_t TotalSeconds() const
    {
        return infinite ? InfiniteBanSeconds : uint64_t(seconds) + uint64_t(minutes) * 60 + uint64_t(hours) * 3600;
    }
};

struct MatchBansConfig
{
    bool enabled{ true };
    uint32_t roundStartSeconds{ 15 }; // how long after the round goes live counts as "the start of the round"
    MatchBanRule rules[3]{
        { true, 0, 30, 0, false, 1, false }, // leave_match
        { true, 0, 60, 0, false, 3, true }, // team_kill_round_start
        { true, 0, 20, 0, false, 2, true }, // team_kill
    };
};

// the star shop's operation (Riptide): values written into the operation on the account. -1 = leave it as it is
struct OperationConfig
{
    bool active{ true }; // the operation and its store are on
    bool instantMissions{ false }; // picking a mission completes it right away (the example config turns it on)
    uint32_t missionStars{ 5 }; // the stars a mission gives when it completes
    int tierUnlocked{ -1 };
    int premiumTiers{ -1 };
    int missionsCompleted{ -1 };
    int stars{ -1 }; // the redeemable balance, the stars the operation store spends
    int activeMission{ -1 }; // the selected mission card
    bool freePurchases{ false }; // the operation store takes no stars for anything
};

// for Platform::Print calls
enum LogOutput
{
    LogOutputNone, // don't output anything
    LogOutputConsole, // game console
    LogOutputFile // game console and gc_log.txt
};

class GCConfig
{
public:
    GCConfig();

    // options used by platform layer (bruh)
    LogOutput GetLogOutput() const { return m_logOutput; }

    // options used by steam hook
    uint32_t AppIdOverride() const { return m_appIdOverride; }
    bool ShowCsgoGCServersOnly() const { return m_showCsgoGCServersOnly; }
    bool OverwatchEnabled() const { return m_overwatchEnabled; }
    bool RconEnabled() const { return m_rconEnabled; }
    const std::string &RconBindAddress() const { return m_rconBindAddress; }
    uint16_t RconPort() const { return m_rconPort; }
    const std::string &RconPassword() const { return m_rconPassword; }

    RankId CompetitiveRank() const { return m_competitiveRank; }
    int CompetitiveWins() const { return m_competitiveWins; }
    RankId WingmanRank() const { return m_wingmanRank; }
    int WingmanWins() const { return m_wingmanWins; }
    DangerZoneRankId DangerZoneRank() const { return m_dangerZoneRank; }
    int DangerZoneWins() const { return m_dangerZoneWins; }

    bool DestroyUsedItems() const { return m_destroyUsedItems; }
    bool StoreAllCases() const { return m_storeAllCases; }
    bool StoreWeaponCases() const { return m_storeWeaponCases; }
    bool StoreSouvenirPackages() const { return m_storeSouvenirPackages; }
    bool StoreCapsules() const { return m_storeCapsules; }
    bool StoreOtherContainers() const { return m_storeOtherContainers; }
    bool StoreHideIndividualItems() const { return m_storeHideIndividualItems; }
    bool CustomCasePreviews() const { return m_customCasePreviews; }
    bool GoldTradeUpRecipes() const { return m_goldTradeUpRecipes; }
    bool CareerTracking() const { return m_careerTracking; }
    bool BotNames() const { return m_botNames; }
    bool BotPersonalities() const { return m_botPersonalities; }
    bool HideBotTag() const { return m_hideBotTag; }
    bool MatchEndScreens() const { return m_matchEndScreens; }
    bool BotPing() const { return m_botPing; }
    bool BotAvatars() const { return m_botAvatars; }
    bool BotClanTags() const { return m_botClanTags; }
    bool InventoryRefreshFix() const { return m_inventoryRefreshFix; }
    int MatchEndSeconds() const { return m_matchEndSeconds; }
    bool RestoreHowl() const { return m_restoreHowl; }
    bool BotDifficultyByRank() const { return m_botDifficultyByRank; }
    bool CustomCaseCollections() const { return false; }
    float ViewmodelRange() const { return m_viewmodelRange; }
    bool TradeUpMixStatTrak() const { return m_tradeUpMixStatTrak; }

    MusicKit::StatTrakGate MusicKitStatTrakGate() const { return m_musicKitStatTrakGate; }

    // prime status shown to the game client, frozen at the configured value
    bool PrimeStatus() const { return m_primeStatus; }

    bool AccountStatus() const { return m_vacBanned; }

    // shows the game's own "update the game" banner
    bool GameUpdate() const { return m_gameUpdate; }

    // a matchmaking cooldown shown to the player: seconds + minutes, reason 1-14 picks the game's own text
    uint32_t BanSeconds() const { return m_banSeconds; }
    uint32_t BanMinutes() const { return m_banMinutes; }
    uint32_t BanHours() const { return m_banHours; }
    // "inf" in ban_seconds / ban_minutes / ban_hours: a cooldown that never ends (not a VAC ban)
    bool BanInfinite() const { return m_banInfinite; }
    uint32_t BanReason() const { return m_banReason; }

    // csgo/gc/config.vt and csgo/gc/inventory.vt are applied while the game runs
    bool LiveReload() const { return m_liveReload; }

    // the major the store shows (the game's "active tournament"): the event id, 18 is PGL Stockholm 2021,
    // 21 (the last CS:GO major, Paris 2023) is "latest"
    uint32_t StoreMajor() const { return m_storeMajor; }

    // 0 = the game has no connection to the game coordinator ("connecting to the CS:GO network"), 1 = connected
    bool HaveConnection() const { return m_haveConnection; }

    // FakeMM: the GC answers matchmaking start / stop (a search in progress, the VAC and unranked checks)
    // instead of staying silent, which makes the game say matchmaking is unavailable
    bool FakeMM() const { return m_fakeMM; }

    // the game treats a local (listen) server as an official one: sv_mmqueue_reservation gets the "Q" it looks for
    bool LocalServersOfficial() const { return m_localServersOfficial; }

    // a kill with a StatTrak weapon counts, a bot or anyone else. the gc counts it itself and drops the
    // counts the game server sends for weapons, so nothing is counted twice
    bool StatTrakKills() const { return m_statTrakKills; }

    // seconds the result of opening a case is held back, so the game plays the spin first (0 = at once)
    float CaseOpenDelay() const { return m_caseOpenDelay; }

    const OperationConfig &Operation() const { return m_operation; }
    const MatchBansConfig &MatchBans() const { return m_matchBans; }
    int CommendedFriendly() const { return m_commendedFriendly; }
    int CommendedTeaching() const { return m_commendedTeaching; }
    int CommendedLeader() const { return m_commendedLeader; }
    int Level() const { return m_level; }
    int Xp() const { return m_xp; }

    float GetRarityWeight(uint32_t rarity) const;

    const CasePityConfig &CasePity() const { return m_casePity; }
    const MatchDropConfig &MatchDrops() const { return m_matchDrops; }
    const StarShopConfig &StarShop() const { return m_starShop; }
    const XpConfig &XpRewards() const { return m_xpConfig; }
    const RankSystemConfig &RankSystem() const { return m_rankSystem; }
    const BotSkinsConfig &BotSkins() const { return m_botSkins; }
    const BotChatConfig &BotChat() const { return m_botChat; }
    const CareerRewardsConfig &CareerRewards() const { return m_careerRewards; }
    bool ItemDeleteMenu() const { return m_itemDeleteMenu; }

private:
    LogOutput m_logOutput{ LogOutputConsole };

    // actually default to 4465480 instead of 730, people are going to use old configs
    // and then wonder why the game doesn't work and open an issue on github otherwise
    uint32_t m_appIdOverride{ 4465480 };
    bool m_showCsgoGCServersOnly{ true };
    bool m_overwatchEnabled{ false };
    bool m_rconEnabled{ false };
    std::string m_rconBindAddress{ "127.0.0.1" };
    uint16_t m_rconPort{ 37016 };
    std::string m_rconPassword;

    RankId m_competitiveRank{ RankNone };
    int m_competitiveWins{ 0 };
    RankId m_wingmanRank{ RankNone };
    int m_wingmanWins{ 0 };
    DangerZoneRankId m_dangerZoneRank{ DangerZoneRankNone };
    int m_dangerZoneWins{ 0 };

    bool m_destroyUsedItems{ true };
    bool m_storeAllCases{ true };
    bool m_storeWeaponCases{ true };
    bool m_storeSouvenirPackages{ true };
    bool m_storeCapsules{ true };
    bool m_storeOtherContainers{ false };
    bool m_storeHideIndividualItems{ true };
    bool m_customCasePreviews{ false };
    bool m_goldTradeUpRecipes{ true };
    bool m_careerTracking{ true };
    bool m_botNames{ true };
    bool m_botPersonalities{ true };
    bool m_hideBotTag{ true };
    bool m_matchEndScreens{ true };
    bool m_botPing{ true };
    bool m_botAvatars{ true };
    bool m_botClanTags{ true };
    bool m_inventoryRefreshFix{ true };
    int m_matchEndSeconds{ 40 };
    bool m_restoreHowl{ true };
    bool m_botDifficultyByRank{ true };
    float m_viewmodelRange{ 1.0f };
    bool m_tradeUpMixStatTrak{ true };
    bool m_itemDeleteMenu{ true };

    // Music kit StatTrak follows competitive rules by default, matching the only
    // scope the official backend ever supported.
    MusicKit::StatTrakGate m_musicKitStatTrakGate{ MusicKit::StatTrakGate::CompetitiveRuleset };

    // accounts default to prime so existing clients keep their current behavior
    bool m_primeStatus{ true };

    bool m_vacBanned{ false };
    bool m_gameUpdate{ false };
    uint32_t m_banSeconds{ 0 };
    uint32_t m_banMinutes{ 0 };
    uint32_t m_banHours{ 0 };
    bool m_banInfinite{ false };
    uint32_t m_banReason{ 1 };
    bool m_liveReload{ true };
    uint32_t m_storeMajor{ 18 };
    bool m_haveConnection{ true };
    bool m_fakeMM{ true };
    bool m_localServersOfficial{ false };
    bool m_statTrakKills{ false };
    float m_caseOpenDelay{ 0.0f };
    OperationConfig m_operation;
    MatchBansConfig m_matchBans;
    int m_commendedFriendly{ 0 };
    int m_commendedTeaching{ 0 };
    int m_commendedLeader{ 0 };
    int m_level{ 0 };
    int m_xp{ 0 };
    XpConfig m_xpConfig;
    RankSystemConfig m_rankSystem;

    // default to valve weights
    std::vector<RarityWeight> m_rarityWeights{
        { ItemSchema::RarityCommon, 10000000 },
        { ItemSchema::RarityUncommon, 2000000 },
        { ItemSchema::RarityRare, 400000 },
        { ItemSchema::RarityMythical, 80000 },
        { ItemSchema::RarityLegendary, 16000 },
        { ItemSchema::RarityAncient, 3200 },
        { ItemSchema::RarityUnusual, 1280 },
    };

    CasePityConfig m_casePity;
    MatchDropConfig m_matchDrops;
    StarShopConfig m_starShop;
    BotSkinsConfig m_botSkins;
    BotChatConfig m_botChat;
    CareerRewardsConfig m_careerRewards;
};

const GCConfig &GetConfig();

// reads csgo/gc/config.vt again when it changed on disk (a file that doesn't parse is ignored).
// true when the new values were applied. call from the main thread only
bool ReloadConfigIfChanged();
