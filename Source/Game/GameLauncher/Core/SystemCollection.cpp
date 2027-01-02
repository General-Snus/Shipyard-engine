#include "ShipyardEngine.pch.h"

#include "Engine/PersistentSystems/System/SystemBase.h"

std::unordered_map<std::type_index, SystemBase*> SystemCollection::m_Systems;

void SystemCollection::AddSystem(SystemBase* system)
{
	m_Systems.emplace(std::type_index(typeid(*system)), system);
}

void SystemCollection::UpdateSystems(float delta)
{
	for (const auto& system : m_Systems)
	{
		system.second->Update(delta);
	}
}

void SystemCollection::ClearSystems()
{
	for (const auto& system : m_Systems)
	{
		delete system.second;
	}

	m_Systems.clear();
}
