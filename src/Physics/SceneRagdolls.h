#pragma once

#include "Animation/AnimationClip.h"

#include "Scene/Components.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Ragdoll/Ragdoll.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <map>
#include <string>
#include <vector>


class Scene;
class RagdollGroupFilter;
class SceneAnimation;
class ScenePhysics;

// How a ragdoll falls (SceneRagdolls::Create): Gravity, of the world's (below 1: slower, as in slow motion; it keeps it);
// Slump seconds the joints' motors hold the pose it had when it started, at most Muscle N m, fading to nothing (0: limp at
// once): the knees give way and the body sags, rather than dropping as a sack. Padding: meters added to the radius of its
// parts' capsules and spheres over the hitboxes' (hitboxes are slimmer than the clothed model they stand for: without it a
// limb rests against the torso's hitbox inside the model's chest, the vest)
struct RagdollFall
{
	float Gravity = 1.0f;
	float Slump = 0.0f;
	float Muscle = 0.0f;
	float Padding = 0.03f;
};

/**
 * A running game's ragdolls (Shooter Phase 12, docs/games/Shooter_Plan.html): a character's body gone limp, its bones where
 * physics throws them. A ragdoll is made from the skinned model's hitboxes (its children with a Bone Attachment, a Collider
 * and a Rigid Body: a guard's head, torso, pelvis, legs and arms), each one a dynamic body of its shape where it is, held to
 * its parent's (the nearest hitbox up the skeleton) by a joint at its bone: a hinge at the knees and the elbows, a cone and
 * a twist elsewhere, their limits from the bone's name (thigh, calf, upperarm, lowerarm, spine, head...). It starts moving
 * as the hitboxes moved with the animation, plus a push where it was hit.
 *
 * Each frame the bodies (between the last two steps, as the other bodies are drawn) become the bones of the model's pose
 * (SceneAnimation::SetPoseOverride: its states stand still), the bones between them (the neck, the hands, the feet) as the
 * last animated frame had them. The hitboxes follow that pose; the parts stand in for them to the queries (a shot hits the
 * part: its hitbox's entity), and neither collides with the other, nor with any character's own bodies or capsules (the
 * player walks through a body; living guards don't kick it about). Parts of different ragdolls collide.
 *
 * GameSystems owns it, stepping with the physics (AfterStep) and posing before the animators (Update). The scripts start
 * one (C# Ragdoll.Start), read whether it rests, and pull a bone of it (a body dragged by its shoulders).
 */
class SceneRagdolls
{
public:
	SceneRagdolls();
	~SceneRagdolls(); // (where the filter's type is known)
	SceneRagdolls(const SceneRagdolls&) = delete;
	SceneRagdolls& operator=(const SceneRagdolls&) = delete;

	void Start(Scene& scene, ScenePhysics& physics, SceneAnimation& animation);
	void Stop();
	bool IsRunning() const { return m_Scene != nullptr; }

	// (outside the class: GCC takes a default argument of a struct with member initializers only once the class is complete)
	using Fall = RagdollFall;

	// The model entity's ragdoll (it has one already: true, nothing changes), pushed by impulse (N s, 0: none) at point
	// (in the world: the part nearest to it takes it), falling as fall says. False: no game runs, the entity has no
	// animated model, or fewer than two hitboxes on its bones
	bool Create(EntityID entity, const glm::vec3& impulse, const glm::vec3& point, const Fall& fall = Fall());
	// Gone: the model animated again by its animator (false: it had no ragdoll)
	bool Remove(EntityID entity);
	bool Has(EntityID entity) const { return m_Ragdolls.count(entity) != 0; }
	// Every part at rest (asleep). False: no ragdoll
	bool IsResting(EntityID entity, bool& resting) const;
	// A bone of it (a part's, or a bone between parts: its part is the nearest one up the skeleton) toward target in the
	// world: its part given the speed that takes the bone there in about a tenth of a second, at most maxSpeed (m/s). Each
	// frame it is pulled; let go, it falls as it will. False: no ragdoll, or no such bone
	bool Pull(EntityID entity, const std::string& bone, const glm::vec3& target, float maxSpeed);

	// No ragdoll collides with this entity's body (a lift's railings, which limbs get caught on). False: it has none
	bool PassThrough(EntityID entity);

	// After each physics step of dt seconds: where the parts are (and were, for drawing between the steps); the muscles
	// that hold a slumping one weaker
	void AfterStep(float dt);
	// Each frame before the animators: the poses, alpha of the way from the previous step to the last one
	void Update(float alpha);

	uint32_t GetCount() const { return (uint32_t)m_Ragdolls.size(); }

private:
	struct Part
	{
		int Node = -1;                                 // the skeleton's node it moves
		EntityID Hitbox = NoEntity;        // the hitbox it was made from (and stands in for)
		JPH::BodyID Body;
		glm::mat4 BodyToNode = glm::mat4(1.0f);        // the node in the body's space (its scale too)
		glm::vec3 PreviousPosition = glm::vec3(0.0f), Position = glm::vec3(0.0f);
		glm::quat PreviousRotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f), Rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
	};
	struct Instance
	{
		EntityID Entity = NoEntity;
		uint32_t Group = 0;                            // its collision group
		JPH::Ref<JPH::RagdollSettings> Settings;
		JPH::Ref<JPH::Ragdoll> Ragdoll;
		std::vector<Part> Parts;
		std::vector<int> NodePart;                     // each node's part (-1: none)
		AnimationPose Pose;                            // the frame's (the bones between the parts: as at the start)
		std::vector<glm::mat4> Model;                  // each node in the model's space, as the frame's pose has it
		Fall HowItFalls;
		float Time = 0.0f;                             // seconds since it started
		bool Slumping = false;                         // the joints' motors still hold it
		// The parts that touched at the start, not neighbors (an arm against the chest, a hand on the rifle at the
		// chest): not colliding at first (no push apart in the first step), colliding again after UntangleAfter (pushed
		// apart gently while it falls), so a limb doesn't stay in the torso
		std::vector<std::pair<uint32_t, uint32_t>> Untangle;
	};

	// Its joints' motors at most torque N m (holding the pose it started in), or off
	static void SetMuscles(Instance& instance, float torque, bool on);

	void Destroy(Instance& instance);
	// The bodies the parts never collide with (every character's own bodies and capsules): in the filter's group for them
	void ExcludeCharacterBodies();
	void Exclude(const std::vector<JPH::BodyID>& bodies);
	// The part that moves a node: its own, or the nearest one up the skeleton's (-1: none)
	static int FindPart(const AnimationSkeleton& skeleton, const Instance& instance, int node);

	Scene* m_Scene = nullptr;
	ScenePhysics* m_Physics = nullptr;
	SceneAnimation* m_Animation = nullptr;
	JPH::Ref<RagdollGroupFilter> m_Filter;
	std::map<EntityID, Instance> m_Ragdolls;
	uint32_t m_NextGroup = 1;
};
