#pragma once

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>

#include <unordered_map>


/**
 * Who a ragdoll's parts collide with: not with their own ragdoll's parts next to them (each ragdoll's GroupFilterTable:
 * parent and child, and for a moment the parts that touched at the start: SceneRagdolls::Instance::Untangle), and never with the bodies in the Excluded group (every
 * character's capsule and hitboxes, ExcludeCharacterBodies; what a script lets them through: PassThrough); everything else as the layers say.
 *
 * CanCollide is defined in RagdollGroupFilter.cpp, so the class's vtable and C++ type info are made there alone. That
 * file is compiled without C++ RTTI, as Jolt is (GCC and Clang; CMakeLists.txt): the type info of a class derived from
 * JPH::GroupFilter would need JPH::GroupFilter's, which a Jolt built without RTTI does not have (Linux link error).
 */
class RagdollGroupFilter final : public JPH::GroupFilter
{
public:
	static constexpr JPH::CollisionGroup::GroupID Excluded = 0xFFFFFFF0u;

	// Each ragdoll's table, by its group (changed only between the steps)
	std::unordered_map<JPH::CollisionGroup::GroupID, JPH::Ref<JPH::GroupFilterTable>> Tables;

	virtual bool CanCollide(const JPH::CollisionGroup& a, const JPH::CollisionGroup& b) const override;
};
