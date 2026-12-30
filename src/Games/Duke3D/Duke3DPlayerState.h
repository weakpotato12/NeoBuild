#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// Keep weapon and ammunition choices separate. Some weapons share ammunition,
// while others have their own supply.
enum class Duke3DWeapon : std::uint8_t
{
    Kick,
    Pistol,
    Shotgun,
    Chaingun,
    RPG,
    PipeBomb,
    Shrinker,
    Devastator,
    TripMine,
    FreezeRay,
    Expander,
    Count
};

enum class Duke3DAmmo : std::uint8_t
{
    Bullets,
    Shells,
    Rockets,
    PipeBombs,
    ShrinkerCells,
    DevastatorRounds,
    TripMines,
    FreezerCells,
    ExpanderCells,
    Count
};

enum class Duke3DInventoryItem : std::uint8_t
{
    Medkit,
    Steroids,
    Jetpack,
    ScubaGear,
    NightVision,
    ProtectiveBoots,
    Holoduke,
    Count
};

enum class Duke3DDamageType : std::uint8_t
{
    Generic,
    Melee,
    Projectile,
    Explosion,
    Fire,
    Electric,
    Drowning,
    Fall
};

enum class Duke3DKeycard : std::uint8_t
{
    Red,
    Blue,
    Yellow,
    Count
};

class Duke3DPlayerState final
{
public:
    static constexpr std::int32_t StartingAirTicks = 15 * 26;
    static constexpr std::int32_t MaximumHolodukeTicks = 2400;
    static constexpr double MaximumShrinkSeconds = 60.0;

    using AmmoArray = std::array<std::int32_t, static_cast<std::size_t>(Duke3DAmmo::Count)>;
    using WeaponArray = std::array<bool, static_cast<std::size_t>(Duke3DWeapon::Count)>;
    using InventoryArray = std::array<std::int32_t, static_cast<std::size_t>(Duke3DInventoryItem::Count)>;
    using KeycardArray = std::array<bool, static_cast<std::size_t>(Duke3DKeycard::Count)>;

    struct SaveData
    {
        std::int32_t health = 100;
        std::int32_t armor = 0;
        Duke3DWeapon currentWeapon = Duke3DWeapon::Pistol;
        AmmoArray ammunition{};
        WeaponArray ownedWeapons{};
        InventoryArray inventory{};
        KeycardArray keycards{};
        std::int32_t lives = 3;
        std::int32_t score = 0;
        double steroidsRemaining = 0.0;
        double jetpackRemaining = 0.0;
        double scubaRemaining = 0.0;
        double nightVisionRemaining = 0.0;
        double bootsRemaining = 0.0;
        double shrinkRemaining = 0.0;
        std::int32_t airTicksRemaining = StartingAirTicks;
        std::int32_t drowningDamageAccumulator = 0;
        std::uint8_t jetpackStartupTic = 0;
        std::uint32_t fallDamageRandomSeed = 1;
        bool holodukeDeployed = false;
        double holodukePositionX = 0.0;
        double holodukePositionY = 0.0;
        double holodukePositionZ = 0.0;
        std::int32_t holodukeSector = -1;
        std::int32_t holodukeAngle = 0;
    };

    Duke3DPlayerState() noexcept
    {
        ownedWeapons_.fill(false);
        ownedWeapons_[static_cast<std::size_t>(Duke3DWeapon::Kick)] = true;
        ownedWeapons_[static_cast<std::size_t>(Duke3DWeapon::Pistol)] = true;
        ammunition_.fill(0);
        ammoLimits_.fill(999);
        ammunition_[static_cast<std::size_t>(Duke3DAmmo::Bullets)] = 48;
        inventory_.fill(0);
        keycards_.fill(false);
    }

    std::int32_t GetHealth() const noexcept { return health_; }
    std::int32_t GetArmor() const noexcept { return armor_; }
    std::int32_t GetMaximumHealth() const noexcept { return maximumHealth_; }
    std::int32_t GetMaximumArmor() const noexcept { return maximumArmor_; }
    std::int32_t GetStartingArmor() const noexcept { return startingArmor_; }
    std::int32_t GetAmmoLimit(Duke3DAmmo type) const noexcept
    {
        const std::size_t index = static_cast<std::size_t>(type);
        return index < ammoLimits_.size() ? ammoLimits_[index] : 0;
    }

    void ConfigureStartupLimits(std::int32_t maximumHealth,
                                std::int32_t maximumArmor,
                                std::int32_t startingArmor,
                                const AmmoArray &ammoLimits) noexcept
    {
        maximumHealth_ = Clamp(maximumHealth, 1, 200);
        maximumArmor_ = Clamp(maximumArmor, 0, 100);
        startingArmor_ = Clamp(startingArmor, 0, maximumArmor_);
        for (std::size_t index = 0; index < ammoLimits_.size(); ++index)
        {
            ammoLimits_[index] = Clamp(ammoLimits[index], 0, 999);
            ammunition_[index] = std::min(ammunition_[index], ammoLimits_[index]);
        }
        armor_ = std::min(armor_, maximumArmor_);
        startupRulesConfigured_ = true;
        if (startupLoadoutPending_)
        {
            health_ = maximumHealth_;
            armor_ = startingArmor_;
            startupLoadoutPending_ = false;
        }
    }
    bool IsGodMode() const noexcept { return godMode_; }
    void SetGodMode(bool enabled) noexcept { godMode_ = enabled; }
    Duke3DWeapon GetCurrentWeapon() const noexcept { return currentWeapon_; }

    std::int32_t GetCurrentAmmo() const noexcept
    {
        switch (currentWeapon_)
        {
        case Duke3DWeapon::Shotgun: return GetAmmo(Duke3DAmmo::Shells);
        case Duke3DWeapon::RPG: return GetAmmo(Duke3DAmmo::Rockets);
        case Duke3DWeapon::PipeBomb: return GetAmmo(Duke3DAmmo::PipeBombs);
        case Duke3DWeapon::Shrinker: return GetAmmo(Duke3DAmmo::ShrinkerCells);
        case Duke3DWeapon::Devastator: return GetAmmo(Duke3DAmmo::DevastatorRounds);
        case Duke3DWeapon::TripMine: return GetAmmo(Duke3DAmmo::TripMines);
        case Duke3DWeapon::FreezeRay: return GetAmmo(Duke3DAmmo::FreezerCells);
        case Duke3DWeapon::Expander: return GetAmmo(Duke3DAmmo::ExpanderCells);
        case Duke3DWeapon::Kick: return 0;
        case Duke3DWeapon::Pistol:
        case Duke3DWeapon::Chaingun:
        default: return GetAmmo(Duke3DAmmo::Bullets);
        }
    }

    std::int32_t GetAmmo(Duke3DAmmo type) const noexcept
    {
        const std::size_t index = static_cast<std::size_t>(type);
        return index < ammunition_.size() ? ammunition_[index] : 0;
    }

    bool OwnsWeapon(Duke3DWeapon weapon) const noexcept
    {
        const std::size_t index = static_cast<std::size_t>(weapon);
        return index < ownedWeapons_.size() && ownedWeapons_[index];
    }

    std::int32_t GetInventoryCount(Duke3DInventoryItem item) const noexcept
    {
        const std::size_t index = static_cast<std::size_t>(item);
        return index < inventory_.size() ? inventory_[index] : 0;
    }

    bool HasInventoryItem(Duke3DInventoryItem item) const noexcept
    {
        return GetInventoryCount(item) > 0;
    }
    bool IsHolodukeDeployed() const noexcept { return holodukeDeployed_; }
    void SetHolodukeDeployed(bool deployed) noexcept
    {
        holodukeDeployed_ = deployed &&
            GetInventoryCount(Duke3DInventoryItem::Holoduke) > 0;
        if (!holodukeDeployed_) holodukeTicAccumulator_ = 0.0;
    }
    bool SetHolodukeDeploymentPosition(double x, double y, double z,
                                       std::int32_t sector,
                                       std::int32_t angle) noexcept
    {
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
            sector < 0 || sector > INT16_MAX || angle < 0 || angle > 2047)
            return false;
        holodukePositionX_ = x;
        holodukePositionY_ = y;
        holodukePositionZ_ = z;
        holodukeSector_ = sector;
        holodukeAngle_ = angle;
        return true;
    }
    double GetHolodukePositionX() const noexcept { return holodukePositionX_; }
    double GetHolodukePositionY() const noexcept { return holodukePositionY_; }
    double GetHolodukePositionZ() const noexcept { return holodukePositionZ_; }
    std::int32_t GetHolodukeSector() const noexcept { return holodukeSector_; }
    std::int32_t GetHolodukeAngle() const noexcept { return holodukeAngle_; }

    bool HasKeycard(Duke3DKeycard key) const noexcept
    {
        const std::size_t index = static_cast<std::size_t>(key);
        return index < keycards_.size() && keycards_[index];
    }

    void AddKeycard(Duke3DKeycard key) noexcept
    {
        const std::size_t index = static_cast<std::size_t>(key);
        if (index < keycards_.size()) keycards_[index] = true;
    }

    std::int32_t GetLives() const noexcept { return lives_; }
    void SetLives(std::int32_t lives) noexcept { lives_ = Clamp(lives, 0, 99); }
    void PrepareRespawn() noexcept
    {
        health_ = maximumHealth_;
        armor_ = 0;
        steroidsRemaining_ = 0.0;
        jetpackRemaining_ = 0.0;
        scubaRemaining_ = 0.0;
        nightVisionRemaining_ = 0.0;
        bootsRemaining_ = 0.0;
        shrinkRemaining_ = 0.0;
        holodukeDeployed_ = false;
        holodukeTicAccumulator_ = 0.0;
        ResetAirSupply();
        ResetJetpackStartupTic();
    }

    void StartNewGame() noexcept
    {
        const bool configured = startupRulesConfigured_;
        const std::int32_t maximumHealth = maximumHealth_;
        const std::int32_t maximumArmor = maximumArmor_;
        const std::int32_t startingArmor = startingArmor_;
        const AmmoArray ammoLimits = ammoLimits_;
        *this = Duke3DPlayerState{};
        if (configured)
        {
            maximumHealth_ = maximumHealth;
            maximumArmor_ = maximumArmor;
            startingArmor_ = startingArmor;
            ammoLimits_ = ammoLimits;
            startupRulesConfigured_ = true;
            startupLoadoutPending_ = false;
            health_ = maximumHealth_;
            armor_ = startingArmor_;
        }
    }
    bool UseLife() noexcept
    {
        if (lives_ <= 0) return false;
        --lives_;
        return true;
    }

    std::int32_t GetScore() const noexcept { return score_; }
    void AddScore(std::int32_t amount) noexcept
    {
        if (amount > 0)
            score_ = static_cast<std::int32_t>(std::min<std::int64_t>(
                999999999, static_cast<std::int64_t>(score_) + amount));
    }

    double GetSteroidsRemaining() const noexcept { return steroidsRemaining_; }
    double GetJetpackRemaining() const noexcept { return jetpackRemaining_; }
    double GetScubaRemaining() const noexcept { return scubaRemaining_; }
    double GetNightVisionRemaining() const noexcept { return nightVisionRemaining_; }
    double GetBootsRemaining() const noexcept { return bootsRemaining_; }
    std::int32_t GetAirTicksRemaining() const noexcept { return airTicksRemaining_; }
    std::int32_t GetDrowningDamageAccumulator() const noexcept
    {
        return drowningDamageAccumulator_;
    }
    std::uint8_t GetJetpackStartupTic() const noexcept { return jetpackStartupTic_; }
    std::uint32_t GetFallDamageRandomSeed() const noexcept { return fallDamageRandomSeed_; }
    std::uint32_t NextFallDamageRandom() noexcept
    {
        fallDamageRandomSeed_ = fallDamageRandomSeed_ * 1664525u + 221297u;
        return fallDamageRandomSeed_ >> 16;
    }
    bool HasSteroidsActive() const noexcept { return steroidsRemaining_ > 0.0; }
    bool HasJetpackActive() const noexcept { return jetpackRemaining_ > 0.0; }
    bool HasScubaActive() const noexcept { return scubaRemaining_ > 0.0; }
    bool HasNightVisionActive() const noexcept { return nightVisionRemaining_ > 0.0; }
    bool HasProtectiveBootsActive() const noexcept { return bootsRemaining_ > 0.0; }
    bool IsShrunk() const noexcept { return shrinkRemaining_ > 0.0; }
    double GetShrinkRemaining() const noexcept { return shrinkRemaining_; }
    void ApplyShrinkEffect(double durationSeconds) noexcept
    {
        if (!std::isfinite(durationSeconds) || durationSeconds <= 0.0) return;
        shrinkRemaining_ = std::min(MaximumShrinkSeconds,
            std::max(shrinkRemaining_, durationSeconds));
    }

    double GetMovementSpeedMultiplier() const noexcept
    {
        return HasSteroidsActive() ? 1.5 : 1.0;
    }

    void SetArmor(std::int32_t amount) noexcept
    {
        armor_ = Clamp(amount, 0, maximumArmor_);
    }

    void AddArmor(std::int32_t amount) noexcept
    {
        if (amount > 0)
            armor_ = static_cast<std::int32_t>(std::min<std::int64_t>(
                maximumArmor_, static_cast<std::int64_t>(armor_) + amount));
    }

    void AddHealth(std::int32_t amount) noexcept
    {
        if (amount > 0 && health_ > 0)
            health_ = static_cast<std::int32_t>(std::min<std::int64_t>(
                maximumHealth_, static_cast<std::int64_t>(health_) + amount));
    }

    // CON addphealth changes health directly; it does not consume armor.
    void AdjustHealth(std::int32_t amount, bool atomicHealth = false) noexcept
    {
        if (godMode_ || amount == 0 || health_ <= 0) return;

        const std::int64_t adjusted =
            static_cast<std::int64_t>(health_) + amount;
        std::int64_t result = std::max<std::int64_t>(0, adjusted);
        if (amount > 0)
        {
            const std::int32_t maximum = atomicHealth ? 200 : maximumHealth_;
            // A non-Atomic Health actor cannot heal a player who is already
            // above the configured normal maximum health.
            if (!atomicHealth && health_ > maximumHealth_) return;
            result = std::min<std::int64_t>(result, maximum);
        }
        health_ = static_cast<std::int32_t>(result);
    }

    void AddAmmo(Duke3DAmmo type, std::int32_t amount) noexcept
    {
        const std::size_t index = static_cast<std::size_t>(type);
        if (amount <= 0 || index >= ammunition_.size()) return;
        ammunition_[index] = static_cast<std::int32_t>(std::min<std::int64_t>(
            ammoLimits_[index], static_cast<std::int64_t>(ammunition_[index]) + amount));
    }

    bool SpendAmmo(Duke3DAmmo type, std::int32_t amount) noexcept
    {
        const std::size_t index = static_cast<std::size_t>(type);
        if (amount <= 0 || index >= ammunition_.size() || ammunition_[index] < amount)
            return false;

        ammunition_[index] -= amount;
        return true;
    }

    void UnlockWeapon(Duke3DWeapon weapon) noexcept
    {
        const std::size_t index = static_cast<std::size_t>(weapon);
        if (index < ownedWeapons_.size()) ownedWeapons_[index] = true;
    }

    bool SelectWeapon(Duke3DWeapon weapon) noexcept
    {
        if (!OwnsWeapon(weapon)) return false;
        currentWeapon_ = weapon;
        return true;
    }

    void SetInventoryCount(Duke3DInventoryItem item, std::int32_t amount) noexcept
    {
        const std::size_t index = static_cast<std::size_t>(item);
        if (index >= inventory_.size()) return;
        const std::int32_t maximum = item == Duke3DInventoryItem::Holoduke
            ? MaximumHolodukeTicks : 99;
        inventory_[index] = Clamp(amount, 0, maximum);
        if (item == Duke3DInventoryItem::Holoduke && inventory_[index] == 0)
        {
            holodukeDeployed_ = false;
            holodukeTicAccumulator_ = 0.0;
        }
    }

    void AddInventory(Duke3DInventoryItem item, std::int32_t amount) noexcept
    {
        const std::size_t index = static_cast<std::size_t>(item);
        if (amount <= 0 || index >= inventory_.size()) return;
        const std::int32_t maximum = item == Duke3DInventoryItem::Holoduke
            ? MaximumHolodukeTicks : 99;
        inventory_[index] = static_cast<std::int32_t>(std::min<std::int64_t>(
            maximum, static_cast<std::int64_t>(inventory_[index]) + amount));
    }

    bool UseInventoryItem(Duke3DInventoryItem item) noexcept
    {
        const std::size_t index = static_cast<std::size_t>(item);
        if (index >= inventory_.size() || health_ <= 0)
            return false;
        if (item == Duke3DInventoryItem::Holoduke)
        {
            if (holodukeDeployed_)
            {
                holodukeDeployed_ = false;
                holodukeTicAccumulator_ = 0.0;
                return true;
            }
            if (inventory_[index] <= 0) return false;
            holodukeDeployed_ = true;
            holodukeTicAccumulator_ = 0.0;
            return true;
        }
        if (inventory_[index] <= 0) return false;

        switch (item)
        {
        case Duke3DInventoryItem::Medkit:
            if (health_ >= maximumHealth_) return false;
            AddHealth(25);
            break;
        case Duke3DInventoryItem::Steroids:
            steroidsRemaining_ = std::min(120.0, steroidsRemaining_ + 15.0);
            break;
        case Duke3DInventoryItem::Jetpack:
            jetpackRemaining_ = std::min(120.0, jetpackRemaining_ + 15.0);
            break;
        case Duke3DInventoryItem::ScubaGear:
            scubaRemaining_ = std::min(180.0, scubaRemaining_ + 30.0);
            break;
        case Duke3DInventoryItem::NightVision:
            nightVisionRemaining_ = std::min(180.0, nightVisionRemaining_ + 30.0);
            break;
        case Duke3DInventoryItem::ProtectiveBoots:
            bootsRemaining_ = std::min(180.0, bootsRemaining_ + 30.0);
            break;
        case Duke3DInventoryItem::Holoduke:
            holodukeDeployed_ = true;
            break;
        case Duke3DInventoryItem::Count:
        default:
            return false;
        }

        --inventory_[index];
        return true;
    }

    void UpdateTimedEffects(double deltaSeconds, bool updateScuba = true) noexcept
    {
        if (!std::isfinite(deltaSeconds) || deltaSeconds <= 0.0) return;
        const double step = std::min(deltaSeconds, 120.0);
        steroidsRemaining_ = std::max(0.0, steroidsRemaining_ - step);
        jetpackRemaining_ = std::max(0.0, jetpackRemaining_ - step);
        if (updateScuba) UpdateScubaTime(step);
        nightVisionRemaining_ = std::max(0.0, nightVisionRemaining_ - step);
        bootsRemaining_ = std::max(0.0, bootsRemaining_ - step);
        shrinkRemaining_ = std::max(0.0, shrinkRemaining_ - step);
        if (holodukeDeployed_)
        {
            holodukeTicAccumulator_ += step * 30.0;
            const std::int32_t elapsedTicks = static_cast<std::int32_t>(
                std::floor(holodukeTicAccumulator_));
            if (elapsedTicks > 0)
            {
                const std::size_t index =
                    static_cast<std::size_t>(Duke3DInventoryItem::Holoduke);
                inventory_[index] = std::max(0, inventory_[index] - elapsedTicks);
                holodukeTicAccumulator_ -= static_cast<double>(elapsedTicks);
            }
            if (inventory_[static_cast<std::size_t>(
                    Duke3DInventoryItem::Holoduke)] == 0)
            {
                holodukeDeployed_ = false;
                holodukeTicAccumulator_ = 0.0;
            }
        } else
            holodukeTicAccumulator_ = 0.0;
    }

    void UpdateScubaTime(double deltaSeconds) noexcept
    {
        if (!std::isfinite(deltaSeconds) || deltaSeconds <= 0.0) return;
        scubaRemaining_ = std::max(0.0, scubaRemaining_ -
            std::min(deltaSeconds, 180.0));
    }

    void ResetAirSupply() noexcept
    {
        airTicksRemaining_ = StartingAirTicks;
        drowningDamageAccumulator_ = 0;
    }

    bool UpdateAirSupply(bool protectedByScuba) noexcept
    {
        if (protectedByScuba) return false;
        if (airTicksRemaining_ > 0)
        {
            --airTicksRemaining_;
            return false;
        }

        drowningDamageAccumulator_ += 32;
        if (drowningDamageAccumulator_ < 256) return false;
        drowningDamageAccumulator_ = 0;
        return true;
    }

    std::uint8_t AdvanceJetpackStartupTic() noexcept
    {
        if (!HasJetpackActive())
        {
            ResetJetpackStartupTic();
            return 0;
        }
        if (jetpackStartupTic_ < 11) ++jetpackStartupTic_;
        return jetpackStartupTic_;
    }

    void ResetJetpackStartupTic() noexcept
    {
        jetpackStartupTic_ = 0;
    }

    SaveData CaptureSaveData() const noexcept
    {
        SaveData data;
        data.health = health_;
        data.armor = armor_;
        data.currentWeapon = currentWeapon_;
        data.ammunition = ammunition_;
        data.ownedWeapons = ownedWeapons_;
        data.inventory = inventory_;
        data.keycards = keycards_;
        data.lives = lives_;
        data.score = score_;
        data.steroidsRemaining = steroidsRemaining_;
        data.jetpackRemaining = jetpackRemaining_;
        data.scubaRemaining = scubaRemaining_;
        data.nightVisionRemaining = nightVisionRemaining_;
        data.bootsRemaining = bootsRemaining_;
        data.shrinkRemaining = shrinkRemaining_;
        data.airTicksRemaining = airTicksRemaining_;
        data.drowningDamageAccumulator = drowningDamageAccumulator_;
        data.jetpackStartupTic = jetpackStartupTic_;
        data.fallDamageRandomSeed = fallDamageRandomSeed_;
        data.holodukeDeployed = holodukeDeployed_;
        data.holodukePositionX = holodukePositionX_;
        data.holodukePositionY = holodukePositionY_;
        data.holodukePositionZ = holodukePositionZ_;
        data.holodukeSector = holodukeSector_;
        data.holodukeAngle = holodukeAngle_;
        return data;
    }

    bool RestoreSaveData(const SaveData &data) noexcept
    {
        const std::size_t weaponIndex = static_cast<std::size_t>(data.currentWeapon);
        if (data.health < 0 || data.health > 200 || data.armor < 0 || data.armor > 100 ||
            weaponIndex >= data.ownedWeapons.size() || !data.ownedWeapons[weaponIndex] ||
            !std::isfinite(data.steroidsRemaining) || data.steroidsRemaining < 0.0 ||
            data.steroidsRemaining > 120.0 || !std::isfinite(data.jetpackRemaining) ||
            data.jetpackRemaining < 0.0 || data.jetpackRemaining > 120.0 ||
            !std::isfinite(data.shrinkRemaining) || data.shrinkRemaining < 0.0 ||
            data.shrinkRemaining > MaximumShrinkSeconds ||
            data.airTicksRemaining < 0 || data.airTicksRemaining > StartingAirTicks ||
            data.drowningDamageAccumulator < 0 || data.drowningDamageAccumulator >= 256 ||
            data.jetpackStartupTic > 11 ||
            (data.jetpackStartupTic > 0 && data.jetpackRemaining <= 0.0) ||
            data.lives < 0 || data.lives > 99 || data.score < 0 || data.score > 999999999)
            return false;
        if (!std::isfinite(data.holodukePositionX) ||
            !std::isfinite(data.holodukePositionY) ||
            !std::isfinite(data.holodukePositionZ) ||
            (data.holodukeDeployed &&
                (data.holodukeSector < 0 || data.holodukeSector > INT16_MAX ||
                 data.holodukeAngle < 0 || data.holodukeAngle > 2047)))
            return false;
        for (std::int32_t amount : data.ammunition)
            if (amount < 0 || amount > 999) return false;
        for (std::size_t index = 0; index < data.inventory.size(); ++index)
        {
            const std::int32_t maximum =
                index == static_cast<std::size_t>(Duke3DInventoryItem::Holoduke)
                    ? MaximumHolodukeTicks : 99;
            if (data.inventory[index] < 0 || data.inventory[index] > maximum)
                return false;
        }

        health_ = data.health;
        armor_ = std::min(data.armor, maximumArmor_);
        currentWeapon_ = data.currentWeapon;
        ammunition_ = data.ammunition;
        for (std::size_t index = 0; index < ammunition_.size(); ++index)
            ammunition_[index] = std::min(ammunition_[index], ammoLimits_[index]);
        ownedWeapons_ = data.ownedWeapons;
        inventory_ = data.inventory;
        keycards_ = data.keycards;
        lives_ = data.lives;
        score_ = data.score;
        steroidsRemaining_ = data.steroidsRemaining;
        jetpackRemaining_ = data.jetpackRemaining;
        scubaRemaining_ = data.scubaRemaining;
        nightVisionRemaining_ = data.nightVisionRemaining;
        bootsRemaining_ = data.bootsRemaining;
        shrinkRemaining_ = data.shrinkRemaining;
        airTicksRemaining_ = data.airTicksRemaining;
        drowningDamageAccumulator_ = data.drowningDamageAccumulator;
        jetpackStartupTic_ = data.jetpackStartupTic;
        fallDamageRandomSeed_ = data.fallDamageRandomSeed;
        holodukeDeployed_ = data.holodukeDeployed &&
            inventory_[static_cast<std::size_t>(Duke3DInventoryItem::Holoduke)] > 0;
        holodukeTicAccumulator_ = 0.0;
        holodukePositionX_ = data.holodukePositionX;
        holodukePositionY_ = data.holodukePositionY;
        holodukePositionZ_ = data.holodukePositionZ;
        holodukeSector_ = data.holodukeSector;
        holodukeAngle_ = data.holodukeAngle;
        ownedWeapons_[static_cast<std::size_t>(Duke3DWeapon::Kick)] = true;
        return true;
    }

    void Damage(std::int32_t amount, double armorAbsorption = 0.5) noexcept
    {
        if (amount <= 0 || health_ <= 0 || !std::isfinite(armorAbsorption)) return;

        const double ratio = std::clamp(armorAbsorption, 0.0, 1.0);
        const std::int32_t requestedAbsorption = static_cast<std::int32_t>(
            std::floor(static_cast<double>(amount) * ratio));
        const std::int32_t absorbed = std::min(armor_, requestedAbsorption);
        armor_ -= absorbed;
        health_ = std::max(0, health_ - (amount - absorbed));
    }

private:
    static std::int32_t Clamp(std::int32_t value, std::int32_t minimum,
                              std::int32_t maximum) noexcept
    {
        return value < minimum ? minimum : (value > maximum ? maximum : value);
    }

    std::int32_t health_ = 100;
    std::int32_t armor_ = 0;
    std::int32_t maximumHealth_ = 100;
    std::int32_t maximumArmor_ = 100;
    std::int32_t startingArmor_ = 0;
    AmmoArray ammoLimits_{};
    bool startupRulesConfigured_ = false;
    bool startupLoadoutPending_ = true;
    bool godMode_ = false;
    Duke3DWeapon currentWeapon_ = Duke3DWeapon::Pistol;
    AmmoArray ammunition_{};
    WeaponArray ownedWeapons_{};
    InventoryArray inventory_{};
    KeycardArray keycards_{};
    std::int32_t lives_ = 3;
    std::int32_t score_ = 0;
    double steroidsRemaining_ = 0.0;
    double jetpackRemaining_ = 0.0;
    double scubaRemaining_ = 0.0;
    double nightVisionRemaining_ = 0.0;
    double bootsRemaining_ = 0.0;
    double shrinkRemaining_ = 0.0;
    std::int32_t airTicksRemaining_ = StartingAirTicks;
    std::int32_t drowningDamageAccumulator_ = 0;
    std::uint8_t jetpackStartupTic_ = 0;
    std::uint32_t fallDamageRandomSeed_ = 1;
    bool holodukeDeployed_ = false;
    double holodukeTicAccumulator_ = 0.0;
    double holodukePositionX_ = 0.0;
    double holodukePositionY_ = 0.0;
    double holodukePositionZ_ = 0.0;
    std::int32_t holodukeSector_ = -1;
    std::int32_t holodukeAngle_ = 0;
};
