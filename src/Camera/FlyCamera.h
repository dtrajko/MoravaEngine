#pragma once

#include "H2M/Scene/SceneCamera.h"

#define GLM_ENABLE_EXPERIMENTAL
#include "glm/glm.hpp"


class FlyCamera : public H2M::SceneCamera
{

public:
	FlyCamera();
	FlyCamera(glm::vec3 position, glm::vec3 up, float yaw, float pitch);
	FlyCamera(glm::vec3 position, float yaw, float pitch, float fovDegrees, float aspectRatio, float moveSpeed, float turnSpeed);
	~FlyCamera();

	virtual void OnUpdate(H2M::Timestep ts) override;
	virtual void OnEvent(H2M::Event& e) override;

	virtual void SetViewportSize(float width, float height) override;
	virtual void SetPitch(float pitch) override;
	virtual glm::mat4& GetViewMatrix() override;

	void UpdateProjection();
	void UpdateView();

};
