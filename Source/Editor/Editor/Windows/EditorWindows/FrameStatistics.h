#pragma once
#include "EditorWindow.h"

#include <Windows.h>
#include <pdh.h>

class FrameStatistics : public EditorWindow
{
public:
	FrameStatistics() : EditorWindow("FrameStatistics")
	{
	}
	void Initialize() override;
	void RenderImGUi() override;
	~FrameStatistics() override;

private:
	void APP_VirtualPhysicalMemory();
#define MAX_DATA_COUNT 100
#define SKIPRATE 15
	int skipFrame = 0;
	int myDataIndex = 0;
	int mySampleCount = 0;
	float myAverageFPS[MAX_DATA_COUNT] = {0.0f};
	float myAverageVirtualMemoryByApp[MAX_DATA_COUNT] = {0.0f};
	float myAverageMemoryByApp[MAX_DATA_COUNT] = {0.0f};
	float myAverageCPU[MAX_DATA_COUNT] = {0.0f};
	float myAverageCPUByApp[MAX_DATA_COUNT] = {0.0f};

	float myCachedFpsSum = 0.0f;
	float myCachedVirtualMemSum = 0.0f;
	float myCachedPhysMemSum = 0.0f;
	float myCachedCpuSum = 0.0f;

	PDH_HQUERY m_pdhQuery = nullptr;
	PDH_HCOUNTER m_pdhCounter = nullptr;

	float m_committedMemory[MAX_DATA_COUNT]; // Bytes of memory currently
	// committed/in-flight
	float m_totalMemory[MAX_DATA_COUNT]; // Total bytes of memory used by the
	// allocators
	float m_totalPages[MAX_DATA_COUNT];			// Total page count
	float m_peakCommitedMemory[MAX_DATA_COUNT]; // Peak commited memory value
	// since last reset
	float m_peakTotalMemory[MAX_DATA_COUNT]; // Peak total bytes
	float m_peakTotalPages[MAX_DATA_COUNT];	 // Peak total page count
};
