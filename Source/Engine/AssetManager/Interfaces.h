#pragma once


class AvailableInInspector
{
public:
	virtual ~AvailableInInspector() = default;
	virtual bool InspectorView() = 0;

private:
	template <typename Self>
	bool Inspect(Self&& self)
	{
		return self.InspectorView();
	}
};
