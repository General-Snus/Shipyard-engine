#include "PersistentSystems.pch.h"

#include "../OnCollision.h"

#include <Engine/AssetManager/ComponentSystem/GameObject.h>
#include <Engine/AssetManager/ComponentSystem/Components/Collider.h>
#include <Engine/AssetManager/ComponentSystem/Components/Transform.h>
#include <Tools/Utilities/LinearAlgebra/Intersection.hpp>

void CollisionChecks::PruneStaleCollisions()
{
	OPTICK_EVENT();
	std::unordered_set<SY::UUID> liveOwners;
	for (const auto& collider : Scene::activeManager().GetAllComponents<Collider>())
	{
		liveOwners.insert(collider.GetOwner());
	}

	for (auto it = activeCollisions.begin(); it != activeCollisions.end();)
	{
		if (!liveOwners.contains(it->first))
		{
			it = activeCollisions.erase(it);
			continue;
		}
		for (auto inner = it->second.begin(); inner != it->second.end();)
		{
			if (!liveOwners.contains(inner->first))
			{
				inner = it->second.erase(inner);
			}
			else
			{
				++inner;
			}
		}
		++it;
	}
}

void CollisionChecks::Update(float delta)
{
	delta;
	PruneStaleCollisions();
	CheckColliders();
}

void CollisionChecks::CheckColliders()
{
	OPTICK_EVENT();
	int index = 1;
	const auto& listOfColliders = Scene::activeManager().GetAllComponents<Collider>();

	if (listOfColliders.size() <= 1)
	{
		return;
	}

	for (const auto& collider : listOfColliders)
	{
		const auto firstOwner = collider.GetOwner();
		if (!collider.IsActive() || !collider.gameObject().GetActive())
		{
			index++;
			continue;
		}

		const AABB3D<float>& firstCollider = collider.GetColliderAssetOfType<ColliderAssetAABB>()->ScaledAABB();
		for (size_t i = index; i < listOfColliders.size(); i++)
		{
			const auto secondOwner = listOfColliders[i].GetOwner();
			if (!listOfColliders[i].IsActive() || !listOfColliders[i].gameObject().GetActive())
			{
				continue;
			}

			const auto& secondCollider = listOfColliders[i].GetColliderAssetOfType<ColliderAssetAABB>()->ScaledAABB();

			if (IntersectionAABB<float>(firstCollider, secondCollider))
			{
				if (activeCollisions[firstOwner][secondOwner] == true)
				{
					// OnCollisionAlways()
				}
				else
				{
					Scene::activeManager().OnColliderEnter(firstOwner, secondOwner);
				}

				activeCollisions[firstOwner][secondOwner] = true;
			}
			else
			{
				if (activeCollisions[firstOwner][secondOwner] == true)
				{
					Scene::activeManager().OnColliderExit(collider.GetOwner(), secondOwner);
					activeCollisions[collider.GetOwner()][secondOwner] = false;
				}
			}
		}
		index++;
	}
}
