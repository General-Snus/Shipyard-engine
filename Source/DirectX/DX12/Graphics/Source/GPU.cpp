#include "DirectXHeader.pch.h"

#include "../GPU.h"
#include <DDSTextureLoader.h>
#include <ResourceUploadBatch.h>
#include <WICTextureLoader.h>
#include <DescriptorHeap.h>
#include "DirectX/DX12/Graphics/CommandQueue.h"
#include "DirectX/DX12/Graphics/CommandList.h"
#include "DirectX/DX12/Graphics/ResourceStateTracker.h"
#include "DirectX/DX12/Graphics/Resources/Texture.h" 

using namespace DirectX;

bool GPU::Initialize(HWND aWindowHandle, bool enableDeviceDebug, Vector2ui backbufferResolution)
{
	m_Width = backbufferResolution.x;
	m_Height = backbufferResolution.y;

	m_Swapchain = std::make_unique<GPUSwapchain>();

	m_DirectCommandQueue = std::make_shared<GPUCommandQueue>();
	m_CopyCommandQueue = std::make_shared<GPUCommandQueue>();
	m_ComputeCommandQueue = std::make_shared<GPUCommandQueue>();

	UINT dxgiFactoryFlags = 0;
	if (enableDeviceDebug)
	{
#if !USE_NSIGHT_AFTERMATH
		Ref<ID3D12Debug6> debugController;
		const auto           result = D3D12GetDebugInterface(IID_PPV_ARGS(debugController.GetAddressOf()));
		if (SUCCEEDED(result))
		{
			debugController->EnableDebugLayer();
			debugController->SetEnableGPUBasedValidation(TRUE);
			debugController->SetEnableSynchronizedCommandQueueValidation(TRUE);
			debugController->SetEnableAutoName(TRUE);

			//  Enable additional debug layers.
			dxgiFactoryFlags |= DXGI_CREATE_FACTORY_DEBUG;
		}
		Ref<ID3D12DeviceRemovedExtendedDataSettings> pDredSettings;
		if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(pDredSettings.GetAddressOf()))))
		{
			// Turn on AutoBreadcrumbs and Page Fault reporting
			pDredSettings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
			pDredSettings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
		}
#endif
	}

#if USE_NSIGHT_AFTERMATH
	m_hAftermathCommandListContext = nullptr;
	m_gpuCrashTracker = new GpuCrashTracker(m_markerMap);
	m_frameCounter = 0;
	// Enable Nsight Aftermath GPU crash dump creation.
	// This needs to be done before the D3D device is created.
	m_gpuCrashTracker->Initialize();
#endif

	Ref<IDXGIFactory4> factory;
	if (FAILED(CreateDXGIFactory2(dxgiFactoryFlags, IID_PPV_ARGS(factory.GetAddressOf()))))
	{
		LOGGER.Err("Failed to create DXGI factory");
	}

	Ref<IDXGIAdapter1> hardwareAdapter;
	if (m_useWarpDevice)
	{
		if (FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(hardwareAdapter.GetAddressOf()))))
		{
			LOGGER.Err("Failed to get warp adapter");
		}

		if (FAILED(D3D12CreateDevice(hardwareAdapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(m_Device.GetAddressOf()))))
		{
			LOGGER.Err("Failed to create warp adapter");
		}
	}
	GetHardwareAdapter(factory.Get(), hardwareAdapter.GetAddressOf());

	if (FAILED(D3D12CreateDevice(hardwareAdapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(m_Device.GetAddressOf()))))
	{
		LOGGER.Err("Failed to create device");
	}

#if (USE_NSIGHT_AFTERMATH)
	const uint32_t aftermathFlags =
		GFSDK_Aftermath_FeatureFlags_EnableMarkers |          // Enable event marker tracking.
		GFSDK_Aftermath_FeatureFlags_EnableResourceTracking | // Enable tracking of resources.
		GFSDK_Aftermath_FeatureFlags_CallStackCapturing | // Capture call stacks for all draw calls, compute dispatches,
		// and resource copies.
		GFSDK_Aftermath_FeatureFlags_GenerateShaderDebugInfo; // Generate debug information for shaders.

	AFTERMATH_CHECK_ERROR(GFSDK_Aftermath_DX12_Initialize(GFSDK_Aftermath_Version_API, aftermathFlags, m_Device.Get()));
#endif

	{
		CD3DX12FeatureSupport featureSupport;
		featureSupport.Init(m_Device.Get());
		m_FeatureData = featureSupport.HighestRootSignatureVersion();
		m_DeviceSupport.targetFeatureLevel = featureSupport.MaxSupportedFeatureLevel();
		m_DeviceSupport.targetShaderModel = featureSupport.HighestShaderModel();

		if (FAILED(D3D12CreateDevice(hardwareAdapter.Get(), m_DeviceSupport.targetFeatureLevel,
			IID_PPV_ARGS(m_Device.ReleaseAndGetAddressOf()))))
		{
			LOGGER.Err("Failed to create device");
			return false;
		}
	}

	D3D12_FEATURE_DATA_D3D12_OPTIONS featureSupport{};
	Helpers::ThrowIfFailed(
		m_Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &featureSupport, sizeof(featureSupport)));

	m_GraphicsMemory = std::make_shared<GraphicsMemory>(m_Device.Get());

	m_HeapSizes[static_cast<int>(eHeapTypes::HEAP_TYPE_CBV_SRV_UAV)] = 4096;
	m_ResourceDescriptors[static_cast<int>(eHeapTypes::HEAP_TYPE_CBV_SRV_UAV)] = std::make_unique<DescriptorPile>(
		m_Device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 4096);

	m_HeapSizes[static_cast<int>(eHeapTypes::HEAP_TYPE_SAMPLER)] = 2048;
	m_ResourceDescriptors[static_cast<int>(eHeapTypes::HEAP_TYPE_SAMPLER)] = std::make_unique<DescriptorPile>(
		m_Device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 2048);

	m_HeapSizes[static_cast<int>(eHeapTypes::HEAP_TYPE_RTV)] = 2048;
	m_ResourceDescriptors[static_cast<int>(eHeapTypes::HEAP_TYPE_RTV)] = std::make_unique<DescriptorPile>(
		m_Device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 2048);

	m_HeapSizes[static_cast<int>(eHeapTypes::HEAP_TYPE_DSV)] = 2048;
	m_ResourceDescriptors[static_cast<int>(eHeapTypes::HEAP_TYPE_DSV)] = std::make_unique<DescriptorPile>(
		m_Device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 2048);

	m_DirectCommandQueue->Create(m_Device, D3D12_COMMAND_LIST_TYPE_DIRECT);
	m_CopyCommandQueue->Create(m_Device, D3D12_COMMAND_LIST_TYPE_COPY);
	m_ComputeCommandQueue->Create(m_Device, D3D12_COMMAND_LIST_TYPE_COMPUTE);

	// Describe and create the swap chain.
	m_Swapchain->Create(aWindowHandle, m_DirectCommandQueue->GetCommandQueue(), backbufferResolution.x, backbufferResolution.x, m_FrameCount);
	m_FrameIndex = m_Swapchain->m_SwapChain->GetCurrentBackBufferIndex();

	ResizeBackbuffer(backbufferResolution);

	if (m_UseRenderThread)
	{
		m_RenderThread = std::jthread([this](std::stop_token st) { RenderThreadFunction(st); });
	}
	return true;
}

//Nullptr if not debug or not found
Ref<ID3D12InfoQueue> GPU::QueryInfoQueue()
{
	Ref<ID3D12InfoQueue> ptt;
	m_Device->QueryInterface(IID_PPV_ARGS(ptt.GetAddressOf()));
	return ptt;
}

bool GPU::UnInitialize()
{
	if (m_RenderThread.joinable())
	{
		m_RenderThread.request_stop();
		m_RenderThread.join();
	}

	WaitForIdle();

	m_DirectCommandQueue->Destroy();
	m_CopyCommandQueue->Destroy();
	m_ComputeCommandQueue->Destroy();
	m_GraphicsMemory.reset();

	return true;
}

void GPU::WaitForIdle() const
{
	if (!m_Device)
	{
		return;
	}

	const auto directFence = m_DirectCommandQueue->Signal();
	const auto copyFence = m_CopyCommandQueue->Signal();
	const auto computeFence = m_ComputeCommandQueue->Signal();

	m_DirectCommandQueue->WaitForFenceValue(directFence);
	m_CopyCommandQueue->WaitForFenceValue(copyFence);
	m_ComputeCommandQueue->WaitForFenceValue(computeFence);
}

void GPU::ResizeBackbuffer(Vector2ui resolution)
{
	if (!m_Device)
	{
		return;
	}

	const bool wasRenderThreadRunning = m_RenderThread.joinable();
	if (wasRenderThreadRunning)
	{
		m_RenderThread.request_stop();
		m_RenderThread.join();
	}

	WaitForIdle();
	m_FrameIndex = m_Swapchain->m_SwapChain->GetCurrentBackBufferIndex();

	for (int i = 0; i < m_FrameCount; ++i)
	{
		if (auto res = m_renderTargets[i].Resource())
		{
			ResourceStateTracker::RemoveGlobalResourceState(res.Get());
		}
		m_renderTargets[i].Reset();
	}

	m_Viewport = {
		0.0f,0.0f,static_cast<float>(m_Width),static_cast<float>(m_Height),D3D12_MIN_DEPTH,
		D3D12_MAX_DEPTH
	};
	m_ScissorRect = { 0,0,static_cast<LONG>(m_Width),static_cast<LONG>(m_Height) };

	m_Swapchain->Resize(resolution);
	m_FrameIndex = m_Swapchain->m_SwapChain->GetCurrentBackBufferIndex();
	UpdateRenderTargetViews(m_Device, m_Swapchain->m_SwapChain);

	m_FramesSubmitted = m_FrameIndex;
	m_FramesPresented = m_FrameIndex;
	for (auto& fence : m_FenceValues)
	{
		fence.store(0);
	}

	if (wasRenderThreadRunning)
	{
		m_RenderThread = std::jthread([this](std::stop_token st) { RenderThreadFunction(st); });
	}
}

void GPU::StartNewFrame()
{
	if (!m_UseRenderThread)
	{
		m_FrameIndex = m_Swapchain->m_SwapChain->GetCurrentBackBufferIndex();
		const uint64_t fenceValue = m_FenceValues[m_FrameIndex].load();
		if (fenceValue != 0)
		{
			m_DirectCommandQueue->WaitForFenceValue(fenceValue);
		}
		return;
	}

	const uint32_t submitted = m_FramesSubmitted.load();
	while (m_FramesPresented.load() + m_FrameCount <= submitted)
	{
		std::this_thread::yield();
	}

	m_FrameIndex = submitted % m_FrameCount;

	const uint64_t fenceValue = m_FenceValues[m_FrameIndex].load();
	if (fenceValue != 0)
	{
		m_DirectCommandQueue->WaitForFenceValue(fenceValue);
	}
}
void GPU::Present(unsigned aSyncInterval)
{
	OPTICK_EVENT("Present");

#if (USE_NSIGHT_AFTERMATH)
	auto hr = (m_Swapchain->m_SwapChain->Present(aSyncInterval, 0));
	if (FAILED(hr))
	{
		// DXGI_ERROR error notification is asynchronous to the NVIDIA display
		// driver's GPU crash handling. Give the Nsight Aftermath GPU crash dump
		// thread some time to do its work before terminating the process.
		auto tdrTerminationTimeout = std::chrono::seconds(3);
		auto tStart = std::chrono::steady_clock::now();
		auto tElapsed = std::chrono::milliseconds::zero();

		GFSDK_Aftermath_CrashDump_Status status = GFSDK_Aftermath_CrashDump_Status_Unknown;
		AFTERMATH_CHECK_ERROR(GFSDK_Aftermath_GetCrashDumpStatus(&status));

		while (status != GFSDK_Aftermath_CrashDump_Status_CollectingDataFailed &&
			   status != GFSDK_Aftermath_CrashDump_Status_Finished && tElapsed < tdrTerminationTimeout)
		{
			// Sleep 50ms and poll the status again until timeout or Aftermath finished processing the crash dump.
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
			AFTERMATH_CHECK_ERROR(GFSDK_Aftermath_GetCrashDumpStatus(&status));

			auto tEnd = std::chrono::steady_clock::now();
			tElapsed = std::chrono::duration_cast<std::chrono::milliseconds>(tEnd - tStart);
		}

		if (status != GFSDK_Aftermath_CrashDump_Status_Finished)
		{
			std::stringstream err_msg;
			err_msg << "Unexpected crash dump status: " << status;
			MessageBoxA(NULL, err_msg.str().c_str(), "Aftermath Error", MB_OK);
		}

		// Terminate on failure
		GPU::UnInitialize();
		exit(-1);
		return;
	}
#else

	OPTICK_GPU_FLIP(m_Swapchain->m_SwapChain.Get());
	OPTICK_CATEGORY("Present", Optick::Category::Wait);
	Helpers::ThrowIfFailed(m_Swapchain->m_SwapChain->Present(aSyncInterval, 0));
#endif
}

void GPU::SubmitFrame(std::vector<std::shared_ptr<CommandList>> commandLists)
{
	if (!m_UseRenderThread)
	{
		const uint64_t fenceValue = m_DirectCommandQueue->ExecuteCommandList(commandLists);
		m_FenceValues[m_FrameIndex].store(fenceValue);
		Present();
		return;
	}

	const uint32_t frameIndex = m_FramesSubmitted.load() % m_FrameCount;
	m_PendingFrames.Push({std::move(commandLists), frameIndex});
	m_FramesSubmitted++;
}

void GPU::RenderThreadFunction(std::stop_token stopToken)
{
	OPTICK_THREAD("RenderThread");

	while (!stopToken.stop_requested())
	{
		FrameSubmission frame;
		if (m_PendingFrames.TryPop(frame))
		{
			if (frame.commandLists.empty())
			{
				m_FramesPresented++;
				continue;
			}

			OPTICK_EVENT("RenderThreadFrame");

			const uint64_t fenceValue = m_DirectCommandQueue->ExecuteCommandList(frame.commandLists);
			m_FenceValues[frame.frameIndex].store(fenceValue);

			Present();

			m_FramesPresented++;
		}
		else
		{
			std::this_thread::yield();
		}
	}
}

void GPU::UpdateBufferResource(const CommandList& commandList, ID3D12Resource** pDestinationResource,
							   ID3D12Resource** pIntermediateResource, size_t    numElements, size_t elementSize,
							   const void* bufferData, D3D12_RESOURCE_FLAGS flags) const
{
	const size_t bufferSize = numElements * elementSize;
	auto         heapProperties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
	auto         resourceDesc = CD3DX12_RESOURCE_DESC::Buffer(bufferSize, flags);

	Helpers::ThrowIfFailed(m_Device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc,
		D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
		IID_PPV_ARGS(pDestinationResource)));

	// Create an committed resource for the upload.
	if (bufferData)
	{
		heapProperties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_UPLOAD);
		resourceDesc = CD3DX12_RESOURCE_DESC::Buffer(bufferSize);

		Helpers::ThrowIfFailed(m_Device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE, &resourceDesc,
			D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
			IID_PPV_ARGS(pIntermediateResource)));

		D3D12_SUBRESOURCE_DATA subResourceData = {};
		subResourceData.pData = bufferData;
		subResourceData.RowPitch = bufferSize;
		subResourceData.SlicePitch = subResourceData.RowPitch;

		UpdateSubresources(commandList.GetGraphicsCommandList().Get(), *pDestinationResource, *pIntermediateResource, 0,
						   0, 1, &subResourceData);
	}
}

HeapHandle GPU::GetHeapHandle(eHeapTypes type)
{
	const auto heapOffset = static_cast<int>(m_ResourceDescriptors[static_cast<int>(type)]->Allocate());
	const auto descriptorHandleCPU = m_ResourceDescriptors[static_cast<int>(type)]->GetCpuHandle(heapOffset);
	auto       descriptorHandleGPU = D3D12_GPU_DESCRIPTOR_HANDLE();

	if (m_ResourceDescriptors[static_cast<int>(type)]->Flags() & D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE)
	{
		descriptorHandleGPU = m_ResourceDescriptors[static_cast<int>(type)]->GetGpuHandle(heapOffset);
	}

	return HeapHandle(descriptorHandleCPU, descriptorHandleGPU, heapOffset);
}

HeapHandle GPU::GetHeapHandle(DirectX::DescriptorPile& pile)
{
	const int  heapOffset = static_cast<int>(pile.Allocate());
	const auto descriptorHandleCPU = pile.GetCpuHandle(heapOffset);
	const auto descriptorHandleGPU = pile.GetGpuHandle(heapOffset);
	return HeapHandle(descriptorHandleCPU, descriptorHandleGPU, heapOffset);
}

bool GPU::LoadTexture(Texture* outTexture, const std::filesystem::path& aFileName, bool generateMips)
{
	if (!is_regular_file(aFileName) ||
		aFileName.extension() != ".dds" && aFileName.extension() != ".png" && aFileName.extension() != ".jpg")
	{
		const std::string error = "Failed to load texture: " + aFileName.string() + " does not exist!";
		LOGGER.Err(error);
		return false;
	}
	std::scoped_lock lock(lockForTextureLoad);

	outTexture->myName = aFileName.filename().string();
	ResourceUploadBatch resourceUpload(m_Device.Get());
	resourceUpload.Begin();
	bool isCubeMap = false;

	if (aFileName.extension() == ".dds")
	{
		Helpers::ThrowIfFailed(CreateDDSTextureFromFile(m_Device.Get(), resourceUpload, aFileName.wstring().c_str(),
			outTexture->m_Resource.ReleaseAndGetAddressOf(), generateMips,
			0, nullptr, &isCubeMap));
	}
	else if (aFileName.extension() == ".png" || aFileName.extension() == ".jpg")
	{
		Helpers::ThrowIfFailed(CreateWICTextureFromFile(m_Device.Get(), resourceUpload, aFileName.wstring().c_str(),
			outTexture->m_Resource.ReleaseAndGetAddressOf(), generateMips));
	}

	if (generateMips && resourceUpload.IsSupportedForGenerateMips(outTexture->m_Resource->GetDesc().Format))
	{
		outTexture->SetView(ViewType::SRV);
		// resourceUpload.Transition(outTexture->m_Resource.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		resourceUpload.GenerateMips(outTexture->m_Resource.Get());
	}
	else
	{
		const std::string msg = "Failed to load mips of shader that wanted a mipmap " + aFileName.filename().string();
		LOGGER.Warn(msg);
	}

	outTexture->isCubeMap = isCubeMap;
	const auto uploadResourcesFinished = resourceUpload.End(m_DirectCommandQueue->GetCommandQueue().Get());
	uploadResourcesFinished.wait();

	const auto width = outTexture->m_Resource->GetDesc().Width;
	const auto height = outTexture->m_Resource->GetDesc().Height;
	outTexture->m_Rect = D3D12_RECT(0, 0, static_cast<uint32_t>(width), height);
	outTexture->m_Viewport = D3D12_VIEWPORT(0, 0, static_cast<FLOAT>(width), static_cast<FLOAT>(height), 0, 1);
	outTexture->m_Resource->SetName(aFileName.wstring().c_str());

	outTexture->CheckFeatureSupport();
	outTexture->SetView(ViewType::SRV);

	return true;
}

bool GPU::LoadTextureFromMemory(Texture* outTexture, const std::filesystem::path& aName, const BYTE* someImageData,
								size_t anImageDataSize, bool generateMips,
								const D3D12_SHADER_RESOURCE_VIEW_DESC* aSRVDesc)
{
	outTexture;
	aName;
	someImageData;
	anImageDataSize;
	aSRVDesc;
	std::scoped_lock lock(lockForTextureLoad);
	outTexture->myName = aName.string();
	// outTexture->m_DescriptorHandle = std::make_unique<DescriptorHeap>(m_Device.Get(),
	//	eDescriptors::Textures);

	ResourceUploadBatch resourceUpload(m_Device.Get());
	resourceUpload.Begin();

	Helpers::ThrowIfFailed(CreateDDSTextureFromMemory(m_Device.Get(), resourceUpload, someImageData, anImageDataSize,
		outTexture->m_Resource.ReleaseAndGetAddressOf(), generateMips));

	if (generateMips && resourceUpload.IsSupportedForGenerateMips(outTexture->m_Resource->GetDesc().Format))
	{
		outTexture->SetView(ViewType::SRV);
		/*  resourceUpload.Transition(outTexture->m_Resource.Get(), D3D12_RESOURCE_STATE_COMMON,
									D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);*/
		resourceUpload.GenerateMips(outTexture->m_Resource.Get());
	}
	const auto uploadResourcesFinished = resourceUpload.End(m_DirectCommandQueue->GetCommandQueue().Get());
	uploadResourcesFinished.wait();

	const auto width = outTexture->m_Resource->GetDesc().Width;
	const auto height = outTexture->m_Resource->GetDesc().Height;
	outTexture->m_Rect = D3D12_RECT(0, 0, static_cast<uint32_t>(width), height);
	outTexture->m_Viewport = D3D12_VIEWPORT(0, 0, static_cast<FLOAT>(width), static_cast<FLOAT>(height), 0, 1);
	outTexture->m_Resource->SetName(aName.wstring().c_str());

	outTexture->CheckFeatureSupport();
	outTexture->SetView(ViewType::SRV);
	return true;
}

D3D12_CPU_DESCRIPTOR_HANDLE GPU::GetCurrentRenderTargetView()
{
	return m_renderTargets[m_FrameIndex].GetHandle(ViewType::RTV).cpuPtr;
}

Texture& GPU::GetCurrentBackBuffer()
{
	return m_renderTargets[m_FrameIndex];
}

Ref<ID3D12DescriptorHeap> GPU::CreateDescriptorHeap(const Ref<DeviceType>& device, D3D12_DESCRIPTOR_HEAP_TYPE type,
													   uint32_t numDescriptors, D3D12_DESCRIPTOR_HEAP_FLAGS flags)
{
	OPTICK_EVENT();
	Ref<ID3D12DescriptorHeap> descriptorHeap;

	D3D12_DESCRIPTOR_HEAP_DESC desc = {};
	desc.NumDescriptors = numDescriptors;
	desc.Type = type;
	desc.Flags = flags;

	Helpers::ThrowIfFailed(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(descriptorHeap.GetAddressOf())));

	return descriptorHeap;
}

std::shared_ptr<GPUCommandQueue> GPU::GetCommandQueue(D3D12_COMMAND_LIST_TYPE type) const
{
	OPTICK_EVENT();
	std::shared_ptr<GPUCommandQueue> commandQueue;

	switch (type)
	{
	case D3D12_COMMAND_LIST_TYPE_DIRECT:
		commandQueue = m_DirectCommandQueue;
		break;
	case D3D12_COMMAND_LIST_TYPE_COMPUTE:
		commandQueue = m_ComputeCommandQueue;
		break;
	case D3D12_COMMAND_LIST_TYPE_COPY:
		commandQueue = m_CopyCommandQueue;
		break;
	default:
		assert(false && "Invalid command queue type.");
	}

	return commandQueue;
}

Ref<ID3D12Fence> GPU::CreateFence() const
{
	OPTICK_EVENT();
	Ref<ID3D12Fence> fence;

	Helpers::ThrowIfFailed(m_Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf())));

	return fence;
}

HANDLE GPU::CreateEventHandle()
{
	OPTICK_EVENT();
	HANDLE fenceEvent;

	fenceEvent = ::CreateEvent(nullptr, FALSE, FALSE, nullptr);
	assert(fenceEvent && "Failed to create fence event.");

	return fenceEvent;
}

void GPU::UpdateRenderTargetViews(const Ref<DeviceType>& device, const Ref<IDXGISwapChain4>& swapChain)
{
	OPTICK_EVENT();
	device;
	for (int i = 0; i < m_FrameCount; ++i)
	{
		if (auto res = m_renderTargets[i].Resource())
		{
			ResourceStateTracker::RemoveGlobalResourceState(res.Get());
		}

		m_renderTargets[i].Reset();

		Ref<ID3D12Resource> backBuffer;
		Helpers::ThrowIfFailed(swapChain->GetBuffer(i, IID_PPV_ARGS(backBuffer.GetAddressOf())));

		ResourceStateTracker::AddGlobalResourceState(backBuffer.Get(), D3D12_RESOURCE_STATE_COMMON);
		m_renderTargets[i].SetResource(backBuffer);
		m_renderTargets[i].SetView(ViewType::RTV);
		m_renderTargets[i].myName = "backbuffer: " + std::to_string(i);
	}
}

//*********************************************************
//
// Copyright (c) Microsoft. All rights reserved.
// This code is licensed under the MIT License (MIT).
// THIS CODE IS PROVIDED *AS IS* WITHOUT WARRANTY OF
// ANY KIND, EITHER EXPRESS OR IMPLIED, INCLUDING ANY
// IMPLIED WARRANTIES OF FITNESS FOR A PARTICULAR
// PURPOSE, MERCHANTABILITY, OR NON-INFRINGEMENT.
//
//*********************************************************
void GPU::GetHardwareAdapter(IDXGIFactory4* pFactory, IDXGIAdapter1** ppAdapter, bool requestHighPerformanceAdapter)
{
	OPTICK_EVENT();
	requestHighPerformanceAdapter;

	*ppAdapter = nullptr;
	for (UINT adapterIndex = 0;; ++adapterIndex)
	{
		IDXGIAdapter1* pAdapter = nullptr;
		if (DXGI_ERROR_NOT_FOUND == pFactory->EnumAdapters1(adapterIndex, &pAdapter))
		{
			break;
		}

		if (SUCCEEDED(D3D12CreateDevice(pAdapter, D3D_FEATURE_LEVEL_11_0, _uuidof(ID3D12Device), nullptr)))
		{
			*ppAdapter = pAdapter;
			return;
		}
		pAdapter->Release();
	}
}

void GPUSwapchain::Create(HWND hwnd, Ref<ID3D12CommandQueue>, UINT Width, UINT Height, UINT bufferCount)
{
	OPTICK_EVENT();
	Ref<IDXGIFactory4> dxgiFactory4;
	UINT                  createFactoryFlags = 0;
#if defined(_DEBUG)
	createFactoryFlags = DXGI_CREATE_FACTORY_DEBUG;
#endif

	Helpers::ThrowIfFailed(CreateDXGIFactory2(createFactoryFlags, IID_PPV_ARGS(dxgiFactory4.GetAddressOf())));

	m_Desc.Width = Width;
	m_Desc.Height = Height;
	m_Desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	m_Desc.Stereo = FALSE;
	m_Desc.SampleDesc = { 1,0 };
	m_Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	m_Desc.BufferCount = bufferCount;
	m_Desc.Scaling = DXGI_SCALING_STRETCH;
	m_Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	m_Desc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH | DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
	m_Desc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;

	Ref<IDXGISwapChain1> swapChain;
	if (FAILED(dxgiFactory4->CreateSwapChainForHwnd(
		GetGPU().GetCommandQueue(D3D12_COMMAND_LIST_TYPE_DIRECT)->GetCommandQueue().Get(),
		// Swap chain needs the queue so that it can force a flush on it.
		hwnd, &m_Desc, nullptr, nullptr, swapChain.GetAddressOf())))
	{
		LOGGER.Err("Failed to create swapchain from hwnd");
	}
	m_SwapChain.Reset();
	Helpers::ThrowIfFailed(swapChain.As(&m_SwapChain));

	Helpers::ThrowIfFailed(m_SwapChain->SetMaximumFrameLatency(2));

	auto clearcolor = Vector4f(0, 0, 1, 1);
	if (!ColorManagerInstance.GetColor("ClearColor", clearcolor))
	{
		ColorManagerInstance.CreateColor("ClearColor", clearcolor);
	}

	m_SwapChain->SetBackgroundColor((DXGI_RGBA*)&clearcolor.x);
	Helpers::ThrowIfFailed(dxgiFactory4->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER));
	Helpers::ThrowIfFailed(m_SwapChain->SetFullscreenState(FALSE, nullptr));
}

void GPUSwapchain::Present() const
{
	Helpers::ThrowIfFailed(GetGPU().m_Swapchain->m_SwapChain->Present(m_Desc.SwapEffect, m_Desc.Flags));
}

void GPUSwapchain::Resize(Vector2ui resolution) const
{
	DXGI_SWAP_CHAIN_DESC desc = {};
	m_SwapChain->GetDesc(&desc);
	Helpers::ThrowIfFailed(
		m_SwapChain->ResizeBuffers(GPU::m_FrameCount, resolution.x, resolution.y, desc.BufferDesc.Format, desc.Flags));
}

#if (USE_NSIGHT_AFTERMATH)
// A helper for setting Aftermath event markers.
// For maximum CPU performance, use GFSDK_Aftermath_SetEventMarker() with dataSize=0.
// This instructs Aftermath not to allocate and copy off memory internally, relying on
// the application to manage marker pointers itself.
void GPU::setAftermathEventMarker(const std::string& markerData, bool appManagedMarker)
{
	if (appManagedMarker)
	{
		// App is responsible for handling marker memory, and for resolving the memory at crash dump generation
		// time. The actual "const void* markerData" passed to Aftermath in this case can be any uniquely
		// identifying value that the app can resolve to the marker data later. For this sample, we will use this
		// approach to generating a unique marker value: We keep a ringbuffer with a marker history of the last
		// c_markerFrameHistory frames (currently 4).
		UINT markerMapIndex = m_frameCounter % GpuCrashTracker::c_markerFrameHistory;
		auto& currentFrameMarkerMap = m_markerMap[markerMapIndex];
		// Take the index into the ringbuffer, multiply by 10000, and add the total number of markers logged so far
		// in the current frame, +1 to avoid a value of zero.
		size_t markerID = markerMapIndex * 10000 + currentFrameMarkerMap.size() + 1;
		// This value is the unique identifier we will pass to Aftermath and internally associate with the marker
		// data in the map.
		currentFrameMarkerMap[markerID] = markerData;
		AFTERMATH_CHECK_ERROR(GFSDK_Aftermath_SetEventMarker(m_hAftermathCommandListContext, (void*)markerID, 0));
		// For example, if we are on frame 625, markerMapIndex = 625 % 4 = 1...
		// The first marker for the frame will have markerID = 1 * 10000 + 0 + 1 = 10001.
		// The 15th marker for the frame will have markerID = 1 * 10000 + 14 + 1 = 10015.
		// On the next frame, 626, markerMapIndex = 626 % 4 = 2.
		// The first marker for this frame will have markerID = 2 * 10000 + 0 + 1 = 20001.
		// The 15th marker for the frame will have markerID = 2 * 10000 + 14 + 1 = 20015.
		// So with this scheme, we can safely have up to 10000 markers per frame, and can guarantee a unique
		// markerID for each one. There are many ways to generate and track markers and unique marker identifiers!
	}
	else
	{
		AFTERMATH_CHECK_ERROR(GFSDK_Aftermath_SetEventMarker(m_hAftermathCommandListContext, (void*)markerData.c_str(),
			(unsigned int)markerData.size() + 1));
	}
};

// A helper that prepends the frame number to a string
std::string GPU::createMarkerStringForFrame(const char* markerString)
{
	std::stringstream ss;
	ss << "Frame " << m_frameCounter << ": " << markerString;
	return ss.str();
};
#endif
