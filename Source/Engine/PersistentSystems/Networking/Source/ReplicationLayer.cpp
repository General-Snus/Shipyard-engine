#include "PersistentSystems.pch.h"
#include "../NetworkRunner.h"
#include "../ReplicationLayer.h"
#include "Engine/AssetManager/ComponentSystem/Components/Network/NetworkSync.h"
#include "Engine/AssetManager/ComponentSystem/Components/Transform.h"
#include "Networking/NetMessage/NetMessage.h"
#include "Networking/NetMessage/PlayerSyncMessage.h"
#include "Networking/NetworkStructs.h"

#include "Engine/AssetManager/ComponentSystem/Components/MeshRenderer.h"
#include "Engine/AssetManager/ComponentSystem/GameObject.h"
#include "Engine/AssetManager/ComponentSystem/GameObjectManager.h"
#include "Engine/AssetManager/GameResourcesLoader.h"
#include "Engine/AssetManager/Objects/BaseAssets/MaterialAsset.h"
#include "Engine/PersistentSystems/Scene.h"
#include "Engine\GraphicsEngine\Renderer.h"
#include "Networking\Remote.h"
#include "Optick\include\optick.h"
#include "Tools/Logging/Logging.h"
#include "Tools/Utilities/Color.h"
#include "Tools\Utilities\DataStructures\QuadTree.h"
#include "Tools\Utilities\LinearAlgebra\Vector2.hpp"
#include "Tools\Utilities\LinearAlgebra\Vector3.hpp"
#include "bit"
#include "ranges"
#include <cassert>
#include <chrono>
#include <functional>

ReplicationLayer::ReplicationLayer() : spacialFrequencyCulling(0, 0, 100.0f)
{
}

// Here you fucker, begin here. Make sure the AOI is registed not transported
void ReplicationLayer::fixedNetworkUpdate(NetworkRunner& runner)
{
	OPTICK_EVENT();

	if (runner.IsServer)
	{
		server_ReadIncoming(runner);
		server_fixedNetworkUpdate(runner);
	}
	else
	{
		client_ReadIncoming(runner);
		client_fixedNetworkUpdate(runner);
	}
	spacialFrequencyCulling.Draw(GetRenderer().debugDrawer);
}

void ReplicationLayer::server_ReadIncoming(NetworkRunner& runner)
{
	if (runner.messagesMap.contains(RegisterPlayerMessage::type))
	{
		for (auto& message : runner.messagesMap.at(RegisterPlayerMessage::type))
		{
			auto msg = std::bit_cast<RegisterPlayerMessage>(message.message);
			auto remoteAoI = msg.ReadMessage();

			if (Remote* remote = runner.IdToRemote(msg.GetId()))
			{
				remote->areaOfInterest = remoteAoI;
			}

			if (!idToObjectMap.contains(remoteAoI.owner))
			{
				if (remotePlayerCallbackList.empty())
				{
					pendingRemotePlayers.insert(remoteAoI.owner);
				}
				else
				{
					for (auto& callback : remotePlayerCallbackList)
					{
						callback(remoteAoI.owner);
					}
				}
			}
		}
	}
	if (runner.messagesMap.contains(TransformSyncMessage::type))
	{
		// Client authoritative uploads (ex: a client moving its own player), apply them to our local object
		// so that the regular server broadcast picks the new state up
		for (auto& message : runner.messagesMap.at(TransformSyncMessage::type))
		{
			auto msg = std::bit_cast<TransformSyncMessage>(message.message);
			auto data = msg.ReadMessage();

			if (!idToObjectMap.contains(data.uniqueComponentId))
			{
				continue;
			}

			auto& transform = idToObjectMap.at(data.uniqueComponentId).gameObject().transform();
			transform.SetPosition(data.myPosition);
			transform.SetQuatF(data.myQuaternion);
			transform.SetScale(data.myScale);
		}
	}
	if (runner.messagesMap.contains(InputEventMessage::type))
	{
		for (auto& message : runner.messagesMap.at(InputEventMessage::type))
		{
			auto msg = std::bit_cast<InputEventMessage>(message.message);
			auto inputEvent = msg.ReadMessage();
		}
	}
	if (runner.messagesMap.contains(QueryObjectStatus::type))
	{
		for (auto& message : runner.messagesMap.at(QueryObjectStatus::type))
		{
			auto msg = std::bit_cast<QueryObjectStatus>(message.message);
			auto statusMessage = msg.ReadMessage();
			auto id = statusMessage.uniqueNetworkObject;

			auto existsOnServer = idToObjectMap.contains(id);
			auto existsOnClient = statusMessage.isSpawned;

			Remote* remote = runner.IdToRemote(msg.GetId());
			if (!remote)
			{
				LOGGER.Warn("Got a status message from a unconnected client, thats weird");
				continue;
			}
			if (existsOnServer == existsOnClient)
			{
				continue;
			}

			if (existsOnServer && !existsOnClient)
			{
				auto spawnMessage = GetObjectSpawnMessage(idToObjectMap.at(id));
				runner.SendTo(remote, spawnMessage, NetworkConnection::Protocol::TCP);
			}

			if (!existsOnServer && existsOnClient)
			{
				DestroyObjectMessage createObjectMessage;
				createObjectMessage.SetMessage(id);
				runner.SendTo(remote, createObjectMessage, NetworkConnection::Protocol::TCP);
			}
		}
	}
}

void ReplicationLayer::server_fixedNetworkUpdate(NetworkRunner& runner)
{
	OPTICK_EVENT();
	for (auto& networkedTransform : Scene::activeManager().GetAllComponents<NetworkTransform>())
	{
		auto activeConnections =
			runner.remoteConnections | std::ranges::views::filter([&](auto&& x) {
				const auto syncRate = ShouldSpacialCull(networkedTransform.myPosition, x.GetAreaOfInterest());
				return x.isConnected &&
					   (networkedTransform.neverNotSync || syncRate != Networking::SyncRates::noUpdate);
				//&& networkedTransform.ShouldSync(runner, syncTimes[Cast<int>(std::clamp(syncRate,
				// Networking::SyncRates::low, Networking::SyncRates::high))]);
			});

		auto& transform = networkedTransform.transform();
		// std::ranges::for_each(activeConnections, [&](auto&& x)
		//{
		//	auto& connectionCuller = spacialFrequencyCulling.GetDataForObject(x.GetId());
		//	connectionCuller.id = x.GetId();
		//	const auto syncRate = ShouldSpacialCull(networkedTransform.myPosition, x.GetAreaOfInterest());
		//	connectionCuller.frequencyInverse = syncTimes[Cast<int>(std::clamp(syncRate, Networking::SyncRates::low,
		// Networking::SyncRates::high))];
		// });
		// if(!transform.GetIsDirty()) {
		//	continue;
		// }

		networkedTransform.myPosition = transform.myPosition;
		networkedTransform.myQuaternion = transform.myQuaternion;
		networkedTransform.myScale = transform.myScale;

		TransformSyncData data{networkedTransform.GetServerID(), networkedTransform.myPosition,
							   networkedTransform.myQuaternion, networkedTransform.myScale};

		TransformSyncMessage composedTransformUpdate;
		composedTransformUpdate.SetMessage(data);
		runner.Multicast(composedTransformUpdate, activeConnections, NetworkConnection::Protocol::UDP);
	}
}

void ReplicationLayer::client_fixedNetworkUpdate(NetworkRunner& runner)
{
	OPTICK_EVENT();

	auto now = runner.serverTime();
	const auto ownId = aoi.owner;

	// Check up to date idToObjectMap
	for (const auto& networkedTransform : Scene::activeManager().GetAllComponents<NetworkTransform>())
	{
		if (networkedTransform.GetServerID() == ownId)
		{
			continue; // Our own player is locally authoritative, never cull it
		}
		if (!idToObjectMap.contains(networkedTransform.GetServerID()))
		{
			Scene::activeManager().DeleteGameObject(networkedTransform.gameObject());
			continue;
		}
	}

	for (auto& networkedTransform : Scene::activeManager().GetAllComponents<NetworkTransform>())
	{
		if (networkedTransform.GetServerID() != ownId)
		{
			continue;
		}

		// Our own player: keep the area of interest centered on it and upload our authoritative
		// transform to the server so it can be rebroadcast to the other remotes
		auto& transform = networkedTransform.transform();
		aoi.area.Center = transform.GetPosition();

		TransformSyncData data{ownId, transform.myPosition, transform.myQuaternion, transform.myScale};
		TransformSyncMessage uploadMessage;
		uploadMessage.SetMessage(data);
		runner.Send(uploadMessage, NetworkConnection::Protocol::UDP);
	}

	// Interpolationsystem
	for (auto& networkedTransform : Scene::activeManager().GetAllComponents<NetworkTransform>())
	{
		if (networkedTransform.GetServerID() == ownId)
		{
			continue; // Locally authoritative, no interpolation
		}

		auto& transform = networkedTransform.transform();

		// networkedTransform.translationInterpolation is in unit(meter) per second
		std::chrono::duration<float> timeDifference = now - networkedTransform.GetLastSyncTime(); // Time
		const auto delta = timeDifference.count();
		// networkedTransform.translationInterpolation = networkedTransform.myPosition - transform.myPosition; //
		// Distance

		// Distance/Time = velocity
		// LOGGER.LogC("Delta at fixed update", delta);
		auto newPosition = networkedTransform.myPosition + networkedTransform.translationInterpolation * delta;
		// auto newQuaternion = figure this fucker out sometime * secondsDifference;
		transform.SetPosition(newPosition);
		transform.SetQuatF(networkedTransform.myQuaternion);
		transform.SetScale(networkedTransform.myScale);
	}
}

void ReplicationLayer::client_ReadIncoming(NetworkRunner& runner)
{
	OPTICK_EVENT();

	if (runner.messagesMap.contains(DestroyObjectMessage::type))
	{
		for (auto& message : runner.messagesMap.at(DestroyObjectMessage::type))
		{
			auto msg = std::bit_cast<DestroyObjectMessage>(message.message);
			auto id = msg.ReadMessage();

			if (idToObjectMap.contains(id))
			{
				Scene::activeManager().DeleteGameObject(idToObjectMap.at(id).gameObject());
				idToObjectMap.erase(id);
			}
		}
	}
	if (runner.messagesMap.contains(RegisterPlayerMessage::type))
	{
		for (auto& message : runner.messagesMap.at(RegisterPlayerMessage::type))
		{
			auto& msg = message.message.AsMessage<RegisterPlayerMessage>();
			auto messageContent = msg.ReadMessage();
			auto id = messageContent.owner;

			if (!idToObjectMap.contains(id))
			{
				for (auto& i : callbackList)
				{
					i(id);
				}
				callbackList.clear();
			}
		}
	}

	if (runner.messagesMap.contains(CreateObjectMessage::type))
	{
		for (auto& message : runner.messagesMap.at(CreateObjectMessage::type))
		{
			auto msg = std::bit_cast<CreateObjectMessage>(message.message);
			auto messageContent = msg.ReadMessage();
			auto id = messageContent.uniqueComponentId;

			if (!idToObjectMap.contains(id))
			{
				CreateBallGameObject(id);
			}
		}
	}

	auto now = runner.serverTime();
	if (runner.messagesMap.contains(TransformSyncMessage::type))
	{
		for (auto& transformMessage : runner.messagesMap.at(TransformSyncMessage::type))
		{
			auto msg = std::bit_cast<TransformSyncMessage>(transformMessage.message);
			TransformSyncData messageContent = msg.ReadMessage();
			auto id = messageContent.uniqueComponentId;

			if (id == aoi.owner)
			{
				continue; // Our own player is locally authoritative, ignore server echoes of it
			}

			if (!idToObjectMap.contains(id))
			{
				AskServerObjectStatus(id, runner);
				continue;
			}

			auto& netTransform = idToObjectMap.at(id).GetComponent<NetworkTransform>();
			auto previousSyncTime = netTransform.GetLastSyncTime();

			if (msg.TimeSent() < previousSyncTime)
			{
				continue;
			}
			netTransform.Synced(msg.TimeSent());
			auto newSyncTime = netTransform.GetLastSyncTime();


			auto dt = std::chrono::duration<float>(newSyncTime - previousSyncTime).count();

			netTransform.translationInterpolation = (messageContent.myPosition - netTransform.myPosition) / dt;

			netTransform.myPosition = messageContent.myPosition;
			netTransform.myQuaternion = messageContent.myQuaternion;
			netTransform.myScale = messageContent.myScale;
		}
	}
}

void ReplicationLayer::CallbackOnPlayerCreated(std::function<void(NetworkedId)> f)
{
	callbackList.push_back(f);
}

void ReplicationLayer::CallbackOnRemotePlayerRegistered(std::function<void(NetworkedId)> f)
{
	remotePlayerCallbackList.push_back(f);

	// Flush any remote players that registered before a callback existed
	for (const auto& pendingId : pendingRemotePlayers)
	{
		for (auto& callback : remotePlayerCallbackList)
		{
			callback(pendingId);
		}
	}
	pendingRemotePlayers.clear();
}

bool ReplicationLayer::RegisterLocalObject(const NetworkObject& object)
{
	if (idToObjectMap.contains(object.GetServerID()))
	{
		return false;
	}

	idToObjectMap.emplace(object.GetServerID(), object);
	return true;
}

void ReplicationLayer::UnregisterLocalObject(const NetworkObject& object)
{
	idToObjectMap.erase(object.GetServerID());
}

// TODO, you know what to do
void ReplicationLayer::CreateBallGameObject(NetworkedId& id)
{
	GameObject ball = GameObject::Create("Ball");
	auto& renderer = ball.AddComponent<MeshRenderer>("Models/BallEradicationGame/Sphere.fbx");
	if (const auto mat = Resources.ForceLoad<Material>("TreeMaterial"))
	{
		mat->SetColor(ColorManagerInstance.GetColor("Red"));
		renderer.SetMaterial(mat);
	}

	ball.AddComponent<NetworkObject>(id);
	ball.AddComponent<NetworkTransform>();

	idToObjectMap.emplace(id, ball.GetComponent<NetworkObject>());
}

void ReplicationLayer::AskServerObjectStatus(const NetworkedId& id, NetworkRunner& runner)
{
	LOGGER.Warn("Received transform for not yet created object");


	// If something is fucky we request the server to send appropriate message to set us right, ex: if missing it send a
	// create
	QueryObjectStatus queryMsg;

	NetworkObjectStatus queryData;
	queryData.uniqueNetworkObject = id;
	queryData.isSpawned = false;

	queryMsg.SetMessage(queryData);

	runner.Send(queryMsg, NetworkConnection::Protocol::TCP);
}

void ReplicationLayer::ReceiveMessage(const NetMessage&)
{
}

CreateObjectMessage ReplicationLayer::GetObjectSpawnMessage(const NetworkObject& object)
{
	GameobjectInformation data;

	data.uniqueComponentId = object.GetServerID();
	for (const auto& cmp : object.gameObject().GetAllComponents())
	{
		data.listOfComponentsNames.emplace_back(cmp->GetTypeInfo().Name());
	}

	CreateObjectMessage createObjectMessage;
	createObjectMessage.SetMessage(data);
	return createObjectMessage;
}

// Creates a object locally and
bool ReplicationLayer::RegisterObject(const NetworkRunner& runner, const NetworkObject& object)
{
	OPTICK_EVENT();

	assert(runner.IsServer);

	if (!idToObjectMap.contains(object.GetServerID()))
	{
		// All registered objects have been sent to the clients
		auto spawnMessage = GetObjectSpawnMessage(object);
		runner.Broadcast(spawnMessage, NetworkConnection::Protocol::TCP);
		idToObjectMap.emplace(object.GetServerID(), object);

		auto position = new cullerPosition{object.GetServerID(), 60.0f, 0.0f};

		auto gridObject = new TreeObject<cullerPosition>(position);
		gridObject->border = Border2D(Vector2f(object.transform().GetPosition().x, object.transform().GetPosition().z),
									  Vector2f(1.0f, 1.0f));
		gridObject->color = ColorManagerInstance.GetColor("Green");
		spacialFrequencyCulling.AddObject(gridObject);
		return true;
	}

	return false;
}

bool ReplicationLayer::UnRegisterObject(const NetworkRunner& runner, const NetworkObject& object)
{
	OPTICK_EVENT();
	assert(runner.IsServer);

	if (idToObjectMap.contains(object.GetServerID()))
	{
		// All registered objects have been sent to the clients
		DestroyObjectMessage createObjectMessage;
		createObjectMessage.SetMessage(object.GetServerID());
		runner.Broadcast(createObjectMessage, NetworkConnection::Protocol::TCP);
		idToObjectMap.erase(object.GetServerID());
		return true;
	}
	return false;
}

void ReplicationLayer::RegisterPlayerAOI(Networking::AreaOfInterest newAOI)
{
	aoi = newAOI;
}

bool ReplicationLayer::ContainsObject(const NetworkedId& id) const
{
	return idToObjectMap.contains(id);
}

const NetworkObject* ReplicationLayer::TryFetchNetworkObject(const NetworkedId& id) const
{
	if (!ContainsObject(id))
	{
		return nullptr;
	}

	return &idToObjectMap.at(id);
}

Networking::AreaOfInterest ReplicationLayer::AOI() const
{
	return aoi;
}

void ReplicationLayer::Close()
{
	idToObjectMap.clear();
}

Networking::SyncRates ReplicationLayer::ShouldSpacialCull(Vector3f positionOfObject,
														  Networking::AreaOfInterest remoteZone) const
{
	if (remoteZone.area.IsInside(positionOfObject))
	{
		return Networking::SyncRates::high;
	}
	else if (remoteZone.area.Expanded(remoteZone.area.GetRadius() * 4).IsInside(positionOfObject))
	{
		return Networking::SyncRates::low;
	}
	else
	{
		return Networking::SyncRates::noUpdate;
	}
}
