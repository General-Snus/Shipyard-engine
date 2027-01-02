#include "ShipyardEngine.pch.h"

#include <Editor/Editor/Core/GameState/GameState.h>
#include "Engine/PersistentSystems/System/SystemBase.h"


//dll split is kinda hard to deal with with current model, have to change approach
void GameLauncher::Stop()
{
	SystemCollection::ClearSystems();
}

void GameLauncher::TickSystems(float delta)
{
	SystemCollection::UpdateSystems(delta);
}
