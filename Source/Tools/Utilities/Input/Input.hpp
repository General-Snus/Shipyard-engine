#pragma once
#define NOMINMAX
#include <bitset>
#include <Windows.h>
#include <WinUser.h>
#include <Tools/Utilities/System/ServiceLocator.h>
#include "Tools/Utilities/Guard.h"
#include "EnumKeys.h"
#include "../LinearAlgebra/Vector2.hpp"
#include "Editor/Editor/Windows/Window.h"
#include "Tools/Logging/Logging.h"

#define Input ServiceLocator::Instance().GetService<InputManager>()

class InputManager : public Singleton
{
public:
	InputManager();

	bool IsKeyHeld(int aKeyCode) const;
	bool IsKeyHeld(Keys aKeyCode) const;
	bool IsKeyPressed(int aKeyCode) const;
	bool IsKeyPressed(Keys aKeyCode) const;
	bool IsKeyReleased(int aKeyCode) const;
	bool IsKeyReleased(Keys aKeyCode) const;
	Vector2<float> GetMousePositionNDC() const;
	static Vector2<float> GetMousePositionNDC(const Vector2<float>& mp);
	Vector2f GetMousePosition() const;
	Vector2f GetMousePositionDelta() const;
	bool UpdateMouseInput();
	// Positive is forward away from user
	float GetMouseWheelDelta() const;
	unsigned int GetLastPressedKey() const;
	bool UpdateEvents(UINT message, WPARAM wParam, LPARAM lParam);
	void Update();

	struct State
	{
		std::bitset<256> currentFrameUpdate;
		std::bitset<256> liveKeyUpdate;
		std::bitset<256> lastFrameUpdate;
		unsigned int lastPressedKey{};
		float mouseWheelDelta{};
		Vector2<float> mousePosition;
		Vector2<float> lastMousePosition;
	};

	State CaptureState() const;
	void RestoreState(const State& aState);
	void ClearState();

	auto ScopedClear(bool aArmed)
	{
		State state{};
		if (aArmed)
		{
			state = CaptureState();
			ClearState();
		}

		auto func = [this, state]() { RestoreState(state); };
		using f = decltype(func);

		if (aArmed)
		{
			return InlineGuard(std::move(func));
		}

		return InlineGuard<f>{};
	}

	float g_MouseWheelDeadZone = 10;

private:
	HWND hwnd;
	State myState;
};

inline InputManager::InputManager()
{
	hwnd = WindowInstance.windowHandler;
}

inline bool InputManager::IsKeyHeld(const int aKeyCode) const
{
	return (myState.currentFrameUpdate[aKeyCode] && myState.lastFrameUpdate[aKeyCode]);
}

inline bool InputManager::IsKeyHeld(const Keys aKeyCode) const
{
	return (myState.currentFrameUpdate[static_cast<int>(aKeyCode)] && myState.lastFrameUpdate[static_cast<int>(aKeyCode)]);
}

inline bool InputManager::IsKeyPressed(const int aKeyCode) const
{
	return (myState.currentFrameUpdate[aKeyCode] && !myState.lastFrameUpdate[aKeyCode]);
}

inline bool InputManager::IsKeyPressed(const Keys aKeyCode) const
{
	return (myState.currentFrameUpdate[static_cast<int>(aKeyCode)] && !myState.lastFrameUpdate[static_cast<int>(aKeyCode)]);
}

inline bool InputManager::IsKeyReleased(const int aKeyCode) const
{
	return (!myState.currentFrameUpdate[aKeyCode] && myState.lastFrameUpdate[aKeyCode]);
}

inline bool InputManager::IsKeyReleased(const Keys aKeyCode) const
{
	return (!myState.currentFrameUpdate[static_cast<int>(aKeyCode)] && myState.lastFrameUpdate[static_cast<int>(aKeyCode)]);
}

inline Vector2<float> InputManager::GetMousePositionNDC() const
{
	const Vector2ui res = {WindowInstance.Width(), WindowInstance.Height()};
	return Vector2f(std::clamp(2.f * (myState.mousePosition.x / static_cast<float>(res.x)) - 1.0f, -1.0f, 1.0f),
					std::clamp(1.0f - 2.f * (myState.mousePosition.y / static_cast<float>(res.y)), -1.0f, 1.0f));
}

inline Vector2<float> InputManager::GetMousePositionNDC(const Vector2<float>& mp)
{
	const Vector2ui res = {WindowInstance.Width(), WindowInstance.Height()};
	return Vector2f(std::clamp(2.f * (mp.x / static_cast<float>(res.x)) - 1.0f, -1.0f, 1.0f),
					std::clamp(1.0f - 2.f * (mp.y / static_cast<float>(res.y)), -1.0f, 1.0f));
}

inline Vector2<float> InputManager::GetMousePosition() const
{
	return myState.mousePosition;
}

inline Vector2<float> InputManager::GetMousePositionDelta() const
{
	return (GetMousePositionNDC(myState.mousePosition) - GetMousePositionNDC(myState.lastMousePosition));
}

inline float InputManager::GetMouseWheelDelta() const
{
	return myState.mouseWheelDelta;
}

inline bool InputManager::UpdateMouseInput()
{
	myState.lastMousePosition = myState.mousePosition;

	return true;
}

inline unsigned int InputManager::GetLastPressedKey() const
{
	return myState.lastPressedKey;
}

inline bool InputManager::UpdateEvents(UINT message, WPARAM wParam, LPARAM lParam)
{
	lParam;
	switch (message)
	{
	case WM_KEYDOWN:
		myState.liveKeyUpdate[wParam] = true;
		myState.lastPressedKey = static_cast<unsigned int>(wParam);
		return true;
	case WM_KEYUP:
		myState.liveKeyUpdate[wParam] = false;
		return true;

	case WM_LBUTTONDOWN:
		myState.lastPressedKey = 0x01;
		myState.liveKeyUpdate[0x01] = true;
		return true;
	case WM_LBUTTONUP:
		myState.liveKeyUpdate[0x01] = false;
		return true;
	case WM_RBUTTONDOWN:
		myState.lastPressedKey = 0x02;
		myState.liveKeyUpdate[0x02] = true;
		return true;
	case WM_RBUTTONUP:
		myState.liveKeyUpdate[0x02] = false;
		return true;

	case WM_MBUTTONDOWN:
		myState.lastPressedKey = 0x04;
		myState.liveKeyUpdate[0x04] = true;
		return true;

	case WM_MBUTTONUP:
		myState.liveKeyUpdate[0x04] = false;
		return true;

	case WM_MOUSEWHEEL:
		myState.mouseWheelDelta = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam));
		return true;

	case WM_MOUSEMOVE: {
		POINT pt = {0, 0};
		if (GetCursorPos(&pt))
		{
			// if (ScreenToClient(hwnd, &pt))
			{
				myState.mousePosition.x = static_cast<float>(pt.x);
				myState.mousePosition.y = static_cast<float>(pt.y);
			}
		}

		return true;
	}

	default:
		return false;
	}
}

inline void InputManager::Update()
{
	myState.lastFrameUpdate = myState.currentFrameUpdate;
	myState.currentFrameUpdate = myState.liveKeyUpdate;
	myState.mouseWheelDelta = 0.0f;
	UpdateMouseInput();
}

inline InputManager::State InputManager::CaptureState() const
{
	return myState;
}

inline void InputManager::RestoreState(const State& aState)
{
	myState = aState;
}

inline void InputManager::ClearState()
{
	myState = State{};
}
