#pragma once
#include "Tools/Utilities/LinearAlgebra/Matrix4x4.h"
#include "Tools/Utilities/LinearAlgebra/Vectors.hpp"
#include "Tools/Utilities/Math.hpp"
#include "Tools/Utilities/Color.h"
#include <vector>
#include <thread>
#include <chrono>

// Credited for work: Daniel Borghammar & Simon Nilsson
struct DebugVertex
{
	DebugVertex();
	DebugVertex(Vector3f aPosition, Vector4f aColor = {1.f, 0.f, 0.f, 1.0f})
		: Position(aPosition.x, aPosition.y, aPosition.z, 1), Color(aColor.x, aColor.y, aColor.z, aColor.w){};
	Vector4f Position = {0, 0, 0, 0};
	Vector4f Color = {0, 1, 0, 1};
};

class ShipyardShader;
class VertexResource;
class IndexResource;
class CommandList;

class DebugDrawer
{
	struct Primitive
	{
		Matrix Transform;
		std::vector<DebugVertex> Vertices{};
		std::vector<unsigned int> Indices{};
	};

	struct TimedPrimitives
	{
		Primitive myPrimitive;
		std::chrono::steady_clock::time_point myExpiry;
	};

public:
	bool enabled = true;

	bool Initialize();
	void Render(std::shared_ptr<CommandList> commandList);
	void EndFrame();

	void DebugRay(const Vector3f& aStart, const Vector3f& aDirection, float length = Math::Mega,
		const Vector3f& aColor = {1.f, 0.f, 0.f}, float aDuration = 0.0f);
	void AddDebugLine(const Vector3f& aStart, const Vector3f& aFinish, const Vector3f& aColor = {1.f, 0.f, 0.f}, float aDuration = 0.0f);
	void AddDebugGizmo(const Vector3f& aCenter, float aLength, float aDuration = 0.0f);
	void AddDebugBox(const Vector3f& aMin, const Vector3f& aMax, const Vector3f& aColor = {1.f, 0.f, 0.f},
		const Matrix& aTransform = Matrix{}, float aDuration = 0.0f);
	void AddDebugQuad(const Vector3f& center, const Vector3f& size, const Vector3f& aColor = {1.f, 0.f, 0.f}, float aDuration = 0.0f);
	void AddDebugSphere(const Vector3f& center, float radius, const Color& color, int resolution = 12, float aDuration = 0.0f);
	void AddDebugGrid(const Vector3f& aCenter, float anExtent, unsigned int someNumCells,
		const Vector3f& aColor = {1.f, 0.f, 0.f}, float aDuration = 0.0f);

private:
	void AddPrimitive(Primitive&& aPrimitive, float aDuration);

	std::vector<Primitive> myFramePrimitives;
	std::vector<TimedPrimitives> myPersistentPrimitives;
	std::thread::id myMainThreadId;

	std::shared_ptr<VertexResource> vertexBuffer;
	std::shared_ptr<IndexResource> indexBuffer;
	size_t myNumLineIndices = 0;

	std::shared_ptr<ShipyardShader> myLineVS;
	std::shared_ptr<ShipyardShader> myLinePS;
	bool myPrimitiveListDirty = false;
};
