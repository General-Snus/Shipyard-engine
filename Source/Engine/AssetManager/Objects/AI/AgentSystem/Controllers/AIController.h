#pragma once
#include "../PollingStations/Target_PollingStation.h"
#include "DefaultControllers/PollingController.h"

class AIController : public PollingController, public Reflectable<AIController>
{
public:
	reflectable(AIController) explicit AIController(MultipleTargets_PollingStation* aTargetsPollingStation,
													MultipleTargets_PollingStation* formationStation);
	bool Update(GameObject input) override;
	void Receive(const AIEvent& aEvent) override;
	bool ComponentRequirement(GameObject input) override;

private:
	PollingStation* FormationStation;
};


REFL_AUTO(type(AIController))
