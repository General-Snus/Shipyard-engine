#pragma once
#include <typeinfo>
#include <typeindex>
#include <unordered_map>

class SystemBase
{
public:
	SystemBase() = default;
	virtual ~SystemBase() = default;
	virtual void Update(float delta) = 0;
};

class SystemCollection
{
public:
	static void AddSystem(SystemBase* system);

	template <typename T>
	static void AddSystem(T* system)
	{
		m_Systems.emplace(std::type_index(typeid(T)), dynamic_cast<SystemBase*>(system));
	}

	template <typename T>
	static void AddSystem()
	{
		auto* system = new T();
		m_Systems.emplace(std::type_index(typeid(T)), system);
	}

	template <typename T>
	static T* GetSystem()
	{
		if (m_Systems.contains(std::type_index(typeid(T))))
		{
			return dynamic_cast<T*>(m_Systems[std::type_index(typeid(T))]);
		}
		auto* system = new T();
		m_Systems.emplace(std::type_index(typeid(T)), system);
		return system;
	}

	static void UpdateSystems(float delta);
	static void ClearSystems();

private:
	static std::unordered_map<std::type_index, SystemBase*> m_Systems;
};
