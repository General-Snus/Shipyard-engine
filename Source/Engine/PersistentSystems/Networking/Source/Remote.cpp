#include "PersistentSystems.pch.h"
#include "../Remote.h"

#include <Tools/Logging/Logging.h>
#include <Tools/Utilities/Math.hpp>
#include "Engine/PersistentSystems/Networking/NetMessage/NetMessage.h"
#include <Networking/NetMessage/StringMessages.h>
#include "Networking/NetworkRunner.h"

void Remote::Close()
{ // todo
	OPTICK_EVENT();
	receiveTCP.request_stop();
	remoteConnection.Close();
	isConnected = false;
	hasConnectedOverUDP = false;
	nickname = "RemoteNickname";
	id = NetworkedId{};
	lastReceivedMessageTime = {};
	lastHeartbeatTime = {};
	roundTrip = {};
	Consume();
}

const std::vector<Remote::RemoteReceivedMessage>& Remote::Read()
{
	std::scoped_lock remoteLock(messageMutex);
	return messages;
}

void Remote::Consume()
{
	std::scoped_lock remoteLock(messageMutex);
	messages.clear();
}

void Remote::TryUDPConnection(NetAddress serverAddress)
{
	serverAddress;
}

NetAddress Remote::AddressByProtocol(NetworkConnection::Protocol protocol) const
{
	switch (protocol)
	{
	case NetworkConnection::Protocol::UDP:
		return serverUDPAddress;
		break;
	case NetworkConnection::Protocol::TCP:
		return remoteConnection.Address();
		break;
	default:
		std::unreachable();
		break;
	}
}

float Remote::rtt() const
{
	return float(roundTripBuffer.Sum()) / (float) roundTripBuffer.Count();
}

Networking::AreaOfInterest Remote::GetAreaOfInterest() const
{
	return areaOfInterest;
}

void Remote::collectReceivedMessages(std::stop_token stop_token)
{
	NetMessage incomingMessage;
	NetAddress receivedFromAddress;

	OPTICK_THREAD("Remote::collectReceivedMessages");
	while (!stop_token.stop_requested())
	{
		int error = remoteConnection.ReceiveTCP(&incomingMessage, &receivedFromAddress);
		if (error == ReceiveSuccessful)
		{
			std::scoped_lock lock(messageMutex);
			readDataPerFrame += sizeof(incomingMessage);
			// bit discusting but here we go
			if (incomingMessage.myType == eNetMessageType::NewConnection)
			{
				auto message = std::bit_cast<HandshakeMessage>(incomingMessage);
				nickname = message.ReadMessage();
				id = message.GetId();
			}

			lastReceivedMessageTime = std::chrono::high_resolution_clock::now();
			RemoteReceivedMessage recv{incomingMessage, receivedFromAddress};

			messages.emplace_back(recv);
		}
		else
		{
			isConnected = false;
			this->Close();
			LOGGER.Err(std::format("Remote connection encountered errors and will shut down. {}",
								   Networking::GetWSAErrorString(error)));
		}
	}
}
