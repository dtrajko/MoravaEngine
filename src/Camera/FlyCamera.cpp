#include "FlyCamera.h"

#include "Core/CommonValues.h"


FlyCamera::FlyCamera() : FlyCamera(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), 0.0f, 0.0f) {}

FlyCamera::FlyCamera(glm::vec3 position, glm::vec3 up, float yaw, float pitch)
	: SceneCamera()
{
	m_Position = position;
	m_Yaw = yaw;
	m_Pitch = pitch;
	m_ProjectionType = ProjectionType::Perspective; // (the setters of the lens compute the projection by it)
	m_PerspectiveFOV = glm::radians(45.0f);
	m_AspectRatio = 1.778f;

	m_WorldUp = up;
	m_Front = glm::vec3(0.0f, 0.0f, -1.0f);

	UpdateView();

	// Valid projection from the start (otherwise it stays identity until the first SetViewportSize, i.e. window resize)
	m_ProjectionMatrix = glm::perspective(m_PerspectiveFOV, m_AspectRatio, m_PerspectiveNear, m_PerspectiveFar);
}

FlyCamera::FlyCamera(glm::vec3 position, float yaw, float pitch, float fovDegrees, float aspectRatio, float moveSpeed, float turnSpeed)
{
	m_Position = position;
	m_Yaw = yaw;
	m_Pitch = pitch;
	m_ProjectionType = ProjectionType::Perspective; // (the setters of the lens compute the projection by it)
	m_PerspectiveFOV = glm::radians(fovDegrees);
	m_AspectRatio = aspectRatio;

	m_WorldUp = glm::vec3(0.0f, 1.0f, 0.0f);
	m_Front = glm::vec3(0.0f, 0.0f, -1.0f);

	UpdateView();

	// Valid projection from the start (otherwise it stays identity until the first SetViewportSize, i.e. window resize)
	m_ProjectionMatrix = glm::perspective(m_PerspectiveFOV, m_AspectRatio, m_PerspectiveNear, m_PerspectiveFar);
}

FlyCamera::~FlyCamera() {}

void FlyCamera::UpdateProjection()
{
	m_AspectRatio = m_ViewportWidth / m_ViewportHeight;
	m_ProjectionMatrix = glm::perspective(m_PerspectiveFOV, m_AspectRatio, m_PerspectiveNear, m_PerspectiveFar);
}

void FlyCamera::UpdateView()
{
	m_ViewMatrix = glm::lookAt(m_Position, m_Position + glm::normalize(m_Front), m_Up);
}

void FlyCamera::OnUpdate(Timestep ts)
{
	// Straight up or down (a map's camera: Shooter Phase 7.2.3) the front has no side: the right from the yaw (from +X
	// toward +Z, as the front's), the same right a slightly tilted camera has
	glm::vec3 right = glm::cross(m_Front, m_WorldUp);
	if (glm::length(right) < 1e-3f)
	{
		right = glm::vec3(-std::sin(glm::radians(m_Yaw)), 0.0f, std::cos(glm::radians(m_Yaw)));
	}
	m_Right = glm::normalize(right);
	m_Up = glm::normalize(glm::cross(m_Right, m_Front));

	UpdateView();
}

void FlyCamera::OnEvent(Event& e)
{
	EventDispatcher dispatcher(e);
	dispatcher.Dispatch<MouseScrolledEvent>(MORAVA_BIND_EVENT_FN(FlyCamera::OnMouseScroll));
}

void FlyCamera::SetViewportSize(float width, float height)
{
	m_ViewportWidth = width;
	m_ViewportHeight = height;

	UpdateProjection();
}

void FlyCamera::SetPitch(float pitch)
{
	// preventing the invertion of orientation
	if (pitch > 89.0f) pitch = 89.0f;
	if (pitch <= -89.0f) pitch = -89.0f;

	m_Pitch = pitch;
}

glm::mat4& FlyCamera::GetViewMatrix()
{
	m_ViewMatrix = glm::lookAt(m_Position, m_Position + glm::normalize(m_Front), m_Up);
	return m_ViewMatrix;
}
