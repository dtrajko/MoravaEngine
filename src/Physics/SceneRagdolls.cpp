#include "SceneRagdolls.h"

#include "PhysicsLayers.h"
#include "PhysicsMath.h"
#include "RagdollGroupFilter.h"
#include "ScenePhysics.h"

#include "Animation/SceneAnimation.h"
#include "Scene/Scene.h"
#include "Renderer/Resources/Model.h"

#include "Core/Log.h"

#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Skeleton/Skeleton.h>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/matrix_decompose.hpp>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <unordered_map>


namespace
{
	// How stiffly a slumping body's joint motors hold its pose (a spring's frequency, Hz; critically damped), while their
	// torque lasts
	constexpr float MuscleFrequency = 4.0f;

	// Seconds after the start when the parts that touched then (an arm against the chest) collide again
	constexpr float UntangleAfter = 0.3f;

	// How a part's joint to its parent bends, by its bone's name: a hinge (the knees, the elbows) bends up to Bend from
	// straight; the others swing in a cone (Plane: forward and back, Normal: to the sides) and twist along the bone. Degrees
	struct JointLimits
	{
		bool Hinge = false;
		bool Knee = false;   // a hinge that bends backward (else forward: an elbow)
		float Bend = 0.0f;
		float Plane = 30.0f, Normal = 30.0f, Twist = 20.0f;
		float Mass = 3.0f;   // kg
	};

	JointLimits GetLimits(std::string name)
	{
		std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return (char)std::tolower(c); });
		auto has = [&name](const char* part) { return name.find(part) != std::string::npos; };
		JointLimits limits;
		if (has("lowerarm") || has("forearm"))
		{
			limits.Hinge = true;
			limits.Bend = 145.0f;
			limits.Mass = 2.0f;
		}
		else if (has("calf") || has("shin") || ((has("leg")) && !has("upleg") && !has("thigh")))
		{
			limits.Hinge = true;
			limits.Knee = true;
			limits.Bend = 140.0f;
			limits.Mass = 4.5f;
		}
		else if (has("thigh") || has("upleg"))
		{
			limits.Plane = 55.0f;
			limits.Normal = 30.0f;
			limits.Twist = 15.0f;
			limits.Mass = 9.0f;
		}
		else if (has("upperarm") || has("arm"))
		{
			limits.Plane = 70.0f;
			limits.Normal = 70.0f;
			limits.Twist = 40.0f;
			limits.Mass = 2.5f;
		}
		else if (has("head") || has("neck"))
		{
			limits.Plane = 45.0f;
			limits.Normal = 35.0f;
			limits.Twist = 40.0f;
			limits.Mass = 5.0f;
		}
		else if (has("spine") || has("chest"))
		{
			limits.Plane = 30.0f;
			limits.Normal = 20.0f;
			limits.Twist = 15.0f;
			limits.Mass = 18.0f;
		}
		else if (has("pelvis") || has("hips"))
		{
			limits.Mass = 12.0f;
		}
		return limits;
	}

	// A hitbox's shape padding meters fuller: a capsule's or a sphere's radius (also inside an offset: a collider's
	// RotatedTranslatedShape); other shapes as they are. (By sub type: Jolt is built without C++ RTTI)
	JPH::RefConst<JPH::Shape> Pad(const JPH::Shape* shape, float padding)
	{
		if (padding <= 0.0f)
		{
			return shape;
		}
		switch (shape->GetSubType())
		{
		case JPH::EShapeSubType::RotatedTranslated:
		{
			const JPH::RotatedTranslatedShape* moved = static_cast<const JPH::RotatedTranslatedShape*>(shape);
			return new JPH::RotatedTranslatedShape(moved->GetPosition(), moved->GetRotation(), Pad(moved->GetInnerShape(), padding));
		}
		case JPH::EShapeSubType::Capsule:
		{
			const JPH::CapsuleShape* capsule = static_cast<const JPH::CapsuleShape*>(shape);
			return new JPH::CapsuleShape(capsule->GetHalfHeightOfCylinder(), capsule->GetRadius() + padding);
		}
		case JPH::EShapeSubType::Sphere:
			return new JPH::SphereShape(static_cast<const JPH::SphereShape*>(shape)->GetRadius() + padding);
		default:
			return shape;
		}
	}

	AnimationTransform Decompose(const glm::mat4& matrix)
	{
		AnimationTransform transform;
		glm::vec3 skew;
		glm::vec4 perspective;
		if (!glm::decompose(matrix, transform.Scale, transform.Rotation, transform.Translation, skew, perspective))
		{
			transform = AnimationTransform();
			transform.Translation = glm::vec3(matrix[3]);
		}
		transform.Rotation = glm::normalize(transform.Rotation);
		return transform;
	}

	// Each node in the model's space for the pose (as AnimationSkeleton::ComputeBoneTransforms has them)
	void ComputeModel(const AnimationSkeleton& skeleton, const AnimationPose& pose, std::vector<glm::mat4>& model)
	{
		const std::vector<AnimationSkeleton::Node>& nodes = skeleton.GetNodes();
		model.resize(nodes.size());
		for (size_t i = 0; i < nodes.size(); i++)
		{
			const bool animated = i < pose.Nodes.size() && i < pose.Animated.size() && pose.Animated[i] != 0;
			const glm::mat4 local = animated ? pose.Nodes[i].GetMatrix() : nodes[i].BindMatrix;
			model[i] = nodes[i].Parent >= 0 ? model[nodes[i].Parent] * local : local;
		}
	}

	glm::vec3 Orthogonal(const glm::vec3& axis, const glm::vec3& to)
	{
		const glm::vec3 v = axis - to * glm::dot(axis, to);
		const float length = glm::length(v);
		return length > 1e-4f ? v / length : glm::vec3(0.0f);
	}

	glm::mat4 Rigid(const glm::vec3& position, const glm::quat& rotation)
	{
		return glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation);
	}
}

SceneRagdolls::SceneRagdolls() = default;

SceneRagdolls::~SceneRagdolls()
{
	// (the scene may be gone by now: only the bodies are taken out, of the physics world still there)
	m_Scene = nullptr;
	m_Animation = nullptr;
	Stop();
}

void SceneRagdolls::Start(Scene& scene, ScenePhysics& physics, SceneAnimation& animation)
{
	Stop();
	m_Scene = &scene;
	m_Physics = &physics;
	m_Animation = &animation;
	m_Filter = new RagdollGroupFilter();
}

void SceneRagdolls::Stop()
{
	for (auto& [entity, instance] : m_Ragdolls)
	{
		Destroy(instance);
	}
	m_Ragdolls.clear();
	m_Filter = nullptr;
	m_Scene = nullptr;
	m_Physics = nullptr;
	m_Animation = nullptr;
	m_NextGroup = 1;
}

void SceneRagdolls::Destroy(Instance& instance)
{
	if (m_Physics && m_Physics->GetWorld())
	{
		std::vector<JPH::BodyID> bodies;
		for (const Part& part : instance.Parts)
		{
			bodies.push_back(part.Body);
		}
		m_Physics->RemoveExternalBodies(bodies);
		if (instance.Ragdoll)
		{
			instance.Ragdoll->RemoveFromPhysicsSystem();
		}
	}
	instance.Ragdoll = nullptr; // (its bodies and joints go with it)
	instance.Settings = nullptr;
	if (m_Filter)
	{
		m_Filter->Tables.erase(instance.Group);
	}
	if (m_Animation && m_Scene && m_Scene->Exists(instance.Entity))
	{
		m_Animation->ClearPoseOverride(instance.Entity);
	}
}

int SceneRagdolls::FindPart(const AnimationSkeleton& skeleton, const Instance& instance, int node)
{
	const std::vector<AnimationSkeleton::Node>& nodes = skeleton.GetNodes();
	for (int i = node; i >= 0 && i < (int)nodes.size(); i = nodes[i].Parent)
	{
		if (i < (int)instance.NodePart.size() && instance.NodePart[i] >= 0)
		{
			return instance.NodePart[i];
		}
	}
	return -1;
}

void SceneRagdolls::ExcludeCharacterBodies()
{
	std::vector<JPH::BodyID> bodies;
	m_Physics->GetCharacterBodies(bodies);
	Exclude(bodies);
}

bool SceneRagdolls::PassThrough(EntityID entity)
{
	const JPH::BodyID body = m_Physics && m_Physics->GetWorld() ? m_Physics->GetEntityBody(entity) : JPH::BodyID();
	if (body.IsInvalid())
	{
		return false;
	}
	Exclude({ body });
	return true;
}

void SceneRagdolls::Exclude(const std::vector<JPH::BodyID>& bodies)
{
	const JPH::BodyLockInterface& locks = m_Physics->GetWorld()->GetSystem().GetBodyLockInterface();
	for (JPH::BodyID id : bodies)
	{
		JPH::BodyLockWrite lock(locks, id);
		if (lock.Succeeded() && lock.GetBody().GetCollisionGroup().GetGroupFilter() != m_Filter.GetPtr())
		{
			lock.GetBody().SetCollisionGroup(JPH::CollisionGroup(m_Filter, RagdollGroupFilter::Excluded, 0));
		}
	}
}

bool SceneRagdolls::Create(EntityID entity, const glm::vec3& impulse, const glm::vec3& point, const Fall& fall)
{
	if (!m_Scene || !m_Physics || !m_Physics->GetWorld() || !m_Scene->Exists(entity))
	{
		return false;
	}
	if (Has(entity))
	{
		return true;
	}
	const ModelComponent* modelComponent = m_Scene->TryGet<ModelComponent>(entity);
	const AnimationSkeleton* skeleton = modelComponent && modelComponent->Model ? modelComponent->Model->GetSkeleton() : nullptr;
	const std::string& name = m_Scene->Get<NameComponent>(entity).Name;
	if (!skeleton)
	{
		Log::GetLogger()->warn("Ragdoll: '{0}' has no animated model", name);
		return false;
	}
	JPH::BodyInterface& bodies = m_Physics->GetWorld()->GetBodyInterface();

	Instance instance;
	instance.Entity = entity;
	if (const AnimationPose* pose = m_Animation->GetPose(entity))
	{
		instance.Pose = *pose;
	}
	else
	{
		skeleton->GetBindPose(instance.Pose);
	}
	const size_t nodeCount = skeleton->GetNodes().size();
	instance.Pose.Nodes.resize(nodeCount);
	instance.Pose.Animated.resize(nodeCount, 0);
	ComputeModel(*skeleton, instance.Pose, instance.Model);
	const glm::mat4 entityWorld = m_Scene->GetWorldTransform(entity);

	// The parts: the hitboxes on its bones (one per bone), each parent before its children
	struct Source
	{
		int Node;
		EntityID Hitbox;
		JPH::BodyID Body;
	};
	std::vector<Source> sources;
	for (EntityID child : m_Scene->GetChildren(entity))
	{
		const BoneAttachmentComponent* attachment = m_Scene->TryGet<BoneAttachmentComponent>(child);
		const ColliderComponent* collider = m_Scene->TryGet<ColliderComponent>(child);
		if (!attachment || !collider || collider->IsTrigger)
		{
			continue;
		}
		const int node = skeleton->FindNode(attachment->Bone);
		const JPH::BodyID body = m_Physics->GetEntityBody(child);
		if (node < 0 || body.IsInvalid() ||
			std::any_of(sources.begin(), sources.end(), [node](const Source& s) { return s.Node == node; }))
		{
			continue;
		}
		sources.push_back({ node, child, body });
	}
	std::sort(sources.begin(), sources.end(), [](const Source& a, const Source& b) { return a.Node < b.Node; });
	instance.NodePart.assign(nodeCount, -1);
	const std::vector<AnimationSkeleton::Node>& nodes = skeleton->GetNodes();
	JPH::Ref<JPH::Skeleton> joints = new JPH::Skeleton();
	std::vector<int> parentParts;
	for (const Source& source : sources)
	{
		const int parent = FindPart(*skeleton, instance, nodes[source.Node].Parent);
		if (parent < 0 && !instance.Parts.empty())
		{
			Log::GetLogger()->warn("Ragdoll: '{0}': the hitbox on '{1}' has no hitbox up its skeleton: left out", name, nodes[source.Node].Name);
			continue;
		}
		Part part;
		part.Node = source.Node;
		part.Hitbox = source.Hitbox;
		instance.NodePart[source.Node] = (int)instance.Parts.size();
		instance.Parts.push_back(part);
		parentParts.push_back(parent);
		joints->AddJoint(nodes[source.Node].Name, parent);
	}
	if (instance.Parts.size() < 2)
	{
		Log::GetLogger()->warn("Ragdoll: '{0}' has {1} hitbox(es) on its bones: no ragdoll", name, instance.Parts.size());
		return false;
	}

	// The character's way and its right, for the hinges of straight limbs (the model faces its +Z, as glTF has it)
	glm::vec3 forward = glm::vec3(entityWorld * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f));
	forward.y = 0.0f;
	forward = glm::length(forward) > 1e-4f ? glm::normalize(forward) : glm::vec3(0.0f, 0.0f, -1.0f);
	const glm::vec3 up(0.0f, 1.0f, 0.0f);
	const glm::vec3 right = glm::cross(forward, up);

	// The bodies where the hitboxes are, of their shapes; each one's bone along its Y
	instance.Settings = new JPH::RagdollSettings();
	instance.Settings->mSkeleton = joints;
	instance.Settings->mParts.resize(instance.Parts.size());
	std::vector<glm::vec3> along(instance.Parts.size()), jointAt(instance.Parts.size());
	std::vector<JPH::Mat44> bodyMatrices(instance.Parts.size());
	const JPH::BodyLockInterface& locks = m_Physics->GetWorld()->GetSystem().GetBodyLockInterface();
	for (size_t p = 0; p < instance.Parts.size(); p++)
	{
		Part& part = instance.Parts[p];
		const Source& source = *std::find_if(sources.begin(), sources.end(), [&part](const Source& s) { return s.Node == part.Node; });
		JPH::RefConst<JPH::Shape> shape;
		{
			JPH::BodyLockRead lock(locks, source.Body);
			if (lock.Succeeded())
			{
				shape = lock.GetBody().GetShape();
			}
		}
		if (!shape)
		{
			return false;
		}
		glm::vec3 position, scale, skew;
		glm::quat rotation;
		glm::vec4 perspective;
		glm::decompose(m_Scene->GetWorldTransform(part.Hitbox), scale, rotation, position, skew, perspective);
		rotation = glm::normalize(rotation);
		const glm::mat4 nodeWorld = entityWorld * instance.Model[part.Node];
		part.BodyToNode = glm::inverse(Rigid(position, rotation)) * nodeWorld;
		part.PreviousPosition = part.Position = position;
		part.PreviousRotation = part.Rotation = rotation;
		jointAt[p] = glm::vec3(nodeWorld[3]);
		along[p] = glm::vec3(nodeWorld * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f));
		along[p] = glm::length(along[p]) > 1e-6f ? glm::normalize(along[p]) : up;
		bodyMatrices[p] = JPH::Mat44::sRotationTranslation(ToJolt(rotation), ToJolt(position));

		const JointLimits limits = GetLimits(nodes[part.Node].Name);
		JPH::RagdollSettings::Part& settings = instance.Settings->mParts[p];
		settings.SetShape(Pad(shape, fall.Padding));
		settings.mPosition = ToJolt(position);
		settings.mRotation = ToJolt(rotation);
		settings.mMotionType = JPH::EMotionType::Dynamic;
		settings.mObjectLayer = ObjectLayers::Dynamic;
		settings.mMotionQuality = JPH::EMotionQuality::LinearCast; // (a fast-thrown hand doesn't go through a wall)
		settings.mFriction = 0.8f;
		settings.mRestitution = 0.0f;
		settings.mLinearDamping = 0.1f;
		settings.mAngularDamping = 0.6f;
		settings.mGravityFactor = std::max(fall.Gravity, 0.0f);
		settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
		settings.mMassPropertiesOverride.mMass = limits.Mass;
	}

	// The joints, from the pose as it is now (so it starts within them): at each part's bone, to its parent's part
	for (size_t p = 1; p < instance.Parts.size(); p++)
	{
		const int parent = parentParts[p];
		const JointLimits limits = GetLimits(nodes[instance.Parts[p].Node].Name);
		const JPH::RVec3 at = ToJolt(jointAt[p]);
		const glm::vec3 twist = along[p];
		if (limits.Hinge)
		{
			// Bent: its axis across both bones, turning one way it bends further; straight: across the body
			const float bend = std::acos(std::clamp(glm::dot(along[parent], twist), -1.0f, 1.0f));
			glm::vec3 axis = glm::cross(along[parent], twist);
			if (bend < glm::radians(10.0f) || glm::length(axis) < 1e-3f)
			{
				axis = limits.Knee ? -right : right;
			}
			axis = glm::normalize(axis);
			glm::vec3 normal = Orthogonal(twist, axis);
			if (normal == glm::vec3(0.0f))
			{
				normal = Orthogonal(up, axis);
			}
			JPH::Ref<JPH::HingeConstraintSettings> hinge = new JPH::HingeConstraintSettings();
			hinge->mSpace = JPH::EConstraintSpace::WorldSpace;
			hinge->mPoint1 = hinge->mPoint2 = at;
			hinge->mHingeAxis1 = hinge->mHingeAxis2 = ToJolt(axis);
			hinge->mNormalAxis1 = hinge->mNormalAxis2 = ToJolt(normal);
			const float straight = std::min(bend, glm::radians(limits.Bend));
			hinge->mLimitsMin = -std::min(straight + glm::radians(3.0f), glm::pi<float>());
			hinge->mLimitsMax = std::max(glm::radians(limits.Bend) - straight, 0.0f);
			hinge->mMaxFrictionTorque = 1.0f;
			hinge->mMotorSettings = JPH::MotorSettings(MuscleFrequency, 1.0f);
			instance.Settings->mParts[p].mToParent = hinge;
		}
		else
		{
			glm::vec3 plane = Orthogonal(std::abs(glm::dot(twist, right)) < 0.7f ? right : forward, twist);
			if (plane == glm::vec3(0.0f))
			{
				plane = Orthogonal(up, twist);
			}
			JPH::Ref<JPH::SwingTwistConstraintSettings> swing = new JPH::SwingTwistConstraintSettings();
			swing->mSpace = JPH::EConstraintSpace::WorldSpace;
			swing->mPosition1 = swing->mPosition2 = at;
			swing->mTwistAxis1 = swing->mTwistAxis2 = ToJolt(twist);
			swing->mPlaneAxis1 = swing->mPlaneAxis2 = ToJolt(plane);
			swing->mPlaneHalfConeAngle = glm::radians(limits.Plane);
			swing->mNormalHalfConeAngle = glm::radians(limits.Normal);
			swing->mTwistMinAngle = -glm::radians(limits.Twist);
			swing->mTwistMaxAngle = glm::radians(limits.Twist);
			swing->mMaxFrictionTorque = 1.0f;
			swing->mSwingMotorSettings = swing->mTwistMotorSettings = JPH::MotorSettings(MuscleFrequency, 1.0f);
			instance.Settings->mParts[p].mToParent = swing;
		}
	}
	instance.Settings->Stabilize();
	// Not with its neighbors, nor with the parts it touches now (an arm against the chest: no push apart at the start)
	instance.Settings->DisableParentChildCollisions(bodyMatrices.data(), 0.02f);
	// Of those, the pairs that only touched (not neighbors): to collide again a moment later (Instance::Untangle)
	if (const JPH::GroupFilterTable* table = static_cast<const JPH::GroupFilterTable*>(instance.Settings->mParts[0].mCollisionGroup.GetGroupFilter()))
	{
		std::string names;
		for (uint32_t i = 0; i < (uint32_t)instance.Parts.size(); i++)
		{
			for (uint32_t j = i + 1; j < (uint32_t)instance.Parts.size(); j++)
			{
				if (parentParts[j] != (int)i && parentParts[i] != (int)j && !table->IsCollisionEnabled(i, j))
				{
					instance.Untangle.push_back({ i, j });
					names += " " + nodes[instance.Parts[i].Node].Name + "/" + nodes[instance.Parts[j].Node].Name;
				}
			}
		}
		if (!names.empty())
		{
			Log::GetLogger()->info("Ragdoll: '{0}': touching at the start, colliding after {1} s:{2}", name, UntangleAfter, names);
		}
	}
	instance.Settings->CalculateBodyIndexToConstraintIndex();
	instance.Settings->CalculateConstraintIndexToBodyIdxPair();
	instance.Group = m_NextGroup++;
	// (DisableParentChildCollisions gave every part its GroupFilterTable; Jolt is built without C++ RTTI: no dynamic_cast)
	if (const JPH::GroupFilterTable* table = static_cast<const JPH::GroupFilterTable*>(instance.Settings->mParts[0].mCollisionGroup.GetGroupFilter()))
	{
		m_Filter->Tables[instance.Group] = const_cast<JPH::GroupFilterTable*>(table);
	}
	for (JPH::RagdollSettings::Part& settings : instance.Settings->mParts)
	{
		settings.mCollisionGroup.SetGroupFilter(m_Filter);
	}
	ExcludeCharacterBodies();

	instance.Ragdoll = instance.Settings->CreateRagdoll(instance.Group, (JPH::uint64)entity, &m_Physics->GetWorld()->GetSystem());
	if (!instance.Ragdoll)
	{
		Log::GetLogger()->warn("Ragdoll: '{0}': the physics world is full", name);
		m_Filter->Tables.erase(instance.Group);
		return false;
	}
	instance.Ragdoll->AddToPhysicsSystem(JPH::EActivation::Activate);
	// Slumping: the joints were made in this pose, so it is where their motors aim (a hinge's angle 0, a swing-twist's
	// rotation none)
	instance.HowItFalls = fall;
	if (fall.Slump > 0.0f && fall.Muscle > 0.0f)
	{
		SetMuscles(instance, fall.Muscle, true);
	}

	// Moving as its hitboxes moved, and pushed where it was hit (the nearest part)
	std::vector<std::pair<JPH::BodyID, EntityID>> external;
	size_t nearest = 0;
	float nearestDistance = FLT_MAX;
	for (size_t p = 0; p < instance.Parts.size(); p++)
	{
		Part& part = instance.Parts[p];
		part.Body = instance.Ragdoll->GetBodyID((int)p);
		const JPH::BodyID hitbox = m_Physics->GetEntityBody(part.Hitbox);
		bodies.SetLinearAndAngularVelocity(part.Body, bodies.GetLinearVelocity(hitbox), bodies.GetAngularVelocity(hitbox));
		external.emplace_back(part.Body, part.Hitbox);
		const float distance = glm::length(ToGlm(bodies.GetCenterOfMassPosition(part.Body)) - point);
		if (distance < nearestDistance)
		{
			nearestDistance = distance;
			nearest = p;
		}
	}
	if (glm::length(impulse) > 0.0f)
	{
		bodies.AddImpulse(instance.Parts[nearest].Body, ToJolt(impulse), ToJolt(point));
	}
	m_Physics->AddExternalBodies(external);
	m_Animation->SetPoseOverride(entity, instance.Pose);
	Log::GetLogger()->info("Ragdoll: '{0}' of {1} parts, pushed at '{2}' (gravity {3:.2f}, slump {4:.2f} s, muscle {5:.0f} N m)", name,
		instance.Parts.size(), nodes[instance.Parts[nearest].Node].Name, fall.Gravity, fall.Slump, fall.Muscle);
	m_Ragdolls.emplace(entity, std::move(instance));
	return true;
}

bool SceneRagdolls::Remove(EntityID entity)
{
	auto it = m_Ragdolls.find(entity);
	if (it == m_Ragdolls.end())
	{
		return false;
	}
	Destroy(it->second);
	m_Ragdolls.erase(it);
	return true;
}

bool SceneRagdolls::IsResting(EntityID entity, bool& resting) const
{
	auto it = m_Ragdolls.find(entity);
	if (it == m_Ragdolls.end() || !it->second.Ragdoll)
	{
		return false;
	}
	resting = !it->second.Ragdoll->IsActive();
	return true;
}

bool SceneRagdolls::Pull(EntityID entity, const std::string& bone, const glm::vec3& target, float maxSpeed)
{
	auto it = m_Ragdolls.find(entity);
	if (it == m_Ragdolls.end() || !m_Scene->Exists(entity))
	{
		return false;
	}
	Instance& instance = it->second;
	const ModelComponent* model = m_Scene->TryGet<ModelComponent>(entity);
	const AnimationSkeleton* skeleton = model && model->Model ? model->Model->GetSkeleton() : nullptr;
	const int node = skeleton ? skeleton->FindNode(bone) : -1;
	const int part = node >= 0 ? FindPart(*skeleton, instance, node) : -1;
	if (part < 0 || node >= (int)instance.Model.size())
	{
		return false;
	}
	const glm::vec3 at = glm::vec3(m_Scene->GetWorldTransform(entity) * instance.Model[node][3]);
	glm::vec3 velocity = (target - at) / 0.1f;
	const float speed = glm::length(velocity);
	if (speed > maxSpeed && speed > 0.0f)
	{
		velocity *= maxSpeed / speed;
	}
	JPH::BodyInterface& bodies = m_Physics->GetWorld()->GetBodyInterface();
	bodies.SetLinearVelocity(instance.Parts[part].Body, ToJolt(velocity));
	bodies.ActivateBody(instance.Parts[part].Body);
	return true;
}

void SceneRagdolls::SetMuscles(Instance& instance, float torque, bool on)
{
	instance.Slumping = on;
	const JPH::EMotorState state = on ? JPH::EMotorState::Position : JPH::EMotorState::Off;
	for (int c = 0; c < (int)instance.Ragdoll->GetConstraintCount(); c++)
	{
		JPH::TwoBodyConstraint* constraint = instance.Ragdoll->GetConstraint(c);
		// (Jolt is built without C++ RTTI: its own sub type, then static_cast)
		if (constraint->GetSubType() == JPH::EConstraintSubType::Hinge)
		{
			JPH::HingeConstraint* hinge = static_cast<JPH::HingeConstraint*>(constraint);
			hinge->GetMotorSettings().SetTorqueLimit(torque);
			hinge->SetTargetAngle(0.0f);
			hinge->SetMotorState(state);
		}
		else if (constraint->GetSubType() == JPH::EConstraintSubType::SwingTwist)
		{
			JPH::SwingTwistConstraint* swing = static_cast<JPH::SwingTwistConstraint*>(constraint);
			swing->GetSwingMotorSettings().SetTorqueLimit(torque);
			swing->GetTwistMotorSettings().SetTorqueLimit(torque);
			swing->SetTargetOrientationCS(JPH::Quat::sIdentity());
			swing->SetSwingMotorState(state);
			swing->SetTwistMotorState(state);
		}
	}
}

void SceneRagdolls::AfterStep(float dt)
{
	if (!m_Physics || !m_Physics->GetWorld())
	{
		return;
	}
	const JPH::BodyInterface& bodies = m_Physics->GetWorld()->GetBodyInterface();
	for (auto& [entity, instance] : m_Ragdolls)
	{
		instance.Time += dt;
		if (!instance.Untangle.empty() && instance.Time >= UntangleAfter)
		{
			// (Between the steps: the table isn't read now)
			auto table = m_Filter->Tables.find(instance.Group);
			for (const auto& [a, b] : instance.Untangle)
			{
				if (table != m_Filter->Tables.end())
				{
					table->second->EnableCollision(a, b);
				}
			}
			instance.Untangle.clear();
		}
		if (instance.Slumping)
		{
			// Weaker each step, to nothing at the end of the slump (then off: limp, and it can come to rest)
			const float left = 1.0f - instance.Time / instance.HowItFalls.Slump;
			SetMuscles(instance, instance.HowItFalls.Muscle * std::max(left, 0.0f), left > 0.0f);
		}
		for (Part& part : instance.Parts)
		{
			JPH::RVec3 position;
			JPH::Quat rotation;
			bodies.GetPositionAndRotation(part.Body, position, rotation);
			part.PreviousPosition = part.Position;
			part.PreviousRotation = part.Rotation;
			part.Position = ToGlm(position);
			part.Rotation = ToGlm(rotation);
		}
	}
}

void SceneRagdolls::Update(float alpha)
{
	if (!m_Scene)
	{
		return;
	}
	for (auto it = m_Ragdolls.begin(); it != m_Ragdolls.end();)
	{
		Instance& instance = it->second;
		if (!m_Scene->Exists(instance.Entity))
		{
			Destroy(instance); // (its entity destroyed: its parts go)
			it = m_Ragdolls.erase(it);
			continue;
		}
		++it;
		const ModelComponent* model = m_Scene->TryGet<ModelComponent>(instance.Entity);
		const AnimationSkeleton* skeleton = model && model->Model ? model->Model->GetSkeleton() : nullptr;
		if (!skeleton || skeleton->GetNodes().size() != instance.Pose.Nodes.size())
		{
			continue;
		}
		// Each node in the model's space: a part's where its body is, the others under their parents as they were
		const glm::mat4 toModel = glm::inverse(m_Scene->GetWorldTransform(instance.Entity));
		const std::vector<AnimationSkeleton::Node>& nodes = skeleton->GetNodes();
		for (size_t i = 0; i < nodes.size(); i++)
		{
			const glm::mat4 parent = nodes[i].Parent >= 0 ? instance.Model[nodes[i].Parent] : glm::mat4(1.0f);
			const int p = instance.NodePart[i];
			if (p < 0)
			{
				const glm::mat4 local = instance.Pose.Animated[i] ? instance.Pose.Nodes[i].GetMatrix() : nodes[i].BindMatrix;
				instance.Model[i] = parent * local;
				continue;
			}
			const Part& part = instance.Parts[p];
			const glm::mat4 body = Rigid(glm::mix(part.PreviousPosition, part.Position, alpha),
				glm::slerp(part.PreviousRotation, part.Rotation, alpha));
			instance.Model[i] = toModel * body * part.BodyToNode;
			instance.Pose.Nodes[i] = Decompose(glm::inverse(parent) * instance.Model[i]);
			instance.Pose.Animated[i] = 1;
		}
		m_Animation->SetPoseOverride(instance.Entity, instance.Pose);
	}
}
