#include "AnimationSelfTest.h"

#include "AnimationClip.h"
#include "AnimatorController.h"

#include "Core/Log.h"

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <string>
#include <unordered_map>
#include <vector>


static bool Near(const glm::vec3& a, const glm::vec3& b)
{
	return glm::all(glm::lessThan(glm::abs(a - b), glm::vec3(1e-4f)));
}

static bool Near(const glm::quat& a, const glm::quat& b)
{
	return std::abs(std::abs(glm::dot(a, b)) - 1.0f) < 1e-4f; // q and -q are the same rotation
}

namespace AnimationSelfTest
{
	bool Run()
	{
		auto fail = [](const char* what)
		{
			Log::GetLogger()->error("Animation self-test failed: {0}", what);
			return false;
		};

		// A skeleton: Root, and Bone one meter above it (the bone the skin is bound to, offset identity)
		const std::vector<AnimationSkeleton::SourceNode> nodes = {
			{ "Root", -1, glm::mat4(1.0f) },
			{ "Bone", 0, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f)) },
		};
		const std::unordered_map<std::string, uint32_t> boneMapping = { { "Bone", 0 } };
		const AnimationSkeleton skeleton(nodes, boneMapping, { glm::mat4(1.0f) });
		if (skeleton.GetNodes().size() != 2 || skeleton.FindNode("Bone") != 1 || skeleton.GetNodes()[1].Parent != 0 || skeleton.GetBoneCount() != 1)
		{
			return fail("the skeleton's nodes");
		}
		AnimationPose pose;
		std::vector<glm::mat4> bones;
		skeleton.GetBindPose(pose);
		skeleton.ComputeBoneTransforms(pose, bones);
		if (bones.size() != 1 || !Near(glm::vec3(bones[0][3]), glm::vec3(0.0f, 1.0f, 0.0f)))
		{
			return fail("the bind pose's bone matrix");
		}

		// A clip of one second: the bone moves 2 m along X and 2 m up, and turns 90 degrees around Y; a channel of a node the
		// skeleton doesn't have is left out
		AnimationClip clip;
		clip.SetName("Move");
		clip.SetDuration(1.0f);
		AnimationClip::Channel channel;
		channel.Node = "Bone";
		channel.PositionTimes = { 0.0f, 1.0f };
		channel.Positions = { glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(2.0f, 3.0f, 0.0f) };
		channel.RotationTimes = { 0.0f, 1.0f };
		channel.Rotations = { glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f)) };
		AnimationClip::Channel missing;
		missing.Node = "Tail";
		missing.PositionTimes = { 0.0f };
		missing.Positions = { glm::vec3(5.0f) };
		clip.GetChannels() = { missing, channel };
		const AnimationBinding binding = AnimationBinding::Bind(skeleton, clip);
		if (binding.BoundChannels != 1 || binding.ChannelNodes[0] != -1 || binding.ChannelNodes[1] != 1 || binding.RootChannel != 1)
		{
			return fail("the clip's binding to the skeleton");
		}

		auto sample = [&](float time, bool loop, bool inPlace)
		{
			AnimationPose result;
			skeleton.GetBindPose(result);
			AnimationSampling::SampleClip(clip, binding, time, loop, inPlace, result);
			return result;
		};
		const AnimationPose half = sample(0.5f, false, false);
		if (!half.Animated[1] || half.Animated[0] || !Near(half.Nodes[1].Translation, glm::vec3(1.0f, 2.0f, 0.0f)) ||
			!Near(half.Nodes[1].Rotation, glm::angleAxis(glm::radians(45.0f), glm::vec3(0.0f, 1.0f, 0.0f))))
		{
			return fail("sampling between two keys");
		}
		if (!Near(sample(1.25f, true, false).Nodes[1].Translation, glm::vec3(0.5f, 1.5f, 0.0f)) ||
			!Near(sample(1.25f, false, false).Nodes[1].Translation, glm::vec3(2.0f, 3.0f, 0.0f)))
		{
			return fail("a looped clip wraps, another holds its last key");
		}
		if (!Near(sample(0.5f, false, true).Nodes[1].Translation, glm::vec3(0.0f, 2.0f, 0.0f)))
		{
			return fail("In Place keeps the root across the ground, not its height");
		}

		// Blending: the ends are the poses, half way is half way
		const AnimationPose start = sample(0.0f, false, false), end = sample(1.0f, false, false);
		AnimationPose blended;
		AnimationSampling::BlendPoses(start, end, 0.5f, skeleton, blended);
		if (!Near(blended.Nodes[1].Translation, half.Nodes[1].Translation) || !Near(blended.Nodes[1].Rotation, half.Nodes[1].Rotation))
		{
			return fail("a blend half way");
		}
		AnimationSampling::BlendPoses(start, end, 0.0f, skeleton, blended);
		if (!Near(blended.Nodes[1].Translation, start.Nodes[1].Translation) || !Near(blended.Nodes[1].Rotation, start.Nodes[1].Rotation))
		{
			return fail("a blend at weight 0 is the first pose");
		}
		skeleton.ComputeBoneTransforms(end, bones);
		const glm::mat4 expected = glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 3.0f, 0.0f)) *
			glm::mat4_cast(glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
		for (int c = 0; c < 4; c++)
		{
			if (!Near(glm::vec3(bones[0][c]), glm::vec3(expected[c])))
			{
				return fail("a posed bone's matrix");
			}
		}

		// A layer's mask (a node with everything under it) and a blend over it: the nodes outside keep the pose under it
		std::vector<uint8_t> mask;
		skeleton.GetMask({ "Bone" }, mask);
		if (mask.size() != 2 || mask[0] != 0 || mask[1] != 1)
		{
			return fail("a mask from a node down");
		}
		skeleton.GetMask({}, mask);
		if (mask[0] != 1 || mask[1] != 1)
		{
			return fail("a mask without nodes is all of them");
		}
		skeleton.GetMask({ "Root" }, mask);
		if (mask[0] != 1 || mask[1] != 1)
		{
			return fail("a mask takes the nodes under its node");
		}
		AnimationPose layered = start;
		skeleton.GetMask({ "Bone" }, mask);
		AnimationSampling::BlendPosesMasked(layered, end, 0.5f, mask, skeleton);
		if (!Near(layered.Nodes[1].Translation, half.Nodes[1].Translation) || layered.Animated[0])
		{
			return fail("a layer's blend over its mask");
		}
		AnimationPose bindOnly;
		skeleton.GetBindPose(bindOnly);
		layered = start;
		AnimationSampling::BlendPosesMasked(layered, bindOnly, 1.0f, mask, skeleton);
		if (!Near(layered.Nodes[1].Translation, start.Nodes[1].Translation))
		{
			return fail("a node the layer's clip doesn't key keeps the pose under it");
		}
		{
			// Mesh space: the base turns the root a quarter round; the layer's bone keeps the turn it has in the model in the
			// layer's own pose (its parent not turned there), not its turn from the turned root
			const glm::quat quarter = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));
			const glm::quat aim = glm::angleAxis(glm::radians(30.0f), glm::vec3(1.0f, 0.0f, 0.0f));
			AnimationPose base, upper;
			skeleton.GetBindPose(base);
			skeleton.GetBindPose(upper);
			base.Animated.assign(base.Nodes.size(), 1); // (both keyed, as clips' poses are)
			upper.Animated.assign(upper.Nodes.size(), 1);
			base.Nodes[0].Rotation = quarter * base.Nodes[0].Rotation;
			upper.Nodes[1].Rotation = aim;
			AnimationPose local = base, model = base;
			AnimationSampling::BlendPosesMasked(local, upper, 1.0f, mask, skeleton, false);
			AnimationSampling::BlendPosesMasked(model, upper, 1.0f, mask, skeleton, true);
			const glm::quat inModel = model.Nodes[0].Rotation * model.Nodes[1].Rotation;
			const glm::quat wanted = upper.Nodes[0].Rotation * aim;
			if (!Near(local.Nodes[1].Rotation, aim) || std::abs(glm::dot(inModel, wanted)) < 0.9999f)
			{
				return fail("a mesh space layer keeps its top node's turn in the model");
			}
		}

		{
			// An additive layer: a change (a turn and a move from a reference) put on another pose, whole and half
			const glm::quat turned = glm::angleAxis(glm::radians(50.0f), glm::vec3(0.0f, 1.0f, 0.0f));
			const glm::quat flinch = glm::angleAxis(glm::radians(20.0f), glm::vec3(1.0f, 0.0f, 0.0f));
			AnimationPose reference, change, under;
			skeleton.GetBindPose(reference);
			reference.Animated.assign(reference.Nodes.size(), 1);
			reference.Nodes[1].Rotation = glm::angleAxis(glm::radians(-70.0f), glm::vec3(0.0f, 0.0f, 1.0f));
			change = reference;
			change.Nodes[1].Rotation = reference.Nodes[1].Rotation * flinch;
			change.Nodes[1].Translation += glm::vec3(0.0f, 0.2f, 0.0f);
			under = reference;
			under.Nodes[1].Rotation = turned;
			AnimationSampling::MakeAdditive(change, reference, skeleton);
			AnimationPose whole = under, halfway = under, none = under;
			AnimationSampling::AddPoseMasked(whole, change, 1.0f, mask, skeleton);
			AnimationSampling::AddPoseMasked(halfway, change, 0.5f, mask, skeleton);
			if (!Near(whole.Nodes[1].Rotation, turned * flinch) ||
				!Near(whole.Nodes[1].Translation, under.Nodes[1].Translation + glm::vec3(0.0f, 0.2f, 0.0f)) ||
				!Near(halfway.Nodes[1].Rotation, turned * glm::angleAxis(glm::radians(10.0f), glm::vec3(1.0f, 0.0f, 0.0f))) ||
				!Near(whole.Nodes[0].Rotation, under.Nodes[0].Rotation))
			{
				return fail("an additive layer's change on the pose under it");
			}
			AnimationPose still = reference;
			AnimationSampling::MakeAdditive(still, reference, skeleton);
			AnimationSampling::AddPoseMasked(none, still, 1.0f, mask, skeleton);
			if (!Near(none.Nodes[1].Rotation, turned) || !Near(none.Nodes[1].Translation, under.Nodes[1].Translation))
			{
				return fail("an additive layer at its first frame changes nothing");
			}
		}

		// A node's place in the model (an attachment's bone): its parents' and its own
		if (!Near(glm::vec3(skeleton.GetNodeTransform(AnimationPose(), 1)[3]), glm::vec3(0.0f, 1.0f, 0.0f)) ||
			!Near(glm::vec3(skeleton.GetNodeTransform(end, 1)[3]), glm::vec3(2.0f, 3.0f, 0.0f)))
		{
			return fail("a node's transform in the model");
		}

		// A controller's file: read, written, read again the same
		const char* text =
			"Animator:\n"
			"  Version: 1\n"
			"  Entry: Walk\n"
			"  Parameters:\n"
			"    - {Name: Speed, Type: Float, Default: 0.5}\n"
			"    - {Name: Grounded, Type: Bool, Default: true}\n"
			"    - {Name: Jump, Type: Trigger}\n"
			"  States:\n"
			"    - {Name: Idle, Clip: {File: '', Name: ''}, Speed: 1, Loop: true, InPlace: false}\n"
			"    - {Name: Walk, Clip: {File: '', Name: Walk}, Speed: 0.6, SpeedParameter: Speed, Loop: true, InPlace: true,\n"
			"       Events: [{Name: Footstep, Time: 0.6}, {Name: Footstep, Time: 0.1}]}\n"
			"  Transitions:\n"
			"    - {From: Idle, To: Walk, Fade: 0.2, Conditions: [{Parameter: Speed, Test: Greater, Value: 0.1}]}\n"
			"    - {FromAny: true, To: Idle, Fade: 0.1, ExitTime: 0.9, Conditions: [{Parameter: Jump}, {Parameter: Grounded, Test: False}]}\n"
			"  Layers:\n"
			"    - Name: UpperBody\n"
			"      Mask: [Bone]\n"
			"      Weight: 0.5\n"
			"      WeightParameter: Speed\n"
			"      Additive: true\n"
			"      Entry: Aim\n"
			"      States:\n"
			"        - {Name: Aim, BlendParameter: Speed, Blend: [{File: '', Name: Up, Threshold: 1}, {File: '', Name: Down, Threshold: -1}],\n"
			"           Speed: 1, TimeParameter: Speed, Loop: true, InPlace: false}\n"
			"      Transitions: []\n";
		AnimatorController controller;
		std::string error;
		if (!AnimatorController::FromText(text, "(self-test)", controller, error))
		{
			return fail("a controller's text can't be read");
		}
		if (controller.States.size() != 2 || controller.Parameters.size() != 3 || controller.Transitions.size() != 2 ||
			controller.GetEntryState() != 1 || controller.Parameters[1].Default != 1.0f || controller.States[1].SpeedParameter != "Speed" ||
			!controller.States[1].InPlace || !controller.Transitions[1].FromAny || !controller.Transitions[1].HasExitTime ||
			controller.Transitions[1].Conditions.size() != 2 || controller.Transitions[1].Conditions[1].Test != AnimatorConditionTest::False ||
			controller.Transitions[0].HasExitTime || controller.States[1].Events.size() != 2 || controller.States[1].Events[0].Time != 0.1f)
		{
			return fail("a controller's states, parameters, events and transitions as read");
		}
		if (controller.Layers.size() != 1 || controller.FindLayer("UpperBody") != 0 || controller.Layers[0].Mask.size() != 1 ||
			controller.Layers[0].Weight != 0.5f || controller.Layers[0].WeightParameter != "Speed" || controller.Layers[0].GetEntryState() != 0 ||
			!controller.Layers[0].Additive || controller.Layers[0].MeshSpace ||
			controller.Layers[0].States[0].Blend.size() != 2 || controller.Layers[0].States[0].Blend[0].ClipName != "Down" ||
			controller.Layers[0].States[0].BlendParameter != "Speed" || controller.Layers[0].States[0].TimeParameter != "Speed" ||
			controller.States[1].TimeParameter != "" || controller.GetMachine(0) != &controller.Layers[0] ||
			controller.GetMachine(-1) != &controller || controller.GetMachine(1) != nullptr)
		{
			return fail("a controller's layer and blend state as read (the blend sorted by threshold, its time parameter)");
		}
		const std::string written = controller.ToText();
		AnimatorController again;
		const uint64_t revision = again.Revision;
		if (!AnimatorController::FromText(written, "(self-test)", again, error) || again.ToText() != written)
		{
			return fail("a controller written and read again isn't the same");
		}
		if (again.Revision <= revision)
		{
			return fail("a controller read again counts as a change (its revision)");
		}

		// The events a frame passes: [from, to) in each loop of a looped state, once in a held one, its end included
		std::vector<size_t> passed;
		auto events = [&](const AnimatorState& state, float from, float to)
		{
			AnimatorController::GetPassedEvents(state, from, to, passed);
			std::string names;
			for (size_t e : passed)
			{
				names += std::to_string(e);
			}
			return names;
		};
		AnimatorState walk = controller.States[1]; // events 0 at 0.1, 1 at 0.6
		if (events(walk, 0.0f, 0.1f) != "" || events(walk, 0.0f, 0.11f) != "0" || events(walk, 0.1f, 0.6f) != "0" ||
			events(walk, 0.5f, 1.2f) != "10" || events(walk, 3.9f, 4.65f) != "01" || events(walk, 0.0f, 5.0f) != "01" ||
			events(walk, 0.7f, 0.05f) != "10" || events(walk, 0.2f, 0.2f) != "")
		{
			return fail("the events a looped state's frame passes");
		}
		AnimatorState once = walk;
		once.Loop = false;
		once.Events.push_back({ "End", 1.0f });
		if (events(once, 0.0f, 0.5f) != "0" || events(once, 0.5f, 1.3f) != "12" || events(once, 1.3f, 1.6f) != "" ||
			events(once, 0.95f, 1.0f) != "2")
		{
			return fail("the events a held state's frame passes");
		}

		Log::GetLogger()->info("Animation self-test passed");
		return true;
	}
}
