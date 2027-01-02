#include "GameState.h"
#include <Windows.h>

#include <libloaderapi.h>
#include <Editor/Editor/Core/Editor.h>
#include <Engine/PersistentSystems/Scene.h>
#include <Tools/Logging/Logging.h>
#include <Engine/PersistentSystems/Physics/PhysXInterpeter.h>
#include "Engine/PersistentSystems/Networking/NetworkRunner.h"
#include "Tools/Utilities/Input/Input.hpp"
#include "Tools/Utilities/ExceptionGuard.h"
#include "DirectX/DX12/Graphics/GPU.h"
#include "Helpers/ImGuiHelpers.h"

GameState::GameState() = default;

void GameState::Intialize(std::filesystem::path aPathToProjectFolder)
{
	pathToProjectFolder = aPathToProjectFolder;
	m_EditorBackupScene = GetEditor().GetActiveScene();
}

bool GameState::AttemptDllLoad()
{
	OPTICK_EVENT();
	dllHandle = LoadLibrary(L"GameLauncher.dll");
	if (!dllHandle)
	{
		LOGGER.Err("Failed to load DLL!");
		return false;
	}

	dllFunction = reinterpret_cast<EntryPoint>(GetProcAddress(static_cast<HMODULE>(dllHandle), "entrypointMain"));
	dllFunctionExit = reinterpret_cast<ExitPoint>(GetProcAddress(static_cast<HMODULE>(dllHandle), "exitPoint"));
	if (!(dllFunction && dllFunctionExit))
	{
		LOGGER.Err("Failed to get DLL function !");
		FreeLibrary(static_cast<HMODULE>(dllHandle));
		return false;
	}

	m_GameLauncher = dllFunction();
	return true;
}

void GameState::StartPlaySession()
{
	OPTICK_EVENT();
	if (IsLoading || IsPlaying || IsPaused)
	{
		IsPaused = false;
		IsPlaying = true;
		return;
	}

	m_GameScene = std::make_shared<Scene>("GameScene");
	m_EditorBackupScene = GetEditor().GetActiveScene();
	m_GameScene->merge(*m_EditorBackupScene);
	GetEditor().SetActiveScene(m_GameScene);

	SessionConfiguration config = {SessionConfiguration::GameMode::AutoHostOrClient};

	Runner.StartSession(config);

	// If you start here, all the copied gameobjects now point to the wrong scene and causes issue
	IsLoading = true;
	AttemptDllLoad();
	IsPlaying = true;
}

void GameState::EndPlaySession()
{
	OPTICK_EVENT();
	Runner.Close();

	GetEditor().SetActiveScene(m_EditorBackupScene);
	GetGPU().WaitForIdle();
	if (m_GameScene)
	{
		m_GameScene->unload();
	}

	if (dllFunction)
	{
		m_GameScene = std::make_shared<Scene>("GameScene");
		try
		{
			LOGGER.Err("Failed to get DLL function !");
			dllFunction = nullptr;
		}
		catch (const std::exception& e)
		{
			LOGGER.Critical(e, 0);
		}
	}

	
	if (m_GameLauncher)
	{
		m_GameLauncher->Stop();
	}
	Shipyard_PhysXInstance.resetScene();
	if (!IsPlaying)
	{
		return;
	}

	IsPlaying = false;
	IsPaused = false;
}

void GameState::PausePlaySession()
{
	IsPaused = true;
}

void GameState::Init()
{
	OPTICK_EVENT();
	OPTICK_EVENT();
	if (m_GameLauncher)
	{
		m_GameLauncher->SyncServices(ServiceLocator::Instance());
		m_GameLauncher->Init();
	}
}

void GameState::Start()
{
	OPTICK_EVENT();
	if (m_GameLauncher)
	{
		m_GameLauncher->Start();
	}
}

void GameState::Update(float delta)
{
	OPTICK_EVENT();

	if (Input.IsKeyPressed(Keys::F5))
	{
		if (IsPlaying)
		{
			EndPlaySession();
		}
		else
		{
			StartPlaySession();
		}
		return;
	}

	auto inputClear = Input.ScopedClear(!IsFocused); // waow raii

	std::string error;
	if (!RunGuarded(
			[this, delta]() {
				if (IsLoading)
				{
					IsLoading = false;
					Init();
					Start();
				}

				if (m_GameLauncher && !IsPaused && IsPlaying)
				{
					Runner.Update();
					Scene::activeManager().Update();
					m_GameLauncher->TickSystems(delta);
					m_GameLauncher->Update(delta);

					if (IsFocused)
					{
						Mapper.Update();
					}
				}
			},
			error, "Game update"))
	{
		LOGGER.Err(error);
	}
}

void GameLauncher::SyncServices(ServiceLocator& serviceLocator)
{
	ServiceLocator::SyncInstances(serviceLocator);
	InitializeOnNewContext(serviceLocator.GetService<ImGui::ImGuiContextHolder>());
}
