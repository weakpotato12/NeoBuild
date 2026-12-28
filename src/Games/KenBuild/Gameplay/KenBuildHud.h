#pragma once

#include <SDK/BuildGame.h>

class KenBuildPlayerController;
class KenBuildCombatSystem;

class KenBuildHud final
{
public:
    void Render(const BuildGameImports &imports,
                const KenBuildPlayerController &player,
                const KenBuildCombatSystem &combat,
                bool showAutomap) const;
};
