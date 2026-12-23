#define _CRT_SECURE_NO_WARNINGS

#pragma once

#include "Core/Ref.h"

#include "DX11.h"

#include <unordered_set>

	
class DX11PhysicalDevice : public RefCounted
{
public:
	DX11PhysicalDevice();
	~DX11PhysicalDevice();

	static Ref<DX11PhysicalDevice> Select();

	friend class DX11Device;
};

// Represents a logical device
class DX11Device : public RefCounted
{
public:
	DX11Device(const Ref<DX11PhysicalDevice>& physicalDevice);
	~DX11Device();

	const Ref<DX11PhysicalDevice>& GetPhysicalDevice() const { return m_PhysicalDevice; }

	ID3D11Device* GetDX11Device() const { return m_LogicalDevice; }

private:
	Ref<DX11PhysicalDevice> m_PhysicalDevice;

	ID3D11Device* m_LogicalDevice; // m_d3d_device

};
