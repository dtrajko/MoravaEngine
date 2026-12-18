// Compiled without C++ RTTI and without the precompiled header on GCC and Clang (CMakeLists.txt): see the header
#include "RagdollGroupFilter.h"


bool RagdollGroupFilter::CanCollide(const JPH::CollisionGroup& a, const JPH::CollisionGroup& b) const
{
	const JPH::CollisionGroup::GroupID first = a.GetGroupID(), second = b.GetGroupID();
	const bool ragdollA = first != JPH::CollisionGroup::cInvalidGroup && first != Excluded;
	const bool ragdollB = second != JPH::CollisionGroup::cInvalidGroup && second != Excluded;
	if ((first == Excluded && ragdollB) || (second == Excluded && ragdollA))
	{
		return false;
	}
	if (ragdollA && first == second)
	{
		const auto table = Tables.find(first);
		return table == Tables.end() || table->second->CanCollide(a, b);
	}
	return true;
}
