#include "../FrameStatistics.h"

#include <Tools/ImGui/imgui.h>
#include <Tools/Utilities/Game/Timer.h>
#include <Tools/Utilities/Math.hpp>
#include <Windows.h>

#include "Psapi.h" // this fucked up header is not compatible in order apparently
#pragma comment(lib, "pdh.lib")
static ULARGE_INTEGER lastCPU, lastSysCPU, lastUserCPU;
static int numProcessors;
static HANDLE self;

double App_CPU_Usage();

void FrameStatistics::Initialize()
{
#ifdef _WIN32
	SYSTEM_INFO sysInfo;
	FILETIME ftime;
	FILETIME fsys;
	FILETIME fuser;

	GetSystemInfo(&sysInfo);
	numProcessors = sysInfo.dwNumberOfProcessors;

	GetSystemTimeAsFileTime(&ftime);
	memcpy(&lastCPU, &ftime, sizeof(FILETIME));

	self = GetCurrentProcess();
	GetProcessTimes(self, &ftime, &ftime, &fsys, &fuser);
	memcpy(&lastSysCPU, &fsys, sizeof(FILETIME));
	memcpy(&lastUserCPU, &fuser, sizeof(FILETIME));

	if (PdhOpenQuery(nullptr, NULL, &m_pdhQuery) == ERROR_SUCCESS)
	{
		std::wstring counterPath = L"\\Process(" + std::to_wstring(GetCurrentProcessId()) + L")\\Private Bytes";
		if (PdhAddCounter(m_pdhQuery, counterPath.c_str(), NULL, &m_pdhCounter) != ERROR_SUCCESS)
		{
			PdhCloseQuery(m_pdhQuery);
			m_pdhQuery = nullptr;
		}
	}
#endif
}

FrameStatistics::~FrameStatistics()
{
	if (m_pdhCounter)
	{
		PdhRemoveCounter(m_pdhCounter);
	}
	if (m_pdhQuery)
	{
		PdhCloseQuery(m_pdhQuery);
	}
}

void FrameStatistics::RenderImGUi()
{
	if (myDataIndex > MAX_DATA_COUNT - 1)
	{
		myDataIndex = 0;
	}

#ifdef _WIN32
	if (skipFrame < SKIPRATE)
	{
		skipFrame++;
	}
	else
	{
		// Update the data every SKIPRATE frames

		const float frameDeltaTime = TimerInstance.getFrameDeltaTime();
		const float framerate = frameDeltaTime > 0.0f ? 1.0f / frameDeltaTime : 0.0f;

		if (mySampleCount >= MAX_DATA_COUNT)
		{
			myCachedFpsSum -= myAverageFPS[myDataIndex];
			myCachedVirtualMemSum -= myAverageVirtualMemoryByApp[myDataIndex];
			myCachedPhysMemSum -= myAverageMemoryByApp[myDataIndex];
			myCachedCpuSum -= myAverageCPUByApp[myDataIndex];
		}

		myAverageFPS[myDataIndex] = framerate;
		if (mySampleCount < MAX_DATA_COUNT)
		{
			mySampleCount++;
		}

		APP_VirtualPhysicalMemory();

		myAverageCPUByApp[myDataIndex] = static_cast<float>(App_CPU_Usage());

		myCachedFpsSum += myAverageFPS[myDataIndex];
		myCachedVirtualMemSum += myAverageVirtualMemoryByApp[myDataIndex];
		myCachedPhysMemSum += myAverageMemoryByApp[myDataIndex];
		myCachedCpuSum += myAverageCPUByApp[myDataIndex];

		skipFrame = 0;
		myDataIndex++;
	}

	const float divisor = static_cast<float>(mySampleCount > 0 ? mySampleCount : 1);
	ImGui::Text("FPS: (%.1f)\n", myCachedFpsSum / divisor);
	ImGui::PlotLines("FPS", &myAverageFPS[0], MAX_DATA_COUNT, myDataIndex);

	ImGui::Text("Total Virtual used by app: (%f)\n", myCachedVirtualMemSum / divisor);
	ImGui::PlotLines("Virtual memory", &myAverageVirtualMemoryByApp[0], MAX_DATA_COUNT, myDataIndex);

	ImGui::Text("Total physcial memory used by app: (%f)\n", myCachedPhysMemSum / divisor);
	ImGui::PlotLines("Physical memory", &myAverageMemoryByApp[0], MAX_DATA_COUNT, myDataIndex);

	ImGui::Text("Total CPU usage by app: (%f)\n", myCachedCpuSum / divisor);
	ImGui::PlotLines("CPU usage", &myAverageCPUByApp[0], MAX_DATA_COUNT, myDataIndex);

	// sum = std::accumulate(m_committedMemory, m_committedMemory + MAX_DATA_COUNT, sum) / MAX_DATA_COUNT;
	// ImGui::Text("GPU:	Total committed memory: (%f)\n", sum);
	// ImGui::PlotLines("GPU:	Committed memory", &m_committedMemory[0], MAX_DATA_COUNT, myDataIndex);
	//
	// sum = std::accumulate(m_totalMemory, m_totalMemory + MAX_DATA_COUNT, sum) / MAX_DATA_COUNT;
	// ImGui::Text("GPU:	Total memory: (%f)\n", sum);
	// ImGui::PlotLines("GPU:	Total memory", &m_totalMemory[0], MAX_DATA_COUNT, myDataIndex);
	//
	// sum = std::accumulate(m_totalPages, m_totalPages + MAX_DATA_COUNT, sum) / MAX_DATA_COUNT;
	// ImGui::Text("GPU:	Total pages: (%f)\n", sum);
	// ImGui::PlotLines("GPU:	Total pages", &m_totalPages[0], MAX_DATA_COUNT, myDataIndex);
	//
	// sum = std::accumulate(m_peakCommitedMemory, m_peakCommitedMemory + MAX_DATA_COUNT, sum) / MAX_DATA_COUNT;
	// ImGui::Text("GPU:	Peak committed memory: (%f)\n", sum);
	// ImGui::PlotLines("GPU:	Peak committed memory", &m_peakCommitedMemory[0], MAX_DATA_COUNT, myDataIndex);
	//
	// sum = std::accumulate(m_peakTotalMemory, m_peakTotalMemory + MAX_DATA_COUNT, sum) / MAX_DATA_COUNT;
	// ImGui::Text("GPU:	Peak total memory: (%f)\n", sum);
	// ImGui::PlotLines("GPU:	Peak total memory", &m_peakTotalMemory[0], MAX_DATA_COUNT, myDataIndex);
	//
	// sum = std::accumulate(m_peakTotalPages, m_peakTotalPages + MAX_DATA_COUNT, sum) / MAX_DATA_COUNT;
	// ImGui::Text("GPU:	Peak total pages: (%f)\n", sum);
	// ImGui::PlotLines("GPU:	Peak total pages", &m_peakTotalPages[0], MAX_DATA_COUNT, myDataIndex);

#endif //  _WIN32
}

void FrameStatistics::APP_VirtualPhysicalMemory()
{
	PROCESS_MEMORY_COUNTERS pmc;
	if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
	{
		const SIZE_T physMemUsedByMe = pmc.WorkingSetSize;
		myAverageMemoryByApp[myDataIndex] = static_cast<float>(physMemUsedByMe) / Math::Mega;
	}

	myAverageVirtualMemoryByApp[myDataIndex] = 0;

	if (!m_pdhQuery || !m_pdhCounter)
	{
		return;
	}

	if (PdhCollectQueryData(m_pdhQuery) != ERROR_SUCCESS)
	{
		return;
	}

	PDH_FMT_COUNTERVALUE counterValue;
	if (PdhGetFormattedCounterValue(m_pdhCounter, PDH_FMT_LONG, nullptr, &counterValue) != ERROR_SUCCESS)
	{
		return;
	}

	myAverageVirtualMemoryByApp[myDataIndex] = counterValue.longValue / Math::Mega;
}

double App_CPU_Usage()
{
	FILETIME ftime, fsys, fuser;
	ULARGE_INTEGER now, sys, user;
	double percent;

	GetSystemTimeAsFileTime(&ftime);
	memcpy(&now, &ftime, sizeof(FILETIME));

	GetProcessTimes(self, &ftime, &ftime, &fsys, &fuser);
	memcpy(&sys, &fsys, sizeof(FILETIME));
	memcpy(&user, &fuser, sizeof(FILETIME));
	percent = (static_cast<double>(sys.QuadPart) - static_cast<double>(lastSysCPU.QuadPart)) +
			  (user.QuadPart - lastUserCPU.QuadPart);
	percent /= (now.QuadPart - lastCPU.QuadPart);
	percent /= numProcessors;
	lastCPU = now;
	lastUserCPU = user;
	lastSysCPU = sys;

	return percent * 100;
}
