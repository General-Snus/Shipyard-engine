#pragma once
#include "NetMessage/NetMessage.h"
#include "Tools/Utilities/DataStructures/CircularBuffer.h"
#include "Tools/Utilities/DataStructures/MathStructs.h"

class NetworkRunner;
class HeartBeatSystem
{
public:
	HeartBeatSystem() = default;
	void Update(NetworkRunner& runner);
	float rtt() const;
	float downlinkRate() const;
	bool ReceiveMessage(NetworkRunner& runner, const ReceivedMessage& msg);

private:
	void UpdateClient(NetworkRunner& runner) const;
	void DebugDraw(NetworkRunner& runner);
	Avg<float, 1000> downlinkPerSecond; // The server includes sent data per second to the client so it can compared to
										// its received data
	TimePoint lastReceivedHeartBeatMessage; // if client, also if server for no real reason
	CircularBuffer<float, 10> roundTripBuffer;
};
