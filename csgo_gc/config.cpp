#include "stdafx.h"
#include "config.h"
#include "keyvalue.h"
#include "random.h"
#include "remote_store.h"

constexpr const char *ConfigFilePath = "csgo/gc/config.vt";

// удалось ли прочитать config.vt при создании настроек (с сайта файл может прийти позже, если сайт был недоступен)
static bool s_configLoadedFromFile = false;

static GCConfig &ConfigInstance()
{
    static GCConfig instance;
    return instance;
}

const GCConfig &GetConfig()
{
    return ConfigInstance();
}

bool ReloadConfigIfChanged()
{
    static bool known = false;
    static uint64_t knownStamp;

    uint64_t stamp;
    if (!FileStamp(ConfigFilePath, stamp))
    {
        // no file, keep what we have
        return false;
    }

    if (!known)
    {
        known = true;
        knownStamp = stamp;

        // config.vt живёт на сайте: если при запуске его получить не удалось, применяем, как только он дошёл
        if (s_configLoadedFromFile || !RemoteStore::IsRemotePath(ConfigFilePath))
        {
            return false;
        }
    }
    else
    {
        if (stamp == knownStamp)
        {
            return false;
        }
        knownStamp = stamp;
    }

    // a half edited file must not reset everything to defaults
    KeyValue check{ "config" };
    if (!check.ParseFromFile(ConfigFilePath))
    {
        Platform::Print("config: %s changed but doesn't parse, keeping the old values\n", ConfigFilePath);
        return false;
    }

    ConfigInstance() = GCConfig{};
    return true;
}

// a number, or "inf" for a cooldown that never ends
static void ReadDuration(const KeyValue &kv, const char *name, uint32_t &value, bool &infinite)
{
    std::string text{ kv.GetString(name, std::string_view{}) };
    for (char &c : text)
    {
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }

    if (text == "inf" || text == "infinite" || text == "forever")
    {
        infinite = true;
        return;
    }

    value = kv.GetNumber(name, value);
}

static void ReadMatchBanRule(const KeyValue &kv, MatchBanRule &rule)
{
    rule.enabled = kv.GetNumber("enabled", rule.enabled);
    rule.infinite = false;
    ReadDuration(kv, "seconds", rule.seconds, rule.infinite);
    ReadDuration(kv, "minutes", rule.minutes, rule.infinite);
    ReadDuration(kv, "hours", rule.hours, rule.infinite);
    rule.reason = std::clamp<uint32_t>(kv.GetNumber("reason", rule.reason), 1, 14);
    rule.kick = kv.GetNumber("kick", rule.kick);
}

GCConfig::GCConfig()
{
    KeyValue config{ "config" };

    if (!config.ParseFromFile(ConfigFilePath))
    {
        return;
    }
    s_configLoadedFromFile = true;

    m_logOutput = config.GetNumber("log_output", m_logOutput);

    m_appIdOverride = config.GetNumber("appid_override", m_appIdOverride);
    m_showCsgoGCServersOnly = config.GetNumber("show_csgo_gc_servers_only", m_showCsgoGCServersOnly);
    m_overwatchEnabled = config.GetNumber("overwatch_enabled", m_overwatchEnabled);

    const KeyValue *rcon = config.GetSubkey("rcon");
    if (rcon)
    {
        m_rconEnabled = rcon->GetNumber("enabled", m_rconEnabled);
        m_rconBindAddress = rcon->GetString("bind_address", m_rconBindAddress);
        m_rconPort = rcon->GetNumber("port", m_rconPort);
        m_rconPassword = rcon->GetString("password", m_rconPassword);
    }

    const KeyValue *ranks = config.GetSubkey("ranks");
    if (ranks)
    {
        m_competitiveRank = ranks->GetNumber("competitive_rank", m_competitiveRank);
        m_competitiveWins = ranks->GetNumber("competitive_wins", m_competitiveWins);

        m_wingmanRank = ranks->GetNumber("wingman_rank", m_wingmanRank);
        m_wingmanWins = ranks->GetNumber("wingman_wins", m_wingmanWins);

        m_dangerZoneRank = ranks->GetNumber("dangerzone_rank", m_dangerZoneRank);
        m_dangerZoneWins = ranks->GetNumber("dangerzone_wins", m_dangerZoneWins);
    }

    m_destroyUsedItems = config.GetNumber("destroy_used_items", m_destroyUsedItems);
    m_storeAllCases = config.GetNumber("store_all_cases", m_storeAllCases);
    m_storeHideIndividualItems = config.GetNumber("store_hide_individual_items", m_storeHideIndividualItems);
    if (const KeyValue *storeContainers = config.GetSubkey("store_containers"))
    {
        m_storeWeaponCases = storeContainers->GetNumber("weapon_cases", m_storeWeaponCases);
        m_storeSouvenirPackages = storeContainers->GetNumber("souvenir_packages", m_storeSouvenirPackages);
        m_storeCapsules = storeContainers->GetNumber("capsules", m_storeCapsules);
        m_storeOtherContainers = storeContainers->GetNumber("other", m_storeOtherContainers);
    }
    m_customCasePreviews = config.GetNumber("custom_case_previews", m_customCasePreviews);
    m_goldTradeUpRecipes = config.GetNumber("gold_tradeup_recipes", m_goldTradeUpRecipes);
    m_careerTracking = config.GetNumber("career_tracking", m_careerTracking);
    m_botNames = config.GetNumber("bot_names", m_botNames);
    m_botPersonalities = config.GetNumber("bot_personalities", m_botPersonalities);
    m_hideBotTag = config.GetNumber("hide_bot_tag", m_hideBotTag);
    m_matchEndScreens = config.GetNumber("end_of_match_screens", m_matchEndScreens);
    m_botPing = config.GetNumber("bot_ping", m_botPing);
    m_botAvatars = config.GetNumber("bot_avatars", m_botAvatars);
    m_botClanTags = config.GetNumber("bot_clan_tags", m_botClanTags);
    m_inventoryRefreshFix = config.GetNumber("inventory_refresh_fix", m_inventoryRefreshFix);
    m_restoreHowl = config.GetNumber("restore_howl", m_restoreHowl);
    m_matchEndSeconds = std::clamp<int>(config.GetNumber("end_of_match_seconds", m_matchEndSeconds), 0, 300);
    m_botDifficultyByRank = config.GetNumber("bot_difficulty_by_rank", m_botDifficultyByRank);
    m_viewmodelRange = std::clamp(config.GetNumber("viewmodel_range", m_viewmodelRange), 1.0f, 100.0f);
    m_tradeUpMixStatTrak = config.GetNumber("tradeup_mix_stattrak", m_tradeUpMixStatTrak);
    m_primeStatus = config.GetNumber("prime_status", m_primeStatus);
    m_primeStatus = config.GetNumber("has_prime", m_primeStatus); // same switch, the newer name

    std::string_view musicKitStatTrak =
        config.GetString("music_kit_stattrak", std::string_view{});
    if (musicKitStatTrak == "always")
    {
        m_musicKitStatTrakGate = MusicKit::StatTrakGate::Always;
    }
    else if (musicKitStatTrak == "competitive" || musicKitStatTrak.empty())
    {
        m_musicKitStatTrakGate = MusicKit::StatTrakGate::CompetitiveRuleset;
    }
    else
    {
        Platform::Print("config: unknown music_kit_stattrak value '%.*s', using competitive\n",
            static_cast<int>(musicKitStatTrak.size()),
            musicKitStatTrak.data());
        m_musicKitStatTrakGate = MusicKit::StatTrakGate::CompetitiveRuleset;
    }

    const KeyValue *rarityWeights = config.GetSubkey("rarity_weights");
    if (rarityWeights)
    {
        m_rarityWeights.clear();
        m_rarityWeights.reserve(rarityWeights->SubkeyCount());

        for (const KeyValue &subkey : *rarityWeights)
        {
            RarityWeight weight;
            weight.rarity = FromString<uint32_t>(subkey.Name());
            weight.weight = FromString<float>(subkey.String());
            m_rarityWeights.push_back(weight);
        }
    }

    const KeyValue *matchDrops = config.GetSubkey("match_drops");
    if (matchDrops)
    {
        m_matchDrops.enabled = matchDrops->GetNumber("enabled", m_matchDrops.enabled);
        m_matchDrops.dropChance = std::clamp(matchDrops->GetNumber("drop_chance", m_matchDrops.dropChance), 0.0f, 1.0f);
        m_matchDrops.caseChance = std::clamp(matchDrops->GetNumber("case_chance", m_matchDrops.caseChance), 0.0f, 1.0f);
        m_matchDrops.customCaseChance = std::clamp(matchDrops->GetNumber("custom_case_chance", m_matchDrops.customCaseChance), 0.0f, 1.0f);
        m_matchDrops.dropsPerMatch = std::clamp<uint32_t>(matchDrops->GetNumber("drops_per_match", m_matchDrops.dropsPerMatch), 1, 20);

        const KeyValue *skinWeights = matchDrops->GetSubkey("skin_rarity_weights");
        if (skinWeights)
        {
            m_matchDrops.skinRarityWeights.clear();
            for (const KeyValue &subkey : *skinWeights)
            {
                RarityWeight weight;
                weight.rarity = FromString<uint32_t>(subkey.Name());
                weight.weight = FromString<float>(subkey.String());
                m_matchDrops.skinRarityWeights.push_back(weight);
            }
        }
    }

    m_itemDeleteMenu = config.GetNumber("item_delete_menu", m_itemDeleteMenu);

    if (const KeyValue *rank = config.GetSubkey("rank_system"))
    {
        m_rankSystem.enabled = rank->GetNumber("enabled", m_rankSystem.enabled);
        m_rankSystem.winPoints = rank->GetNumber("win_points", m_rankSystem.winPoints);
        m_rankSystem.lossPoints = rank->GetNumber("loss_points", m_rankSystem.lossPoints);
        m_rankSystem.scoreboard = rank->GetNumber("scoreboard", m_rankSystem.scoreboard);
        m_rankSystem.startRank = std::clamp<uint32_t>(rank->GetNumber("start_rank", m_rankSystem.startRank), 1, 18);
    }

    if (const KeyValue *xp = config.GetSubkey("xp"))
    {
        m_xpConfig.enabled = xp->GetNumber("enabled", m_xpConfig.enabled);
        m_xpConfig.perKill = xp->GetNumber("per_kill", m_xpConfig.perKill);
        m_xpConfig.perHeadshot = xp->GetNumber("per_headshot", m_xpConfig.perHeadshot);
        m_xpConfig.perMvp = xp->GetNumber("per_mvp", m_xpConfig.perMvp);
        m_xpConfig.perPlant = xp->GetNumber("per_plant", m_xpConfig.perPlant);
        m_xpConfig.perDefuse = xp->GetNumber("per_defuse", m_xpConfig.perDefuse);
        m_xpConfig.perMatch = xp->GetNumber("per_match", m_xpConfig.perMatch);
        m_xpConfig.perLevel = std::max<uint32_t>(1, xp->GetNumber("per_level", m_xpConfig.perLevel));
        m_xpConfig.levelUpDrops = xp->GetNumber("level_up_drops", m_xpConfig.levelUpDrops);
    }

    const KeyValue *botSkins = config.GetSubkey("bot_skins");
    if (botSkins)
    {
        m_botSkins.enabled = botSkins->GetNumber("enabled", m_botSkins.enabled);
        m_botSkins.knives = botSkins->GetNumber("knives", m_botSkins.knives);
    }

    m_botChat.enabled = config.GetNumber("bot_chat", m_botChat.enabled);

    if (const KeyValue *rewards = config.GetSubkey("career_rewards"))
    {
        m_careerRewards.caseAchievementsPercent = rewards->GetNumber("case_achievements_percent", m_careerRewards.caseAchievementsPercent);
        m_careerRewards.matchAchievementsPercent = rewards->GetNumber("match_achievements_percent", m_careerRewards.matchAchievementsPercent);
        m_careerRewards.goalPercent = rewards->GetNumber("collection_goal_percent", m_careerRewards.goalPercent);
    }

    m_vacBanned = config.GetNumber("vac_banned", m_vacBanned);

    m_gameUpdate = config.GetNumber("game_update", m_gameUpdate);
    ReadDuration(config, "ban_seconds", m_banSeconds, m_banInfinite);
    ReadDuration(config, "ban_minutes", m_banMinutes, m_banInfinite);
    ReadDuration(config, "ban_hours", m_banHours, m_banInfinite);
    m_banReason = config.GetNumber("ban_reason", m_banReason);
    if (m_banReason < 1)
    {
        m_banReason = 1;
    }
    else if (m_banReason > 14)
    {
        m_banReason = 14;
    }
    m_liveReload = config.GetNumber("live_reload", m_liveReload);
    m_haveConnection = config.GetNumber("have_connection", m_haveConnection);
    m_fakeMM = config.GetNumber("fake_mm", m_fakeMM);
    m_localServersOfficial = config.GetNumber("local_servers_official", m_localServersOfficial);
    m_statTrakKills = config.GetNumber("stattrak_kills", m_statTrakKills);
    m_caseOpenDelay = std::clamp(config.GetNumber("case_open_delay", m_caseOpenDelay), 0.0f, 10.0f);

    {
        std::string major{ config.GetString("store_major", std::string_view{}) };
        for (char &c : major)
        {
            c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
        }
        if (major == "latest")
        {
            m_storeMajor = 21;
        }
        else if (!major.empty())
        {
            m_storeMajor = std::min<uint32_t>(config.GetNumber("store_major", m_storeMajor), 40);
        }
    }

    if (const KeyValue *bans = config.GetSubkey("match_bans"))
    {
        m_matchBans.enabled = bans->GetNumber("enabled", m_matchBans.enabled);
        m_matchBans.roundStartSeconds = bans->GetNumber("round_start_seconds", m_matchBans.roundStartSeconds);
        static constexpr const char *RuleNames[] = { "leave_match", "team_kill_round_start", "team_kill" };
        for (size_t i = 0; i < std::size(RuleNames); i++)
        {
            if (const KeyValue *rule = bans->GetSubkey(RuleNames[i]))
            {
                ReadMatchBanRule(*rule, m_matchBans.rules[i]);
            }
        }
    }

    if (const KeyValue *operation = config.GetSubkey("operation"))
    {
        m_operation.active = operation->GetNumber("active", m_operation.active);
        m_operation.instantMissions = operation->GetNumber("instant_missions", m_operation.instantMissions);
        m_operation.missionStars = operation->GetNumber("mission_stars", m_operation.missionStars);
        m_operation.tierUnlocked = operation->GetNumber("tier_unlocked", m_operation.tierUnlocked);
        m_operation.premiumTiers = operation->GetNumber("premium_tiers", m_operation.premiumTiers);
        m_operation.missionsCompleted = operation->GetNumber("missions_completed", m_operation.missionsCompleted);
        m_operation.stars = operation->GetNumber("stars", m_operation.stars);
        m_operation.activeMission = operation->GetNumber("active_mission", m_operation.activeMission);
        m_operation.freePurchases = operation->GetNumber("free_purchases", m_operation.freePurchases);
    }

    // the star shop is the operation's store: it follows operation { active }
    m_starShop.enabled = m_operation.active;
    m_starShop.operationActive = m_operation.active;
    m_commendedFriendly = config.GetNumber("cmd_friendly", m_commendedFriendly);
    m_commendedTeaching = config.GetNumber("cmd_teaching", m_commendedTeaching);
    m_commendedLeader = config.GetNumber("cmd_leader", m_commendedLeader);
    m_level = config.GetNumber("player_level", m_level);
    m_xp = config.GetNumber("player_cur_xp", m_xp);
}

float GCConfig::GetRarityWeight(uint32_t rarity) const
{
    for (const RarityWeight &weight : m_rarityWeights)
    {
        if (weight.rarity == rarity)
        {
            return weight.weight;
        }
    }

    return 0;
}
