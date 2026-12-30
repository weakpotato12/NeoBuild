#include "Duke3DHud.h"
#include "Duke3DPlayerController.h"
#include "Duke3DWeaponSystem.h"

#include <Assets/BuildAssetManager.h>
#include <Assets/BuildPaletteManager.h>
#include <Core/BuildWorld.h>
#include <Geometry/BuildSpriteSystem.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace
{
constexpr std::uint32_t BottomStatusBarTile = 2462;
constexpr std::uint32_t DigitalNumberTile = 2472;
// The bottom bar is 34 pixels tall in the 320x200 layout.
constexpr float StatusBarTop = 166.0f;
constexpr std::uint32_t CrosshairTile = 2523;
constexpr std::uint32_t TipTile = 2576;
// Small 3x5 digit font; the two tiles after the digits are the colon after a
// weapon slot number and the slash before the maximum.
constexpr std::uint32_t ThreeByFiveTile = 3010;
constexpr std::int8_t WeaponShadeNormal = 12;
constexpr std::int8_t WeaponShadeCurrent = -7;
constexpr std::int8_t WeaponShadeMissing = 21;

float GetUiScale(const BuildWorld &world) noexcept
{
    const float horizontal = static_cast<float>(world.viewport.width) / 320.0f;
    const float vertical = static_cast<float>(world.viewport.height) / 200.0f;
    return std::max(0.1f, std::min(horizontal, vertical));
}

float GetUiOffsetX(const BuildWorld &world, float scale) noexcept
{
    return (static_cast<float>(world.viewport.width) - 320.0f * scale) * 0.5f;
}

float GetUiOffsetY(const BuildWorld &world, float scale) noexcept
{
    return (static_cast<float>(world.viewport.height) - 200.0f * scale) * 0.5f;
}

void DrawTile(BuildGameView &view, BuildAssetManager *assets, std::uint32_t tileIndex,
              float x, float y, float scale, std::uint8_t palette = 0,
              std::int8_t shade = 0, float maximumHeight = 0.0f)
{
    if (!assets)
        throw std::runtime_error("Duke3D HUD requires the asset manager");
    const BuildTile *tile = assets->GetTile(tileIndex);
    if (!tile || tile->width == 0 || tile->height == 0)
        throw std::runtime_error("Duke3D HUD is missing required ART tile " +
                                 std::to_string(tileIndex));

    float width = static_cast<float>(tile->width) * scale;
    float height = static_cast<float>(tile->height) * scale;
    if (maximumHeight > 0.0f && height > maximumHeight)
    {
        const float factor = maximumHeight / height;
        width *= factor;
        height *= factor;
    }
    view.DrawRotatedTile(tileIndex, palette, shade, x, y, width, height, 0.0f);
}

void DrawNumber(BuildGameView &view, BuildAssetManager *assets,
                std::int32_t number, float x, float y, float scale)
{
    if (!assets)
        throw std::runtime_error("Duke3D HUD requires the asset manager");
    const std::string digits = std::to_string(std::max(0, number));
    float totalWidth = 0.0f;
    for (char digit : digits)
    {
        const std::size_t tileIndex = DigitalNumberTile +
            static_cast<std::size_t>(digit - '0');
        const BuildTile *tile = assets->GetTile(tileIndex);
        if (!tile || tile->width == 0 || tile->height == 0)
            throw std::runtime_error("Duke3D HUD is missing required ART number tile " +
                                     std::to_string(tileIndex));
        totalWidth += static_cast<float>(tile->width) * scale + scale;
    }

    float positionX = x - totalWidth * 0.5f;
    for (char digit : digits)
    {
        const std::uint32_t tileIndex = DigitalNumberTile +
            static_cast<std::uint32_t>(digit - '0');
        const BuildTile *tile = assets->GetTile(tileIndex);
        if (!tile || tile->width == 0 || tile->height == 0)
            throw std::runtime_error("Duke3D HUD is missing required ART number tile " +
                                     std::to_string(tileIndex));

        const float width = static_cast<float>(tile->width) * scale;
        const float height = static_cast<float>(tile->height) * scale;
        view.DrawRotatedTile(tileIndex, 0, -16, positionX + width * 0.5f,
                             y, width, height, 0.0f);
        positionX += width + scale;
    }
}

// Draws a tile centered on a position in 320x200 space, the way the original
// status bar places its small glyphs (its row patches span the glyph centers).
void DrawGlyph(BuildGameView &view, BuildAssetManager *assets, std::uint32_t tileIndex,
               float offsetX, float offsetY, float scale, float x, float y,
               std::uint8_t palette, std::int8_t shade)
{
    const BuildTile *tile = assets ? assets->GetTile(tileIndex) : nullptr;
    if (!tile || tile->width == 0 || tile->height == 0)
        throw std::runtime_error("Duke3D HUD is missing required ART tile " +
                                 std::to_string(tileIndex));
    const float width = static_cast<float>(tile->width) * scale;
    const float height = static_cast<float>(tile->height) * scale;
    view.DrawRotatedTile(tileIndex, palette, shade,
                         offsetX + x * scale, offsetY + y * scale, width, height, 0.0f);
}

// One weapon cell: slot number, colon and the ammunition count right-aligned in
// a three-digit field. The original also prints a slash and the maximum; the
// player model has no per-weapon maximum yet, so it is left out.
void DrawWeaponCell(BuildGameView &view, BuildAssetManager *assets,
                    float offsetX, float offsetY, float scale,
                    int slot, float x, float y, std::int32_t amount, std::int8_t shade)
{
    DrawGlyph(view, assets, ThreeByFiveTile + static_cast<std::uint32_t>(slot), offsetX,
              offsetY, scale, x - 7.0f, y, 7, static_cast<std::int8_t>(shade - 10));
    DrawGlyph(view, assets, ThreeByFiveTile + 10, offsetX, offsetY, scale, x - 3.0f, y, 0, shade);

    const std::string digits = std::to_string(std::clamp(amount, 0, 999));
    float digitX = x + 8.0f - 4.0f * static_cast<float>(digits.size() - 1);
    for (char digit : digits)
    {
        DrawGlyph(view, assets, ThreeByFiveTile + static_cast<std::uint32_t>(digit - '0'),
                  offsetX, offsetY, scale, digitX, y, 0, shade);
        digitX += 4.0f;
    }
}
}

void Duke3DHud::Render(const BuildGameImports &imports,
                       const Duke3DPlayerState &player,
                       bool showAutomap,
                       const std::string &message,
                       const Duke3DWeaponSystem *weapons,
                       const Duke3DPlayerController *playerController,
                       float damageFlash,
                       std::uint8_t damageColor,
                       bool gamePaused,
                       float paletteFlashAlpha,
                       std::uint8_t paletteFlashRed,
                       std::uint8_t paletteFlashGreen,
                       std::uint8_t paletteFlashBlue) const
{
    if (!imports.world || !imports.view) return;

    const BuildWorld &world = *imports.world;
    BuildGameView &view = *imports.view;
    BuildAssetManager *assets = imports.assets;
    const float width = static_cast<float>(world.viewport.width);
    const float height = static_cast<float>(world.viewport.height);
    const float scale = GetUiScale(world);
    const float offsetX = GetUiOffsetX(world, scale);
    const float offsetY = GetUiOffsetY(world, scale);
    const float centerX = width * 0.5f;
    const float centerY = height * 0.5f;

    if (damageFlash > 0.0f)
    {
        const float inset = 3.0f + (1.0f - std::clamp(damageFlash, 0.0f, 1.0f)) * 10.0f;
        const float right = std::max(inset, width - inset);
        const float bottom = std::max(inset, height - inset);
        const float thickness = 1.0f + std::clamp(damageFlash, 0.0f, 1.0f) * 4.0f;
        view.DrawLine(inset, inset, right, inset, damageColor, thickness);
        view.DrawLine(right, inset, right, bottom, damageColor, thickness);
        view.DrawLine(right, bottom, inset, bottom, damageColor, thickness);
        view.DrawLine(inset, bottom, inset, inset, damageColor, thickness);
    }

    if (paletteFlashAlpha > 0.0f)
    {
        const std::uint8_t paletteColor = imports.palette
            ? imports.palette->FindNearestColor(
                paletteFlashRed, paletteFlashGreen, paletteFlashBlue)
            : static_cast<std::uint8_t>(
                paletteFlashRed >= paletteFlashGreen &&
                paletteFlashRed >= paletteFlashBlue ? 14 :
                paletteFlashGreen >= paletteFlashBlue ? 10 : 9);
        const float alpha = std::clamp(paletteFlashAlpha, 0.0f, 1.0f);
        const float inset = 8.0f + (1.0f - alpha) * 12.0f;
        const float right = std::max(inset, width - inset);
        const float bottom = std::max(inset, height - inset);
        const float thickness = 1.0f + alpha * 3.0f;
        view.DrawLine(inset, inset, right, inset, paletteColor, thickness);
        view.DrawLine(right, inset, right, bottom, paletteColor, thickness);
        view.DrawLine(right, bottom, inset, bottom, paletteColor, thickness);
        view.DrawLine(inset, bottom, inset, inset, paletteColor, thickness);
    }

    if (showAutomap)
    {
        BuildAutomapOptions options;
        options.x = 12.0f;
        options.y = 12.0f;
        options.width = std::max(160.0f, width - 24.0f);
        options.height = std::max(120.0f, height - 24.0f);
        options.centerX = world.camera.position.x;
        options.centerY = world.camera.position.y;
        options.scale = 0.035;
        options.rotateWithCamera = true;
        options.showGrid = false;
        options.showSprites = true;
        options.showPlayerDirection = true;
        options.respectVisibility = true;
        view.DrawAutomap(options);
    }

    if (!showAutomap)
    {
        if (!weapons)
            throw std::runtime_error("Duke3D HUD requires the weapon system");
    }

    std::uint32_t tipTileToDraw = TipTile;
    float tipX = 0.0f;
    float tipY = 0.0f;
    std::uint8_t tipPalette = 0;
    std::int8_t tipShade = 0;
    const std::int32_t tipIncrements = playerController
        ? playerController->GetTipIncrements() : 0;
    const bool showTip = tipIncrements > 0 && player.GetHealth() > 0;
    if (showTip)
    {
        // The original table has 21 entries, although CON initializes the
        // counter to 26. Clamp the initial lookup instead of reading past it.
        constexpr std::int16_t TipYOffset[] = {
            0, -8, -16, -32, -64, -84, -108, -108, -108, -108, -108,
            -108, -108, -108, -108, -108, -96, -72, -64, -32, -16
        };
        const std::int32_t offsetIndex = std::clamp(tipIncrements, 0, 20);
        const std::int32_t frame = std::clamp((26 - tipIncrements) >> 4, 0, 1);
        const float cameraLook = static_cast<float>(world.camera.horizon - 100);
        const float lookingArc = std::abs(cameraLook) / 9.0f -
            static_cast<float>(playerController->GetHardLandingCounter()) * 8.0f;
        const float horizonOffset = cameraLook / 16.0f;
        const float logicalY = 240.0f +
            static_cast<float>(TipYOffset[offsetIndex]) * 0.5f +
            lookingArc - horizonOffset;

        tipTileToDraw = TipTile + static_cast<std::uint32_t>(frame);
        tipX = offsetX + 170.0f * scale;
        tipY = offsetY + logicalY * scale;
        const std::int32_t playerSpriteIndex = playerController->GetPlayerSpriteIndex();
        const BuildSprite *playerSprite = imports.sprites && playerSpriteIndex >= 0
            ? imports.sprites->Get(static_cast<std::size_t>(playerSpriteIndex)) : nullptr;
        if (playerSprite)
        {
            tipShade = static_cast<std::int8_t>(std::min<int>(24, playerSprite->shade));
            if (playerSprite->palette == 1)
                tipPalette = 1;
            else if (world.camera.sector >= 0 &&
                     static_cast<std::size_t>(world.camera.sector) < world.sectors.size())
                tipPalette = world.sectors[static_cast<std::size_t>(
                    world.camera.sector)].floorPalette;
        }
    }

    if (weapons && !showTip)
    {
        const std::int32_t weaponTile = weapons->GetHudTile();
        if (weaponTile >= 0)
        {
            const BuildTile *tile = assets->GetTile(static_cast<std::size_t>(weaponTile));
            if (!tile || tile->width == 0 || tile->height == 0)
                throw std::runtime_error("Duke3D is missing required weapon ART tile " +
                                         std::to_string(weaponTile));

            const float targetHeight = std::min(height * 0.48f,
                static_cast<float>(tile->height) * scale * 2.4f);
            const float aspect = static_cast<float>(tile->width) /
                static_cast<float>(tile->height);
            const float targetWidth = targetHeight * aspect;
            const float recoil = weapons->GetHudRecoil();
            view.DrawRotatedTile(static_cast<std::uint32_t>(weaponTile),
                0, 0, centerX, height - targetHeight * 0.42f + recoil * 18.0f,
                targetWidth, targetHeight, 0.0f);
        }
    }

    // This module only has the original line-map presentation. Keep the
    // weapon and crosshair visible over it; the textured map mode is not
    // implemented and must not be inferred from the Tab toggle.
    DrawTile(view, assets, CrosshairTile, centerX, centerY,
             scale, 0, 0, 18.0f * scale);

    if (gamePaused)
        view.DrawText(centerX - 44.0f, centerY - 8.0f, "GAME PAUSED", 31, false);

    // The status bar tile already contains the boxes for health, armor, weapons,
    // ammo, inventory and keys, so only the contents are drawn on top of it.
    DrawTile(view, assets, BottomStatusBarTile, centerX,
             offsetY + (StatusBarTop + 17.0f) * scale, scale);

    const auto number = [&](std::int32_t value, float logicalX, float logicalY, float digitScale)
    {
        DrawNumber(view, assets, value, offsetX + logicalX * scale,
                   offsetY + logicalY * scale, scale * digitScale);
    };
    const float mainRow = StatusBarTop + 24.0f;
    number(player.GetHealth(), 31.0f, mainRow, 1.0f);
    number(player.GetArmor(), 63.0f, mainRow, 1.0f);
    number(player.GetCurrentAmmo(), 207.0f, mainRow, 1.0f);

    // The weapons box is a 3x3 grid. Cells are dimmed when the weapon is not
    // owned and brightened for the weapon in hand, as in the original.
    struct WeaponCell { Duke3DWeapon weapon; Duke3DAmmo ammo; float x; float y; };
    const Duke3DWeapon current = player.GetCurrentWeapon();
    const bool showExpander = current == Duke3DWeapon::Expander;
    const WeaponCell cells[] = {
        { Duke3DWeapon::Pistol, Duke3DAmmo::Bullets, 96.0f, 182.0f },
        { Duke3DWeapon::Shotgun, Duke3DAmmo::Shells, 96.0f, 188.0f },
        { Duke3DWeapon::Chaingun, Duke3DAmmo::Bullets, 96.0f, 194.0f },
        { Duke3DWeapon::RPG, Duke3DAmmo::Rockets, 135.0f, 182.0f },
        { Duke3DWeapon::PipeBomb, Duke3DAmmo::PipeBombs, 135.0f, 188.0f },
        { showExpander ? Duke3DWeapon::Expander : Duke3DWeapon::Shrinker,
          showExpander ? Duke3DAmmo::ExpanderCells : Duke3DAmmo::ShrinkerCells, 135.0f, 194.0f },
        { Duke3DWeapon::Devastator, Duke3DAmmo::DevastatorRounds, 166.0f, 182.0f },
        { Duke3DWeapon::TripMine, Duke3DAmmo::TripMines, 166.0f, 188.0f },
        { Duke3DWeapon::FreezeRay, Duke3DAmmo::FreezerCells, 166.0f, 194.0f } };
    for (const WeaponCell &cell : cells)
    {
        const bool owned = player.OwnsWeapon(cell.weapon);
        const bool isCurrent = current == cell.weapon;
        std::int8_t shade = WeaponShadeNormal;
        if (isCurrent) shade = WeaponShadeCurrent;
        else if (!owned || (cell.weapon == Duke3DWeapon::PipeBomb &&
                            player.GetAmmo(cell.ammo) == 0)) shade = WeaponShadeMissing;
        // Slot keys are one more than the weapon index, with the freeze ray on 0.
        const int slot = cell.weapon == Duke3DWeapon::FreezeRay ? 0 :
            cell.weapon == Duke3DWeapon::Expander ? 7 :
            static_cast<int>(cell.weapon) + 1;
        DrawWeaponCell(view, assets, offsetX, offsetY, scale, slot, cell.x, cell.y,
                       player.GetAmmo(cell.ammo), shade);
    }

    if (playerController)
    {
        const Duke3DInventoryItem selected = playerController->GetSelectedInventoryItem();
        std::uint32_t tile = 0;
        const char *name = nullptr;
        double remaining = 0.0;
        switch (selected)
        {
        case Duke3DInventoryItem::Medkit: tile = 2460; name = "MEDKIT"; break;
        case Duke3DInventoryItem::Steroids:
            tile = 2469; name = "STEROIDS"; remaining = player.GetSteroidsRemaining(); break;
        case Duke3DInventoryItem::Jetpack:
            tile = 2467; name = "JETPACK"; remaining = player.GetJetpackRemaining(); break;
        case Duke3DInventoryItem::ScubaGear:
            tile = 2468; name = "SCUBA"; remaining = player.GetScubaRemaining(); break;
        case Duke3DInventoryItem::NightVision:
            tile = 2461; name = "NIGHT VISION"; remaining = player.GetNightVisionRemaining(); break;
        case Duke3DInventoryItem::ProtectiveBoots:
            tile = 2463; name = "PROTECTIVE BOOTS"; remaining = player.GetBootsRemaining(); break;
        case Duke3DInventoryItem::Count:
        default:
            break;
        }
        const std::int32_t count = player.GetInventoryCount(selected);
        if (name && count > 0)
        {
            DrawTile(view, assets, tile, offsetX + 244.0f * scale,
                     offsetY + (StatusBarTop + 24.0f) * scale, scale * 0.65f);
            std::string status = std::string(name) + " " + std::to_string(count);
            if (selected != Duke3DInventoryItem::Medkit)
            {
                status += remaining > 0.0 ? " ON " : " OFF ";
                if (remaining > 0.0)
                    status += std::to_string(static_cast<std::int32_t>(std::ceil(remaining)));
            }
            view.DrawText(offsetX + 253.0f * scale,
                          offsetY + (StatusBarTop + 23.0f) * scale,
                          status, 31, false);
        }
    }

    const auto drawKey = [&](bool owned, std::uint8_t palette, float logicalY)
    {
        if (owned)
            DrawTile(view, assets, 2471, offsetX + 287.0f * scale,
                     offsetY + logicalY * scale, scale, palette, 0);
    };
    drawKey(player.HasKeycard(Duke3DKeycard::Red), 23, StatusBarTop + 16.0f);
    drawKey(player.HasKeycard(Duke3DKeycard::Blue), 21, StatusBarTop + 23.0f);
    drawKey(player.HasKeycard(Duke3DKeycard::Yellow), 0, StatusBarTop + 30.0f);

    if (showTip)
        DrawTile(view, assets, tipTileToDraw, tipX, tipY, scale,
                 tipPalette, tipShade);

    if (!message.empty())
        view.DrawText(12.0f, 12.0f, message, 31, false);
}
