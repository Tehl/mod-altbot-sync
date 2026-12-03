#include "CatchUpCharacterManager.h"

#include "PlayerbotFactory.h"
#include "PlayerbotSpellRepository.h"
#include "SharedDefines.h"
#include "SpellMgr.h"

namespace
{
static constexpr uint32 SPELL_APPRENTICE_RIDING = 33388;
static constexpr uint32 SPELL_JOURNEYMAN_RIDING = 33391;
static constexpr uint32 SPELL_EXPERT_RIDING = 34090;
static constexpr uint32 SPELL_ARTISAN_RIDING = 34091;
static constexpr uint32 RIDING_RANK_APPRENTICE = 75;
static constexpr uint32 RIDING_RANK_JOURNEYMAN = 150;
static constexpr uint32 RIDING_RANK_EXPERT = 225;
static constexpr uint32 RIDING_RANK_ARTISAN = 300;

std::string FormatMountType(uint32 type)
{
    switch (type)
    {
        case 0:
            return "slow";
        case 1:
            return "fast";
        case 2:
            return "flying";
        case 3:
            return "fast flying";
        default:
            return "unknown";
    }
}
}  // namespace

std::unordered_map<uint32, uint32> CatchUpCharacterManager::bags_vanilla = {
    {6, 4238},    // Linen Bag
    {8, 4240},    // Woolen Bag
    {10, 4245},   // Small Silk Pack
    {12, 10050},  // Mageweave Bag
    {14, 14046},  // Runecloth Bag
    {16, 14155},  // Mooncloth Bag
    {18, 14156}   // Bottomless Bag
};

std::unordered_map<uint32, uint32> CatchUpCharacterManager::bags_tbc = {
    {16, 21841},  // Netherweave Bag
    {18, 21843},  // Imbued Netherweave Bag
    {20, 21876},  // Primal Mooncloth Bag
    {22, 38082},  // Gigantique Bag
};

std::unordered_map<uint32, uint32> CatchUpCharacterManager::bags_wotlk = {
    {20, 41599},  // Frostweave Bag
    {22, 41600},  // Glacial Bag
    {24, 51809}   // Portable Hole
};

CatchUpCharacterManager::CatchUpCharacterManager(Player* bot) : bot(bot) {}

void CatchUpCharacterManager::GiveLevel(Player* player)
{
    bot->GiveLevel(player->GetLevel());
    bot->SetUInt32Value(PLAYER_XP, 0);
}

void CatchUpCharacterManager::GiveAbilities()
{
    PlayerbotFactory factory(bot, bot->GetLevel());

    factory.InitSkills();
    factory.InitClassSpells();
    factory.InitAvailableSpells();
    factory.InitPet();
}

void CatchUpCharacterManager::GiveBags(Player* player)
{
    PlayerbotFactory factory(bot, bot->GetLevel());

    // ref PlayerbotFactory::InitBags
    for (uint8 targetBagSlot = INVENTORY_SLOT_BAG_START; targetBagSlot < INVENTORY_SLOT_BAG_END; ++targetBagSlot)
    {
        Item* playerBag = player->GetItemByPos(INVENTORY_SLOT_BAG_0, targetBagSlot);
        if (!playerBag)
        {
            LOG_INFO("module", "[catchup] Player has nothing equipped in bag slot {}", targetBagSlot);
            continue;
        }

        LOG_INFO("module", "[catchup] Player has {} {} equipped in bag slot {} with size {}",
                 playerBag->GetTemplate()->ItemId, playerBag->GetTemplate()->Name1, targetBagSlot,
                 playerBag->GetTemplate()->ContainerSlots);

        uint32 desiredBagSize = playerBag->GetTemplate()->ContainerSlots;
        uint32 desiredBagId = ChooseBagTypeBySize(desiredBagSize);

        if (desiredBagId == 0)
        {
            LOG_INFO("module", "[catchup] No suitable bags available at level {} for size {}", bot->GetLevel(),
                     desiredBagSize);
            continue;
        }

        LOG_INFO("module", "[catchup] Bag {} {} is available at level {} for size {}", desiredBagId,
                 sObjectMgr->GetItemTemplate(desiredBagId)->Name1, bot->GetLevel(), desiredBagSize);

        Item* botOldBag = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, targetBagSlot);
        if (botOldBag && (botOldBag->GetTemplate()->ItemId == desiredBagId ||
                          botOldBag->GetTemplate()->ContainerSlots > desiredBagSize))
        {
            LOG_INFO("module", "[catchup] Bot already has bag {} {} with size {}", botOldBag->GetTemplate()->ItemId,
                     botOldBag->GetTemplate()->Name1, botOldBag->GetTemplate()->ContainerSlots);
            continue;
        }

        ItemPosCountVec dest;
        if (bot->CanStoreNewItem(INVENTORY_SLOT_BAG_0, NULL_SLOT, dest, desiredBagId, 1) != EQUIP_ERR_OK)
        {
            LOG_INFO("module", "[catchup] Bot unable to store new item {} {}", desiredBagId,
                     sObjectMgr->GetItemTemplate(desiredBagId)->Name1);
            continue;
        }

        Item* botNewBag = bot->StoreNewItem(dest, desiredBagId, true);
        if (botNewBag == nullptr)
        {
            LOG_INFO("module", "[catchup] Bot failed to store new item {} {}", desiredBagId,
                     sObjectMgr->GetItemTemplate(desiredBagId)->Name1);
            continue;
        }

        uint8 storedItemBagSlot = botNewBag->GetBagSlot();
        uint8 storedItemSlot = botNewBag->GetSlot();

        LOG_INFO("module", "[catchup] New item {} {} was added to bag {} slot {}", desiredBagId,
                 sObjectMgr->GetItemTemplate(desiredBagId)->Name1, storedItemBagSlot, storedItemSlot);

        uint16 swapSourceLocation = ((storedItemBagSlot << 8) | storedItemSlot);
        uint16 swapTargetLocation = ((INVENTORY_SLOT_BAG_0 << 8) | targetBagSlot);
        bot->SwapItem(swapSourceLocation, swapTargetLocation);

        Item* itemAfterSwap = bot->GetItemByPos(storedItemBagSlot, storedItemSlot);
        if (itemAfterSwap)
        {
            LOG_INFO("module", "[catchup] Cleaning up item {} {} at bag {} slot {}",
                     itemAfterSwap->GetTemplate()->ItemId, itemAfterSwap->GetTemplate()->Name1, storedItemBagSlot,
                     storedItemSlot);

            bot->DestroyItem(storedItemBagSlot, storedItemSlot, true);
        }
        else
            LOG_INFO("module", "[catchup] Nothing to clean up at bag {} slot {}", storedItemBagSlot, storedItemSlot);
    }
}

uint32 CatchUpCharacterManager::ChooseBagTypeBySize(uint32 size)
{
    uint8 const botLevel = bot->GetLevel();

    if (botLevel > 70)
        if (auto res = bags_wotlk.find(size); res != bags_wotlk.end())
            return res->second;

    if (botLevel > 60)
        if (auto res = bags_tbc.find(size); res != bags_tbc.end())
            return res->second;

    if (auto res = bags_vanilla.find(size); res != bags_vanilla.end())
        return res->second;

    return 0;
}

void CatchUpCharacterManager::GiveMounts(Player* player)
{
    // catch up bot to player skill level
    uint32 const playerRidingSkill = player->GetPureSkillValue(SKILL_RIDING);

    if (playerRidingSkill >= RIDING_RANK_APPRENTICE)
        bot->learnSpell(SPELL_APPRENTICE_RIDING);
    if (playerRidingSkill >= RIDING_RANK_JOURNEYMAN)
        bot->learnSpell(SPELL_JOURNEYMAN_RIDING);
    if (playerRidingSkill >= RIDING_RANK_EXPERT)
        bot->learnSpell(SPELL_EXPERT_RIDING);
    if (playerRidingSkill >= RIDING_RANK_ARTISAN)
        bot->learnSpell(SPELL_ARTISAN_RIDING);

    // give a mount from each tier if the bot doesn't own one yet
    // ref: PlayerbotFactory.InitMounts
    uint32 const botRidingSkill = bot->GetPureSkillValue(SKILL_RIDING);
    if (botRidingSkill < RIDING_RANK_APPRENTICE)
    {
        LOG_INFO("module", "[catchup] Bot riding skill not high enough to need a mount");
        return;
    }

    std::map<uint8, std::map<uint32, std::vector<uint32>>> mounts;
    std::vector<uint32> slow, fast, fslow, ffast;

    switch (bot->getRace())
    {
        case RACE_HUMAN:
            slow = {470, 6648, 458, 472};
            fast = {23228, 23227, 23229};
            break;
        case RACE_ORC:
            slow = {6654, 6653, 580};
            fast = {23250, 23252, 23251};
            break;
        case RACE_DWARF:
            slow = {6899, 6777, 6898};
            fast = {23238, 23239, 23240};
            break;
        case RACE_NIGHTELF:
            slow = {10789, 8394, 10793};
            fast = {23219, 23220, 63637};
            break;
        case RACE_UNDEAD_PLAYER:
            slow = {17463, 17464, 17462};
            fast = {17465, 23246, 66846};
            break;
        case RACE_TAUREN:
            slow = {18990, 18989, 64657};
            fast = {23249, 23248, 23247};
            break;
        case RACE_GNOME:
            slow = {10969, 17453, 10873, 17454};
            fast = {23225, 23223, 23222};
            break;
        case RACE_TROLL:
            slow = {10796, 10799, 8395};
            fast = {23241, 23242, 23243};
            break;
        case RACE_DRAENEI:
            slow = {34406, 35711, 35710};
            fast = {35713, 35712, 35714};
            break;
        case RACE_BLOODELF:
            slow = {33660, 35020, 35022, 35018};
            fast = {35025, 35025, 35027};
            break;
        default:
            if (bot->GetTeamId() == TEAM_HORDE)
            {  // Orc mounts
                slow = {6654, 6653, 580};
                fast = {23250, 23252, 23251};
            }
            else  // Human mounts
            {
                slow = {470, 6648, 458, 472};
                fast = {23228, 23227, 23229};
            }
    }

    switch (bot->GetTeamId())
    {
        case TEAM_ALLIANCE:
            fslow = {32235, 32239, 32240};
            ffast = {32242, 32289, 32290, 32292};
            break;
        case TEAM_HORDE:
            fslow = {32244, 32245, 32243};
            ffast = {32295, 32297, 32246, 32296};
            break;
        default:
            break;
    }

    mounts[bot->getRace()][0] = slow;
    mounts[bot->getRace()][1] = fast;
    mounts[bot->getRace()][2] = fslow;
    mounts[bot->getRace()][3] = ffast;

    for (uint32 type = 0; type < 4; type++)
    {
        uint32 requiredSkill = (type + 1) * 75;
        if (botRidingSkill < requiredSkill)
        {
            LOG_INFO("module", "[catchup] Bot riding skill not high enough for {} mount", FormatMountType(type));
            continue;
        }

        bool hasMount = false;
        for (uint32& spell : mounts[bot->getRace()][type])
            if (bot->HasSpell(spell))
            {
                hasMount = true;
                break;
            }

        if (hasMount)
        {
            LOG_INFO("module", "[catchup] Bot already has a {} mount", FormatMountType(type));
            continue;
        }

        uint32 index = urand(0, mounts[bot->getRace()][type].size() - 1);
        uint32 spell = mounts[bot->getRace()][type][index];
        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spell);
        if (spellInfo && PlayerbotSpellRepository::Instance().GetRequiredRidingSkill(spellInfo) > botRidingSkill)
            continue;

        if (spell)
        {
            bot->learnSpell(spell);
            LOG_INFO("module", "[catchup] Bot learned {} mount {}", FormatMountType(type), spell);
        }
    }
}

void CatchUpCharacterManager::GiveProfessions(Player* player)
{
    // TODO: Give primary and secondary professions up to corresponding player progress
}

void CatchUpCharacterManager::GiveReputations(Player* player)
{
    // TODO: Give reputation up to corresponding player progress
}