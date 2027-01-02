#include "SceneSerializer.h"
#include "Assets/AssetFiles.h"

#include "Renderer/MaterialLibrary.h"

#include "Project/AssetRegistry.h"
#include "Project/Project.h"

#include <algorithm>
#include <filesystem>
#include <fstream>


namespace SceneSerializer
{
	static void WriteVec3(YAML::Emitter& out, const char* key, const glm::vec3& v)
	{
		out << YAML::Key << key << YAML::Value << YAML::Flow << YAML::BeginSeq << v.x << v.y << v.z << YAML::EndSeq;
	}

	static void ReadVec3(const YAML::Node& node, glm::vec3& v)
	{
		if (node && node.IsSequence() && node.size() == 3)
		{
			v = glm::vec3(node[0].as<float>(), node[1].as<float>(), node[2].as<float>());
		}
	}

	static void WriteVec2(YAML::Emitter& out, const char* key, const glm::vec2& v)
	{
		out << YAML::Key << key << YAML::Value << YAML::Flow << YAML::BeginSeq << v.x << v.y << YAML::EndSeq;
	}

	static void ReadVec2(const YAML::Node& node, glm::vec2& v)
	{
		if (node && node.IsSequence() && node.size() == 2)
		{
			v = glm::vec2(node[0].as<float>(), node[1].as<float>());
		}
	}

	static void WriteVec4(YAML::Emitter& out, const char* key, const glm::vec4& v)
	{
		out << YAML::Key << key << YAML::Value << YAML::Flow << YAML::BeginSeq << v.x << v.y << v.z << v.w << YAML::EndSeq;
	}

	static void ReadVec4(const YAML::Node& node, glm::vec4& v)
	{
		if (node && node.IsSequence() && node.size() == 4)
		{
			v = glm::vec4(node[0].as<float>(), node[1].as<float>(), node[2].as<float>(), node[3].as<float>());
		}
	}

	template<typename T>
	static void Read(const YAML::Node& node, const char* key, T& value)
	{
		if (node[key])
		{
			value = node[key].as<T>();
		}
	}

	// The water's settings, except its placement (the entity's transform)
	static void WriteWater(YAML::Emitter& out, const WaterSettings& w)
	{
		out << YAML::Key << "Water" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "WaveDirection" << YAML::Value << w.WaveDirection;
		out << YAML::Key << "WaveSpeed" << YAML::Value << w.WaveSpeed;
		out << YAML::Key << "WaveStrength" << YAML::Value << w.WaveStrength;
		out << YAML::Key << "WaveScale1" << YAML::Value << w.WaveScale1;
		out << YAML::Key << "WaveScale2" << YAML::Value << w.WaveScale2;
		out << YAML::Key << "SwellHeight" << YAML::Value << w.SwellHeight;
		out << YAML::Key << "SwellLength" << YAML::Value << w.SwellLength;
		out << YAML::Key << "SwellSteepness" << YAML::Value << w.SwellSteepness;
		out << YAML::Key << "Wireframe" << YAML::Value << w.Wireframe;
		WriteVec3(out, "ScatterColor", w.ScatterColor);
		out << YAML::Key << "Roughness" << YAML::Value << w.Roughness;
		out << YAML::Key << "ReflectionStrength" << YAML::Value << w.ReflectionStrength;
		WriteVec3(out, "Transmittance", w.Transmittance);
		out << YAML::Key << "Clarity" << YAML::Value << w.Clarity;
		out << YAML::Key << "RefractionStrength" << YAML::Value << w.RefractionStrength;
		out << YAML::Key << "EdgeSoftness" << YAML::Value << w.EdgeSoftness;
		out << YAML::Key << "FoamAmount" << YAML::Value << w.FoamAmount;
		out << YAML::Key << "FoamWidth" << YAML::Value << w.FoamWidth;
		out << YAML::Key << "TransparencyFromBelow" << YAML::Value << w.TransparencyFromBelow;
		out << YAML::Key << "PlanarReflection" << YAML::Value << w.PlanarReflection;
		out << YAML::Key << "ReflectionDivisor" << YAML::Value << w.ReflectionDivisor;
		out << YAML::Key << "ReflectionDistortion" << YAML::Value << w.ReflectionDistortion;
		out << YAML::Key << "Caustics" << YAML::Value << w.Caustics;
		out << YAML::Key << "CausticsStrength" << YAML::Value << w.CausticsStrength;
		out << YAML::Key << "CausticsFocus" << YAML::Value << w.CausticsFocus;
		out << YAML::Key << "CausticsArea" << YAML::Value << w.CausticsArea;
		out << YAML::EndMap;
	}

	static void ReadWater(const YAML::Node& node, WaterSettings& w)
	{
		Read(node, "WaveDirection", w.WaveDirection);
		Read(node, "WaveSpeed", w.WaveSpeed);
		Read(node, "WaveStrength", w.WaveStrength);
		Read(node, "WaveScale1", w.WaveScale1);
		Read(node, "WaveScale2", w.WaveScale2);
		Read(node, "SwellHeight", w.SwellHeight);
		Read(node, "SwellLength", w.SwellLength);
		Read(node, "SwellSteepness", w.SwellSteepness);
		Read(node, "Wireframe", w.Wireframe);
		ReadVec3(node["ScatterColor"], w.ScatterColor);
		Read(node, "Roughness", w.Roughness);
		Read(node, "ReflectionStrength", w.ReflectionStrength);
		ReadVec3(node["Transmittance"], w.Transmittance);
		Read(node, "Clarity", w.Clarity);
		Read(node, "RefractionStrength", w.RefractionStrength);
		Read(node, "EdgeSoftness", w.EdgeSoftness);
		Read(node, "FoamAmount", w.FoamAmount);
		Read(node, "FoamWidth", w.FoamWidth);
		Read(node, "TransparencyFromBelow", w.TransparencyFromBelow);
		Read(node, "PlanarReflection", w.PlanarReflection);
		Read(node, "ReflectionDivisor", w.ReflectionDivisor);
		Read(node, "ReflectionDistortion", w.ReflectionDistortion);
		Read(node, "Caustics", w.Caustics);
		Read(node, "CausticsStrength", w.CausticsStrength);
		Read(node, "CausticsFocus", w.CausticsFocus);
		Read(node, "CausticsArea", w.CausticsArea);
	}

	// A script's fields, each with its type, so they are read back as they were without the game's assembly:
	//   Fields:
	//     Speed: {Float: 4}
	//     Camera: {Entity: 4797481855757227527}
	//     Around: {Enum: Y}
	//     Effect: {Prefab: Assets/Prefabs/Sparkle.mprefab, PrefabID: 5120958813940177203}
	static void WriteScript(YAML::Emitter& out, const ScriptComponent& script)
	{
		out << YAML::Key << "Script" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "Class" << YAML::Value << script.ClassName;
		if (!script.Fields.empty())
		{
			out << YAML::Key << "Fields" << YAML::Value << YAML::BeginMap;
			for (const ScriptComponent::Field& field : script.Fields)
			{
				const ScriptFieldValue& v = field.Value;
				out << YAML::Key << field.Name << YAML::Value << YAML::Flow << YAML::BeginMap << YAML::Key << ScriptFieldValue::GetTypeName(v.Type) << YAML::Value;
				switch (v.Type)
				{
				case ScriptFieldType::Bool:    out << (v.Integer != 0); break;
				case ScriptFieldType::Int:     out << v.Integer; break;
				case ScriptFieldType::Float:   out << float(v.Number); break;
				case ScriptFieldType::Double:  out << v.Number; break;
				case ScriptFieldType::Vector2: out << YAML::Flow << YAML::BeginSeq << v.Vector.x << v.Vector.y << YAML::EndSeq; break;
				case ScriptFieldType::Vector3: out << YAML::Flow << YAML::BeginSeq << v.Vector.x << v.Vector.y << v.Vector.z << YAML::EndSeq; break;
				case ScriptFieldType::Vector4: out << YAML::Flow << YAML::BeginSeq << v.Vector.x << v.Vector.y << v.Vector.z << v.Vector.w << YAML::EndSeq; break;
				case ScriptFieldType::Entity:  out << v.Entity; break;
				case ScriptFieldType::String:
				case ScriptFieldType::Enum:    out << v.Text; break;
				case ScriptFieldType::Prefab:
				{
					// An asset reference (AssetReference), v.Text being the path as stored
					const AssetID id = AssetReference::GetTextMode() == AssetReference::TextMode::Legacy ? 0 : AssetRegistry::GetID(ProjectPaths::Resolve(v.Text));
					if (id != 0 && AssetReference::GetTextMode() == AssetReference::TextMode::Stable)
					{
						out << id;
						break;
					}
					out << v.Text;
					if (id != 0)
					{
						out << YAML::Key << "PrefabID" << YAML::Value << id;
					}
					break;
				}
				}
				out << YAML::EndMap;
			}
			out << YAML::EndMap;
		}
		out << YAML::EndMap;
	}

	static void ReadScript(const YAML::Node& node, ScriptComponent& script)
	{
		script.ClassName = node["Class"].as<std::string>("");
		const YAML::Node fields = node["Fields"];
		if (!fields || !fields.IsMap())
		{
			return;
		}
		for (const auto& entry : fields)
		{
			const YAML::Node typed = entry.second;
			ScriptFieldValue v;
			if (!typed.IsMap() || typed.size() == 0 || !ScriptFieldValue::ParseTypeName(typed.begin()->first.as<std::string>(), v.Type))
			{
				continue; // not a field this version knows
			}
			const YAML::Node value = typed.begin()->second;
			const size_t components = v.Type == ScriptFieldType::Vector2 ? 2 : v.Type == ScriptFieldType::Vector3 ? 3 : 4;
			switch (v.Type)
			{
			case ScriptFieldType::Bool:   v.Integer = value.as<bool>(false) ? 1 : 0; break;
			case ScriptFieldType::Int:    v.Integer = value.as<int64_t>(0); break;
			case ScriptFieldType::Float:
			case ScriptFieldType::Double: v.Number = value.as<double>(0.0); break;
			case ScriptFieldType::Vector2:
			case ScriptFieldType::Vector3:
			case ScriptFieldType::Vector4:
				for (size_t i = 0; value.IsSequence() && i < components && i < value.size(); i++)
				{
					v.Vector[int(i)] = value[i].as<float>(0.0f);
				}
				break;
			case ScriptFieldType::Entity: v.Entity = value.as<uint64_t>(0); break;
			case ScriptFieldType::String:
			case ScriptFieldType::Enum:   v.Text = value.as<std::string>(""); break;
			case ScriptFieldType::Prefab:
			{
				const std::string found = typed["PrefabID"] ? AssetRegistry::FindPath(typed["PrefabID"].as<AssetID>(0)) : std::string();
				v.Text = !found.empty() ? ProjectPaths::ToStored(found) : value.as<std::string>("");
				break;
			}
			}
			script.Fields.push_back({ entry.first.as<std::string>(), v });
		}
	}

	static void WriteEntity(YAML::Emitter& out, Scene& scene, EntityID entity)
	{
		out << YAML::BeginMap;
		out << YAML::Key << "ID" << YAML::Value << entity;
		out << YAML::Key << "Name" << YAML::Value << scene.Get<NameComponent>(entity).Name;
		out << YAML::Key << "Parent" << YAML::Value << scene.GetParent(entity);
		if (const TagComponent* tags = scene.TryGet<TagComponent>(entity); tags && !tags->Tags.empty())
		{
			out << YAML::Key << "Tags" << YAML::Value << YAML::Flow << tags->Tags;
		}

		const TransformComponent& transform = scene.Get<TransformComponent>(entity);
		out << YAML::Key << "Transform" << YAML::Value << YAML::BeginMap;
		WriteVec3(out, "Translation", transform.Translation);
		WriteVec3(out, "Rotation", transform.Rotation);
		WriteVec3(out, "Scale", transform.Scale);
		out << YAML::EndMap;

		if (const ModelComponent* model = scene.TryGet<ModelComponent>(entity))
		{
			out << YAML::Key << "Model" << YAML::Value << YAML::BeginMap;
			AssetReference::Write(out, "File", model->FilePath);
			if (model->HiddenInMainView)
			{
				out << YAML::Key << "HiddenInMainView" << YAML::Value << true;
			}
			if (model->ViewModel)
			{
				out << YAML::Key << "ViewModel" << YAML::Value << true;
			}
			if (!model->Visible)
			{
				out << YAML::Key << "Visible" << YAML::Value << false;
			}
			if (!model->CastShadows)
			{
				out << YAML::Key << "CastShadows" << YAML::Value << false;
			}
			out << YAML::EndMap;
		}
		if (const MeshPartComponent* part = scene.TryGet<MeshPartComponent>(entity))
		{
			out << YAML::Key << "MeshPart" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "SourceMeshIndex" << YAML::Value << part->SourceMeshIndex;
			if (part->Material)
			{
				out << YAML::Key << "Material" << YAML::Value << YAML::BeginMap;
				out << YAML::Key << "ID" << YAML::Value << part->Material->GetID();
				if (AssetReference::GetTextMode() != AssetReference::TextMode::Stable) // its ID, just written, says what it is
				{
					out << YAML::Key << "File" << YAML::Value << ProjectPaths::ToStored(part->Material->GetFilePath());
				}
				out << YAML::Key << "Name" << YAML::Value << part->Material->GetName(); // for people reading the file
				out << YAML::EndMap;
			}
			out << YAML::EndMap;
		}
		if (const SunComponent* sun = scene.TryGet<SunComponent>(entity))
		{
			out << YAML::Key << "Sun" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Enabled" << YAML::Value << sun->Enabled;
			WriteVec3(out, "Color", sun->Color);
			out << YAML::Key << "Intensity" << YAML::Value << sun->Intensity;
			out << YAML::Key << "FollowEnvironmentRotation" << YAML::Value << sun->FollowEnvironmentRotation;
			out << YAML::Key << "CastShadows" << YAML::Value << sun->CastShadows;
			out << YAML::Key << "IconPlaced" << YAML::Value << sun->IconPlaced;
			out << YAML::EndMap;
		}
		if (const PointLightComponent* light = scene.TryGet<PointLightComponent>(entity))
		{
			out << YAML::Key << "PointLight" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Enabled" << YAML::Value << light->Enabled;
			WriteVec3(out, "Color", light->Color);
			out << YAML::Key << "Intensity" << YAML::Value << light->Intensity;
			out << YAML::Key << "Range" << YAML::Value << light->Range;
			out << YAML::Key << "CastShadows" << YAML::Value << light->CastShadows;
			if (light->Bounded) // saved only when on
			{
				out << YAML::Key << "Bounds" << YAML::Value << YAML::BeginMap;
				WriteVec3(out, "Min", light->BoundsMin);
				WriteVec3(out, "Max", light->BoundsMax);
				out << YAML::EndMap;
			}
			out << YAML::EndMap;
		}
		if (const SpotLightComponent* light = scene.TryGet<SpotLightComponent>(entity))
		{
			out << YAML::Key << "SpotLight" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Enabled" << YAML::Value << light->Enabled;
			WriteVec3(out, "Color", light->Color);
			out << YAML::Key << "Intensity" << YAML::Value << light->Intensity;
			out << YAML::Key << "Range" << YAML::Value << light->Range;
			out << YAML::Key << "InnerAngle" << YAML::Value << light->InnerAngle;
			out << YAML::Key << "OuterAngle" << YAML::Value << light->OuterAngle;
			if (light->Softness > 0.0f)
			{
				out << YAML::Key << "Softness" << YAML::Value << light->Softness;
			}
			if (light->NearDistance > 0.0f)
			{
				out << YAML::Key << "NearDistance" << YAML::Value << light->NearDistance;
			}
			out << YAML::Key << "CastShadows" << YAML::Value << light->CastShadows;
			out << YAML::EndMap;
		}
		if (const ParticleEmitterComponent* emitter = scene.TryGet<ParticleEmitterComponent>(entity))
		{
			const ParticleEmitterSettings& p = emitter->Settings;
			out << YAML::Key << "ParticleEmitter" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Emitting" << YAML::Value << p.Emitting;
			out << YAML::Key << "Rate" << YAML::Value << p.Rate;
			out << YAML::Key << "RatePerMeter" << YAML::Value << p.RatePerMeter;
			out << YAML::Key << "MaxParticles" << YAML::Value << p.MaxParticles;
			out << YAML::Key << "Lifetime" << YAML::Value << YAML::Flow << YAML::BeginSeq << p.LifetimeMin << p.LifetimeMax << YAML::EndSeq;
			out << YAML::Key << "Speed" << YAML::Value << YAML::Flow << YAML::BeginSeq << p.SpeedMin << p.SpeedMax << YAML::EndSeq;
			out << YAML::Key << "ConeAngle" << YAML::Value << p.ConeAngle;
			out << YAML::Key << "StartRadius" << YAML::Value << p.StartRadius;
			out << YAML::Key << "InheritVelocity" << YAML::Value << p.InheritVelocity;
			WriteVec3(out, "Acceleration", p.Acceleration);
			out << YAML::Key << "Drag" << YAML::Value << p.Drag;
			out << YAML::Key << "Size" << YAML::Value << YAML::Flow << YAML::BeginSeq << p.SizeStart << p.SizeEnd << YAML::EndSeq;
			WriteVec4(out, "ColorStart", p.ColorStart);
			WriteVec4(out, "ColorEnd", p.ColorEnd);
			out << YAML::Key << "SpinSpeed" << YAML::Value << p.SpinSpeed;
			AssetReference::Write(out, "Texture", p.Texture);
			out << YAML::Key << "Blend" << YAML::Value << ParticleEmitterSettings::GetBlendName(p.Blend);
			out << YAML::Key << "Lit" << YAML::Value << p.Lit;
			out << YAML::Key << "SoftDistance" << YAML::Value << p.SoftDistance;
			if (p.Stretch > 0.0f)
			{
				out << YAML::Key << "Stretch" << YAML::Value << p.Stretch;
			}
			if (p.ViewModel)
			{
				out << YAML::Key << "ViewModel" << YAML::Value << p.ViewModel;
			}
			out << YAML::EndMap;
		}
		if (const DecalComponent* decal = scene.TryGet<DecalComponent>(entity))
		{
			// Its box is the entity's transform
			out << YAML::Key << "Decal" << YAML::Value << YAML::BeginMap;
			AssetReference::Write(out, "Texture", decal->Settings.Texture);
			WriteVec4(out, "Color", decal->Settings.Color);
			if (decal->Settings.Blend != DecalSettings::BlendMode::Darken)
			{
				out << YAML::Key << "Blend" << YAML::Value << DecalSettings::GetBlendName(decal->Settings.Blend);
			}
			out << YAML::EndMap;
		}
		if (const TrailComponent* trail = scene.TryGet<TrailComponent>(entity))
		{
			// The settings only: the points belong to the running scene
			const TrailSettings& p = trail->Settings;
			out << YAML::Key << "Trail" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Emitting" << YAML::Value << p.Emitting;
			out << YAML::Key << "Width" << YAML::Value << p.Width;
			out << YAML::Key << "MinDistance" << YAML::Value << p.MinDistance;
			out << YAML::Key << "MaxPoints" << YAML::Value << p.MaxPoints;
			out << YAML::Key << "Lifetime" << YAML::Value << p.Lifetime;
			WriteVec4(out, "Color", p.Color);
			AssetReference::Write(out, "Texture", p.Texture);
			out << YAML::Key << "TileLength" << YAML::Value << p.TileLength;
			out << YAML::EndMap;
		}
		if (const CameraComponent* camera = scene.TryGet<CameraComponent>(entity))
		{
			// Its placement is the entity's transform
			out << YAML::Key << "Camera" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Primary" << YAML::Value << camera->Primary;
			out << YAML::Key << "FieldOfView" << YAML::Value << camera->FieldOfView;
			out << YAML::Key << "NearClip" << YAML::Value << camera->NearClip;
			out << YAML::Key << "FarClip" << YAML::Value << camera->FarClip;
			if (camera->ViewModelFieldOfView != CameraComponent().ViewModelFieldOfView)
			{
				out << YAML::Key << "ViewModelFieldOfView" << YAML::Value << camera->ViewModelFieldOfView;
			}
			if (camera->NormalFieldOfView > 0.0f)
			{
				out << YAML::Key << "NormalFieldOfView" << YAML::Value << camera->NormalFieldOfView;
			}
			if (!camera->Target.empty())
			{
				AssetReference::Write(out, "Target", camera->Target);
				out << YAML::Key << "DrawEvery" << YAML::Value << camera->DrawEvery;
				out << YAML::Key << "Enabled" << YAML::Value << camera->Enabled;
				if (!camera->Shadows)
				{
					out << YAML::Key << "Shadows" << YAML::Value << camera->Shadows;
				}
				if (!camera->CutTerrain)
				{
					out << YAML::Key << "CutTerrain" << YAML::Value << camera->CutTerrain;
				}
				if (!camera->Haze)
				{
					out << YAML::Key << "Haze" << YAML::Value << camera->Haze;
				}
				if (camera->Antialiasing != AntialiasingMode::Off)
				{
					out << YAML::Key << "Antialiasing" << YAML::Value << GetAntialiasingModeName(camera->Antialiasing);
				}
			}
			out << YAML::EndMap;
		}
		if (const InputTestComponent* test = scene.TryGet<InputTestComponent>(entity))
		{
			out << YAML::Key << "InputTest" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Speed" << YAML::Value << test->Speed;
			out << YAML::Key << "JumpSpeed" << YAML::Value << test->JumpSpeed;
			out << YAML::Key << "Gravity" << YAML::Value << test->Gravity;
			out << YAML::Key << "TurnSpeed" << YAML::Value << test->TurnSpeed;
			out << YAML::Key << "CaptureMouse" << YAML::Value << test->CaptureMouse;
			out << YAML::EndMap;
		}
		if (const ColliderComponent* collider = scene.TryGet<ColliderComponent>(entity))
		{
			out << YAML::Key << "Collider" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Shape" << YAML::Value << ColliderComponent::GetShapeName(collider->Type);
			WriteVec3(out, "Offset", collider->Offset);
			WriteVec3(out, "HalfExtents", collider->HalfExtents);
			out << YAML::Key << "Radius" << YAML::Value << collider->Radius;
			out << YAML::Key << "HalfHeight" << YAML::Value << collider->HalfHeight;
			out << YAML::Key << "Friction" << YAML::Value << collider->Friction;
			out << YAML::Key << "Restitution" << YAML::Value << collider->Restitution;
			out << YAML::Key << "IsTrigger" << YAML::Value << collider->IsTrigger;
			if (collider->NotWalkable)
			{
				out << YAML::Key << "NotWalkable" << YAML::Value << true;
			}
			out << YAML::EndMap;
		}
		if (const RigidBodyComponent* body = scene.TryGet<RigidBodyComponent>(entity))
		{
			out << YAML::Key << "RigidBody" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Type" << YAML::Value << RigidBodyComponent::GetTypeName(body->Type);
			out << YAML::Key << "Mass" << YAML::Value << body->Mass;
			out << YAML::Key << "LinearDamping" << YAML::Value << body->LinearDamping;
			out << YAML::Key << "AngularDamping" << YAML::Value << body->AngularDamping;
			out << YAML::Key << "GravityFactor" << YAML::Value << body->GravityFactor;
			out << YAML::Key << "LockRotation" << YAML::Value << YAML::Flow << YAML::BeginSeq << body->LockRotationX << body->LockRotationY
				<< body->LockRotationZ << YAML::EndSeq;
			out << YAML::Key << "ContinuousCollision" << YAML::Value << body->ContinuousCollision;
			out << YAML::EndMap;
		}
		if (const CharacterControllerComponent* character = scene.TryGet<CharacterControllerComponent>(entity))
		{
			out << YAML::Key << "CharacterController" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Height" << YAML::Value << character->Height;
			out << YAML::Key << "Radius" << YAML::Value << character->Radius;
			WriteVec3(out, "Offset", character->Offset);
			out << YAML::Key << "MaxSlopeDegrees" << YAML::Value << character->MaxSlopeDegrees;
			out << YAML::Key << "StepHeight" << YAML::Value << character->StepHeight;
			out << YAML::Key << "Mass" << YAML::Value << character->Mass;
			out << YAML::Key << "PushStrength" << YAML::Value << character->PushStrength;
			out << YAML::EndMap;
		}
		if (const NavAgentComponent* agent = scene.TryGet<NavAgentComponent>(entity))
		{
			out << YAML::Key << "NavAgent" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Speed" << YAML::Value << agent->Speed;
			out << YAML::Key << "Acceleration" << YAML::Value << agent->Acceleration;
			out << YAML::Key << "StoppingDistance" << YAML::Value << agent->StoppingDistance;
			out << YAML::Key << "Avoidance" << YAML::Value << NavAgentComponent::GetAvoidanceName(agent->Avoidance);
			if (!agent->TakesLinks) // saved only when off
			{
				out << YAML::Key << "TakesLinks" << YAML::Value << false;
			}
			out << YAML::EndMap;
		}
		if (const VehicleComponent* vehicle = scene.TryGet<VehicleComponent>(entity))
		{
			out << YAML::Key << "Vehicle" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Controls" << YAML::Value << VehicleComponent::GetControlName(vehicle->Controls);
			out << YAML::Key << "EngineTorque" << YAML::Value << vehicle->EngineTorque;
			out << YAML::Key << "MaxRpm" << YAML::Value << vehicle->MaxRpm;
			out << YAML::Key << "MaxSteerAngle" << YAML::Value << vehicle->MaxSteerAngle;
			out << YAML::Key << "BrakeTorque" << YAML::Value << vehicle->BrakeTorque;
			out << YAML::Key << "HandbrakeTorque" << YAML::Value << vehicle->HandbrakeTorque;
			out << YAML::Key << "SuspensionTravel" << YAML::Value << vehicle->SuspensionTravel;
			out << YAML::Key << "SuspensionFrequency" << YAML::Value << vehicle->SuspensionFrequency;
			out << YAML::Key << "SuspensionDamping" << YAML::Value << vehicle->SuspensionDamping;
			out << YAML::Key << "AntiRollBars" << YAML::Value << vehicle->AntiRollBars;
			out << YAML::Key << "MaxTilt" << YAML::Value << vehicle->MaxTilt;
			WriteVec3(out, "CenterOfMassOffset", vehicle->CenterOfMassOffset);
			out << YAML::Key << "FrontGrip" << YAML::Value << vehicle->FrontGrip;
			out << YAML::Key << "RearGrip" << YAML::Value << vehicle->RearGrip;
			out << YAML::Key << "TopSpeed" << YAML::Value << vehicle->TopSpeed;
			out << YAML::Key << "ShiftTime" << YAML::Value << vehicle->ShiftTime;
			out << YAML::Key << "ShiftUpRpm" << YAML::Value << vehicle->ShiftUpRpm;
			out << YAML::Key << "ShiftDownRpm" << YAML::Value << vehicle->ShiftDownRpm;
			out << YAML::Key << "EngineBraking" << YAML::Value << vehicle->EngineBraking;
			out << YAML::Key << "OverRevRpm" << YAML::Value << vehicle->OverRevRpm;
			if (!vehicle->GearRatios.empty())
			{
				out << YAML::Key << "GearRatios" << YAML::Value << YAML::Flow << vehicle->GearRatios;
			}
			out << YAML::Key << "Wheels" << YAML::Value << YAML::BeginSeq;
			for (const VehicleComponent::Wheel& wheel : vehicle->Wheels)
			{
				out << YAML::BeginMap;
				out << YAML::Key << "Entity" << YAML::Value << wheel.Entity;
				WriteVec3(out, "Position", wheel.Position);
				out << YAML::Key << "Radius" << YAML::Value << wheel.Radius;
				out << YAML::Key << "Width" << YAML::Value << wheel.Width;
				out << YAML::Key << "Steers" << YAML::Value << wheel.Steers;
				out << YAML::Key << "Driven" << YAML::Value << wheel.Driven;
				out << YAML::Key << "Handbrake" << YAML::Value << wheel.Handbrake;
				out << YAML::EndMap;
			}
			out << YAML::EndSeq;
			out << YAML::EndMap;
		}
		if (const ScriptComponent* script = scene.TryGet<ScriptComponent>(entity))
		{
			WriteScript(out, *script);
		}
		if (const AudioSourceComponent* source = scene.TryGet<AudioSourceComponent>(entity))
		{
			out << YAML::Key << "AudioSource" << YAML::Value << YAML::BeginMap;
			AssetReference::Write(out, "Clip", source->Clip);
			out << YAML::Key << "Bus" << YAML::Value << GetAudioBusName(source->Bus);
			out << YAML::Key << "Volume" << YAML::Value << source->Volume;
			out << YAML::Key << "Pitch" << YAML::Value << source->Pitch;
			out << YAML::Key << "Loop" << YAML::Value << source->Loop;
			out << YAML::Key << "PlayOnStart" << YAML::Value << source->PlayOnStart;
			out << YAML::Key << "Stream" << YAML::Value << source->Stream;
			out << YAML::Key << "Spatial" << YAML::Value << source->Spatial;
			out << YAML::Key << "MinDistance" << YAML::Value << source->MinDistance;
			out << YAML::Key << "MaxDistance" << YAML::Value << source->MaxDistance;
			out << YAML::EndMap;
		}
		if (const AudioListenerComponent* listener = scene.TryGet<AudioListenerComponent>(entity))
		{
			out << YAML::Key << "AudioListener" << YAML::Value << YAML::Flow << YAML::BeginMap;
			out << YAML::Key << "Active" << YAML::Value << listener->Active;
			if (listener->Occlusion != 0.0f || listener->Reverb != 0.0f)
			{
				out << YAML::Key << "Occlusion" << YAML::Value << listener->Occlusion;
				out << YAML::Key << "Reverb" << YAML::Value << listener->Reverb;
			}
			out << YAML::EndMap;
		}
		if (const AnimatorComponent* animator = scene.TryGet<AnimatorComponent>(entity))
		{
			out << YAML::Key << "Animator" << YAML::Value << YAML::Flow << YAML::BeginMap;
			AssetReference::Write(out, "Controller", animator->Controller);
			out << YAML::EndMap;
		}
		if (const BoneAttachmentComponent* attachment = scene.TryGet<BoneAttachmentComponent>(entity))
		{
			out << YAML::Key << "BoneAttachment" << YAML::Value << YAML::Flow << YAML::BeginMap;
			out << YAML::Key << "Bone" << YAML::Value << attachment->Bone;
			out << YAML::EndMap;
		}
		if (const PrefabComponent* prefab = scene.TryGet<PrefabComponent>(entity))
		{
			out << YAML::Key << "Prefab" << YAML::Value << YAML::Flow << YAML::BeginMap;
			AssetReference::Write(out, "File", prefab->File);
			out << YAML::Key << "PrefabHash" << YAML::Value << prefab->PrefabHash;
			out << YAML::Key << "InstanceHash" << YAML::Value << prefab->InstanceHash;
			if (AssetReference::GetTextMode() != AssetReference::TextMode::Legacy)
			{
				out << YAML::Key << "HashVersion" << YAML::Value << prefab->HashVersion;
			}
			out << YAML::EndMap;
		}
		if (const UICanvasComponent* canvas = scene.TryGet<UICanvasComponent>(entity))
		{
			out << YAML::Key << "UICanvas" << YAML::Value << YAML::Flow << YAML::BeginMap;
			WriteVec2(out, "ReferenceResolution", canvas->ReferenceResolution);
			out << YAML::Key << "MatchWidthOrHeight" << YAML::Value << canvas->MatchWidthOrHeight;
			out << YAML::Key << "SortOrder" << YAML::Value << canvas->SortOrder;
			out << YAML::EndMap;
		}
		if (const UIRectComponent* rect = scene.TryGet<UIRectComponent>(entity))
		{
			out << YAML::Key << "UIRect" << YAML::Value << YAML::Flow << YAML::BeginMap;
			WriteVec2(out, "AnchorMin", rect->AnchorMin);
			WriteVec2(out, "AnchorMax", rect->AnchorMax);
			WriteVec2(out, "Pivot", rect->Pivot);
			WriteVec2(out, "Position", rect->Position);
			WriteVec2(out, "Size", rect->Size);
			if (rect->Rotation != 0.0f)
			{
				out << YAML::Key << "Rotation" << YAML::Value << rect->Rotation;
			}
			out << YAML::Key << "Visible" << YAML::Value << rect->Visible;
			out << YAML::EndMap;
		}
		if (const UITextComponent* text = scene.TryGet<UITextComponent>(entity))
		{
			out << YAML::Key << "UIText" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Text" << YAML::Value << text->Text;
			AssetReference::Write(out, "Font", text->Font);
			out << YAML::Key << "Size" << YAML::Value << text->Size;
			WriteVec4(out, "Color", text->Color);
			out << YAML::Key << "Align" << YAML::Value << UITextComponent::GetAlignName(text->Align);
			out << YAML::Key << "VerticalAlign" << YAML::Value << UITextComponent::GetVerticalAlignName(text->VerticalAlign);
			out << YAML::Key << "Wrap" << YAML::Value << text->Wrap;
			out << YAML::Key << "LineSpacing" << YAML::Value << text->LineSpacing;
			if (text->OutlineWidth > 0.0f)
			{
				out << YAML::Key << "OutlineWidth" << YAML::Value << text->OutlineWidth;
				WriteVec4(out, "OutlineColor", text->OutlineColor);
			}
			if (text->ShadowColor.a > 0.0f)
			{
				WriteVec2(out, "ShadowOffset", text->ShadowOffset);
				out << YAML::Key << "ShadowSoftness" << YAML::Value << text->ShadowSoftness;
				WriteVec4(out, "ShadowColor", text->ShadowColor);
			}
			out << YAML::EndMap;
		}
		if (const UIImageComponent* image = scene.TryGet<UIImageComponent>(entity))
		{
			out << YAML::Key << "UIImage" << YAML::Value << YAML::Flow << YAML::BeginMap;
			AssetReference::Write(out, "Texture", image->Texture);
			WriteVec4(out, "Color", image->Color);
			out << YAML::EndMap;
		}
		if (const UIButtonComponent* button = scene.TryGet<UIButtonComponent>(entity))
		{
			out << YAML::Key << "UIButton" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Interactable" << YAML::Value << button->Interactable;
			WriteVec4(out, "Normal", button->Normal);
			WriteVec4(out, "Highlighted", button->Highlighted);
			WriteVec4(out, "Pressed", button->Pressed);
			WriteVec4(out, "Disabled", button->Disabled);
			out << YAML::Key << "FadeDuration" << YAML::Value << button->FadeDuration;
			out << YAML::Key << "OnClick" << YAML::Value << YAML::Flow << YAML::BeginMap;
			out << YAML::Key << "Target" << YAML::Value << button->OnClickTarget;
			out << YAML::Key << "Method" << YAML::Value << button->OnClickMethod;
			out << YAML::EndMap;
			out << YAML::EndMap;
		}
		if (const UISliderComponent* slider = scene.TryGet<UISliderComponent>(entity))
		{
			out << YAML::Key << "UISlider" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Value" << YAML::Value << slider->Value;
			out << YAML::Key << "Min" << YAML::Value << slider->Min;
			out << YAML::Key << "Max" << YAML::Value << slider->Max;
			out << YAML::Key << "WholeNumbers" << YAML::Value << slider->WholeNumbers;
			out << YAML::Key << "Step" << YAML::Value << slider->Step;
			out << YAML::Key << "Interactable" << YAML::Value << slider->Interactable;
			WriteVec4(out, "FillColor", slider->FillColor);
			WriteVec4(out, "HandleColor", slider->HandleColor);
			WriteVec2(out, "HandleSize", slider->HandleSize);
			WriteVec4(out, "Normal", slider->Normal);
			WriteVec4(out, "Highlighted", slider->Highlighted);
			WriteVec4(out, "Pressed", slider->Pressed);
			WriteVec4(out, "Disabled", slider->Disabled);
			out << YAML::Key << "FadeDuration" << YAML::Value << slider->FadeDuration;
			out << YAML::Key << "OnValueChanged" << YAML::Value << YAML::Flow << YAML::BeginMap;
			out << YAML::Key << "Target" << YAML::Value << slider->OnValueChangedTarget;
			out << YAML::Key << "Method" << YAML::Value << slider->OnValueChangedMethod;
			out << YAML::EndMap;
			out << YAML::EndMap;
		}
		if (const UIDropdownComponent* dropdown = scene.TryGet<UIDropdownComponent>(entity))
		{
			out << YAML::Key << "UIDropdown" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Options" << YAML::Value << YAML::Flow << dropdown->Options;
			out << YAML::Key << "Value" << YAML::Value << dropdown->Constrain(dropdown->Value);
			out << YAML::Key << "Interactable" << YAML::Value << dropdown->Interactable;
			WriteVec4(out, "ListColor", dropdown->ListColor);
			WriteVec4(out, "ItemHighlight", dropdown->ItemHighlight);
			WriteVec4(out, "Normal", dropdown->Normal);
			WriteVec4(out, "Highlighted", dropdown->Highlighted);
			WriteVec4(out, "Pressed", dropdown->Pressed);
			WriteVec4(out, "Disabled", dropdown->Disabled);
			out << YAML::Key << "FadeDuration" << YAML::Value << dropdown->FadeDuration;
			out << YAML::Key << "OnValueChanged" << YAML::Value << YAML::Flow << YAML::BeginMap;
			out << YAML::Key << "Target" << YAML::Value << dropdown->OnValueChangedTarget;
			out << YAML::Key << "Method" << YAML::Value << dropdown->OnValueChangedMethod;
			out << YAML::EndMap;
			out << YAML::EndMap;
		}
		if (const UITouchControlComponent* touch = scene.TryGet<UITouchControlComponent>(entity))
		{
			out << YAML::Key << "UITouchControl" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Kind" << YAML::Value << UITouchControlComponent::GetKindName(touch->Kind);
			out << YAML::Key << "Control" << YAML::Value << touch->Control;
			if (!touch->DragControl.empty())
			{
				out << YAML::Key << "DragControl" << YAML::Value << touch->DragControl;
			}
			out << YAML::Key << "Radius" << YAML::Value << touch->Radius;
			WriteVec4(out, "Color", touch->Color);
			WriteVec4(out, "Pressed", touch->Pressed);
			out << YAML::EndMap;
		}
		if (const WaterComponent* water = scene.TryGet<WaterComponent>(entity))
		{
			WriteWater(out, water->Settings);
		}
		if (const TerrainComponent* terrain = scene.TryGet<TerrainComponent>(entity))
		{
			// The settings only: the heights and the chunks are made from them when the scene opens
			const TerrainSettings& t = terrain->Settings;
			out << YAML::Key << "Terrain" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Seed" << YAML::Value << t.Seed;
			out << YAML::Key << "Size" << YAML::Value << t.Size;
			out << YAML::Key << "Height" << YAML::Value << t.Height;
			out << YAML::Key << "FeatureSize" << YAML::Value << t.FeatureSize;
			out << YAML::Key << "Octaves" << YAML::Value << t.Octaves;
			out << YAML::Key << "Roughness" << YAML::Value << t.Roughness;
			out << YAML::Key << "Ridges" << YAML::Value << t.Ridges;
			if (!t.HeightMap.empty())
			{
				AssetReference::Write(out, "HeightMap", t.HeightMap);
				out << YAML::Key << "HeightMapHeight" << YAML::Value << t.HeightMapHeight;
			}
			out << YAML::Key << "Valleys" << YAML::Value << t.Valleys;
			out << YAML::Key << "RimHeight" << YAML::Value << t.RimHeight;
			out << YAML::Key << "RimWidth" << YAML::Value << t.RimWidth;
			WriteVec2(out, "FlatCenter", t.FlatCenter);
			out << YAML::Key << "FlatRadius" << YAML::Value << t.FlatRadius;
			out << YAML::Key << "FlatBlend" << YAML::Value << t.FlatBlend;
			out << YAML::Key << "Spacing" << YAML::Value << t.Spacing;
			out << YAML::Key << "MaxVertices" << YAML::Value << t.MaxVertices;
			out << YAML::Key << "SandHeight" << YAML::Value << t.SandHeight;
			out << YAML::Key << "RockSlope" << YAML::Value << t.RockSlope;
			out << YAML::Key << "RockHeight" << YAML::Value << t.RockHeight;
			out << YAML::Key << "Friction" << YAML::Value << t.Friction;
			out << YAML::Key << "LodTolerance" << YAML::Value << t.LodTolerance;
			// What it follows (a road), and how: only for a terrain with guides
			if (!terrain->Guides.empty())
			{
				out << YAML::Key << "Guides" << YAML::Value << YAML::Flow << YAML::BeginSeq;
				for (EntityID guide : terrain->Guides)
				{
					out << guide;
				}
				out << YAML::EndSeq;
				out << YAML::Key << "GuideClearance" << YAML::Value << t.GuideClearance;
				out << YAML::Key << "GuideShoulder" << YAML::Value << t.GuideShoulder;
				out << YAML::Key << "GuideRise" << YAML::Value << t.GuideRise;
				out << YAML::Key << "GuideRaise" << YAML::Value << t.GuideRaise;
				out << YAML::Key << "GuideRoom" << YAML::Value << t.GuideRoom;
				out << YAML::Key << "GuideHills" << YAML::Value << t.GuideHills;
				out << YAML::Key << "GuideHillSize" << YAML::Value << t.GuideHillSize;
				out << YAML::Key << "GuideBand" << YAML::Value << t.GuideBand;
				out << YAML::Key << "GuideBlend" << YAML::Value << t.GuideBlend;
				out << YAML::Key << "GuideDetail" << YAML::Value << t.GuideDetail;
			}
			// Each layer's material by ID (and its file, as a part's material is written). Not its name: the terrain finds
			// its materials a few frames after the scene opens, and a name written only then made an opened scene count as
			// changed at once (the reader never needed it)
			out << YAML::Key << "Layers" << YAML::Value << YAML::BeginMap;
			for (uint32_t layer = 0; layer < TerrainComponent::LayerCount; layer++)
			{
				const TerrainComponent::LayerMaterial& material = terrain->Layers[layer];
				if (material.ID == 0)
				{
					continue;
				}
				out << YAML::Key << TerrainComponent::GetLayerName(layer) << YAML::Value << YAML::BeginMap;
				out << YAML::Key << "ID" << YAML::Value << material.ID;
				const std::string file = material.Material ? material.Material->GetFilePath() : material.File;
				if (AssetReference::GetTextMode() != AssetReference::TextMode::Stable && !file.empty())
				{
					out << YAML::Key << "File" << YAML::Value << ProjectPaths::ToStored(file);
				}
				out << YAML::EndMap;
			}
			out << YAML::EndMap;
			out << YAML::EndMap;
		}
		if (const FoliageComponent* foliage = scene.TryGet<FoliageComponent>(entity))
		{
			// The settings only: the places are made from them and the terrain when the scene opens
			const FoliageSettings& f = foliage->Settings;
			out << YAML::Key << "Foliage" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Enabled" << YAML::Value << foliage->Enabled;
			out << YAML::Key << "Seed" << YAML::Value << f.Seed;
			out << YAML::Key << "CellSize" << YAML::Value << f.CellSize;
			out << YAML::Key << "DrawDistance" << YAML::Value << f.DrawDistance;
			out << YAML::Key << "ShadowDistance" << YAML::Value << f.ShadowDistance;
			out << YAML::Key << "ClearHeight" << YAML::Value << f.ClearHeight;
			out << YAML::Key << "ImpostorFade" << YAML::Value << f.ImpostorFade;
			out << YAML::Key << "Species" << YAML::Value << YAML::BeginSeq;
			for (const FoliageSpecies& species : f.Species)
			{
				out << YAML::BeginMap;
				AssetReference::Write(out, "Model", species.Model);
				out << YAML::Key << "Density" << YAML::Value << species.Density;
				out << YAML::Key << "Scale" << YAML::Value << YAML::Flow << YAML::BeginSeq << species.MinScale << species.MaxScale << YAML::EndSeq;
				out << YAML::Key << "MaxSlope" << YAML::Value << species.MaxSlope;
				out << YAML::Key << "Height" << YAML::Value << YAML::Flow << YAML::BeginSeq << species.MinHeight << species.MaxHeight << YAML::EndSeq;
				out << YAML::Key << "KeepOut" << YAML::Value << species.KeepOut;
				out << YAML::Key << "MaxDistance" << YAML::Value << species.MaxDistance;
				out << YAML::Key << "AlignToSlope" << YAML::Value << species.AlignToSlope;
				out << YAML::Key << "Sink" << YAML::Value << species.Sink;
				if (!species.Impostor.empty())
				{
					AssetReference::Write(out, "Impostor", species.Impostor);
				}
				out << YAML::Key << "ImpostorDistance" << YAML::Value << species.ImpostorDistance;
				out << YAML::EndMap;
			}
			out << YAML::EndSeq;
			out << YAML::EndMap;
		}
		if (const NavMeshComponent* navMesh = scene.TryGet<NavMeshComponent>(entity))
		{
			// The settings only: the baked mesh is the .mnav next to the scene file
			const NavMeshSettings& n = navMesh->Settings;
			out << YAML::Key << "NavMesh" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "AgentRadius" << YAML::Value << n.AgentRadius;
			out << YAML::Key << "AgentHeight" << YAML::Value << n.AgentHeight;
			out << YAML::Key << "AgentClimb" << YAML::Value << n.AgentClimb;
			out << YAML::Key << "MaxSlope" << YAML::Value << n.MaxSlopeDegrees;
			out << YAML::Key << "CellSize" << YAML::Value << n.CellSize;
			out << YAML::Key << "CellHeight" << YAML::Value << n.CellHeight;
			out << YAML::Key << "TileSize" << YAML::Value << n.TileSize;
			out << YAML::Key << "RegionMinArea" << YAML::Value << n.RegionMinArea;
			out << YAML::Key << "EdgeMaxError" << YAML::Value << n.EdgeMaxError;
			out << YAML::Key << "DetailSampleDistance" << YAML::Value << n.DetailSampleDistance;
			out << YAML::Key << "DetailSampleMaxError" << YAML::Value << n.DetailSampleMaxError;
			if (n.IsLimited())
			{
				out << YAML::Key << "LimitCenter" << YAML::Value << YAML::Flow << YAML::BeginSeq << n.LimitCenterX << n.LimitCenterZ << YAML::EndSeq;
				out << YAML::Key << "LimitSize" << YAML::Value << YAML::Flow << YAML::BeginSeq << n.LimitSizeX << n.LimitSizeZ << YAML::EndSeq;
			}
			if (n.KeepReachable)
			{
				out << YAML::Key << "KeepReachable" << YAML::Value << true;
			}
			out << YAML::EndMap;
		}
		if (const NavAreaComponent* area = scene.TryGet<NavAreaComponent>(entity))
		{
			out << YAML::Key << "NavArea" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Type" << YAML::Value << NavAreaComponent::GetTypeName(area->Type);
			WriteVec3(out, "HalfExtents", area->HalfExtents);
			out << YAML::Key << "Cost" << YAML::Value << area->Cost;
			out << YAML::Key << "Open" << YAML::Value << area->Open;
			out << YAML::EndMap;
		}
		if (const NavLinkComponent* link = scene.TryGet<NavLinkComponent>(entity))
		{
			out << YAML::Key << "NavLink" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Type" << YAML::Value << NavLinkComponent::GetTypeName(link->Type);
			WriteVec3(out, "End", link->End);
			out << YAML::Key << "Bidirectional" << YAML::Value << link->Bidirectional;
			out << YAML::Key << "Radius" << YAML::Value << link->Radius;
			out << YAML::Key << "Enabled" << YAML::Value << link->Enabled;
			out << YAML::EndMap;
		}
		if (const RouteComponent* route = scene.TryGet<RouteComponent>(entity))
		{
			// Each point [x, y, z, wait]: in the entity's space, the seconds to stand there
			out << YAML::Key << "Route" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Loop" << YAML::Value << route->Loop;
			out << YAML::Key << "Points" << YAML::Value << YAML::BeginSeq;
			for (const RoutePoint& point : route->Points)
			{
				out << YAML::Flow << YAML::BeginSeq << point.Position.x << point.Position.y << point.Position.z << point.Wait << YAML::EndSeq;
			}
			out << YAML::EndSeq;
			out << YAML::EndMap;
		}
		if (const ProbeVolumeComponent* probes = scene.TryGet<ProbeVolumeComponent>(entity))
		{
			// Its placement (center and size) is the entity's transform
			const ProbeVolumeSettings& p = probes->Settings;
			out << YAML::Key << "ProbeVolume" << YAML::Value << YAML::BeginMap;
			out << YAML::Key << "Enabled" << YAML::Value << p.Enabled;
			out << YAML::Key << "Counts" << YAML::Value << YAML::Flow << YAML::BeginSeq << p.Counts.x << p.Counts.y << p.Counts.z << YAML::EndSeq;
			out << YAML::Key << "NormalBias" << YAML::Value << p.NormalBias;
			out << YAML::Key << "ViewBias" << YAML::Value << p.ViewBias;
			out << YAML::Key << "AutoUpdate" << YAML::Value << p.AutoUpdate;
			out << YAML::Key << "ProbesPerFrame" << YAML::Value << p.ProbesPerFrame;
			out << YAML::Key << "TracedProbesPerFrame" << YAML::Value << p.TracedProbesPerFrame;
			out << YAML::Key << "RaysPerProbe" << YAML::Value << p.RaysPerProbe;
			out << YAML::Key << "Hysteresis" << YAML::Value << p.Hysteresis;
			out << YAML::Key << "RelocateProbes" << YAML::Value << p.RelocateProbes;
			out << YAML::Key << "OccludeReflections" << YAML::Value << p.OccludeReflections;
			out << YAML::Key << "ShowProbes" << YAML::Value << p.ShowProbes;
			out << YAML::Key << "ProbeRadius" << YAML::Value << p.ProbeRadius;
			out << YAML::Key << "Show" << YAML::Value << p.Show;
			out << YAML::EndMap;
		}
		if (const EnvironmentComponent* environment = scene.TryGet<EnvironmentComponent>(entity))
		{
			out << YAML::Key << "Environment" << YAML::Value << YAML::BeginMap;
			AssetReference::Write(out, "File", environment->FilePath);
			out << YAML::Key << "Rotation" << YAML::Value << environment->Rotation;
			out << YAML::Key << "Exposure" << YAML::Value << environment->Exposure;
			out << YAML::Key << "AutoExposure" << YAML::Value << environment->AutoExposure;
			out << YAML::Key << "HuePreservation" << YAML::Value << environment->HuePreservation;
			out << YAML::Key << "ExtractSun" << YAML::Value << environment->ExtractSun;
			if (environment->Intensity != 1.0f)
			{
				out << YAML::Key << "Intensity" << YAML::Value << environment->Intensity; // (scenes before Phase 10.1: 1)
			}
			if (environment->SunGlow != 1.0f)
			{
				out << YAML::Key << "SunGlow" << YAML::Value << environment->SunGlow; // (scenes before Phase 10.2: 1)
				out << YAML::Key << "SunDiscSize" << YAML::Value << environment->SunDiscSize;
				out << YAML::Key << "SunDiscBrightness" << YAML::Value << environment->SunDiscBrightness;
			}
			out << YAML::Key << "SkyboxLod" << YAML::Value << environment->SkyboxLod;
			// (Only once it was turned on or changed: the scenes before 2026-12-26 stay as they are)
			const EnvironmentComponent::EyeAdaptationSettings& eye = environment->EyeAdaptation;
			const EnvironmentComponent::EyeAdaptationSettings eyeDefaults;
			if (eye.Enabled || eye.Strength != eyeDefaults.Strength || eye.Comfort != eyeDefaults.Comfort || eye.MaxBrighter != eyeDefaults.MaxBrighter || eye.MaxDarker != eyeDefaults.MaxDarker ||
				eye.ToDarkSeconds != eyeDefaults.ToDarkSeconds || eye.ToBrightSeconds != eyeDefaults.ToBrightSeconds)
			{
				out << YAML::Key << "EyeAdaptation" << YAML::Value << YAML::BeginMap;
				out << YAML::Key << "Enabled" << YAML::Value << eye.Enabled;
				out << YAML::Key << "Strength" << YAML::Value << eye.Strength;
				out << YAML::Key << "Comfort" << YAML::Value << eye.Comfort;
				out << YAML::Key << "MaxBrighter" << YAML::Value << eye.MaxBrighter;
				out << YAML::Key << "MaxDarker" << YAML::Value << eye.MaxDarker;
				out << YAML::Key << "ToDarkSeconds" << YAML::Value << eye.ToDarkSeconds;
				out << YAML::Key << "ToBrightSeconds" << YAML::Value << eye.ToBrightSeconds;
				out << YAML::EndMap;
			}
			const EnvironmentComponent::VolumetricLightSettings& air = environment->VolumetricLight;
			const EnvironmentComponent::VolumetricLightSettings airDefaults;
			if (air.Enabled || air.Density != airDefaults.Density || air.HeightFalloff != airDefaults.HeightFalloff || air.BaseHeight != airDefaults.BaseHeight ||
				air.Anisotropy != airDefaults.Anisotropy || air.SunIntensity != airDefaults.SunIntensity || air.LampIntensity != airDefaults.LampIntensity ||
				air.MaxDistance != airDefaults.MaxDistance)
			{
				out << YAML::Key << "VolumetricLight" << YAML::Value << YAML::BeginMap;
				out << YAML::Key << "Enabled" << YAML::Value << air.Enabled;
				out << YAML::Key << "Density" << YAML::Value << air.Density;
				out << YAML::Key << "HeightFalloff" << YAML::Value << air.HeightFalloff;
				out << YAML::Key << "BaseHeight" << YAML::Value << air.BaseHeight;
				out << YAML::Key << "Anisotropy" << YAML::Value << air.Anisotropy;
				out << YAML::Key << "SunIntensity" << YAML::Value << air.SunIntensity;
				out << YAML::Key << "LampIntensity" << YAML::Value << air.LampIntensity;
				out << YAML::Key << "MaxDistance" << YAML::Value << air.MaxDistance;
				out << YAML::EndMap;
			}
			// The distance haze: its settings kept while it is off too (turned on again, it is as it was tuned)
			const EnvironmentComponent::HazeSettings& haze = environment->Haze;
			out << YAML::Key << "Haze" << YAML::Value << YAML::Flow << YAML::BeginMap;
			out << YAML::Key << "Enabled" << YAML::Value << haze.Enabled;
			out << YAML::Key << "Density" << YAML::Value << haze.Density;
			out << YAML::Key << "StartDistance" << YAML::Value << haze.StartDistance;
			out << YAML::Key << "HeightFalloff" << YAML::Value << haze.HeightFalloff;
			out << YAML::Key << "BaseHeight" << YAML::Value << haze.BaseHeight;
			out << YAML::EndMap;
			out << YAML::EndMap;
		}
		out << YAML::EndMap;

		for (EntityID child : scene.GetChildren(entity))
		{
			WriteEntity(out, scene, child);
		}
	}

	std::string Serialize(Scene& scene, const std::string& sceneName, const RenderSettings& renderSettings,
		const EditorView* editorView)
	{
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Scene" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "Version" << YAML::Value << 1;
		out << YAML::Key << "Name" << YAML::Value << sceneName;
		out << YAML::EndMap;
		if (editorView)
		{
			out << YAML::Key << "EditorCamera" << YAML::Value << YAML::BeginMap;
			WriteVec3(out, "Translation", editorView->Translation);
			WriteVec3(out, "Rotation", editorView->Rotation);
			out << YAML::Key << "FieldOfView" << YAML::Value << editorView->FieldOfView;
			out << YAML::EndMap;
		}
		out << YAML::Key << "RenderSettings" << YAML::Value << YAML::BeginMap;
		renderSettings.Serialize(out);
		out << YAML::EndMap;
		out << YAML::Key << "Entities" << YAML::Value << YAML::BeginSeq;
		for (EntityID root : scene.GetRoots())
		{
			WriteEntity(out, scene, root);
		}
		out << YAML::EndSeq;
		out << YAML::EndMap;
		return std::string(out.c_str()) + "\n";
	}

	// The components of an entity read from a scene or prefab file (its ID, name and parent are the caller's)
	static void ReadComponents(const YAML::Node& node, Scene& scene, EntityID entity,
		std::unordered_map<EntityID, MaterialRef>& materialRefs)
	{
		if (YAML::Node tagsNode = node["Tags"]; tagsNode && tagsNode.IsSequence())
		{
			TagComponent& tags = scene.Add<TagComponent>(entity);
			for (const YAML::Node& tag : tagsNode)
			{
				tags.Add(tag.as<std::string>(""));
			}
		}

		if (YAML::Node transformNode = node["Transform"])
		{
			TransformComponent& transform = scene.Get<TransformComponent>(entity);
			ReadVec3(transformNode["Translation"], transform.Translation);
			ReadVec3(transformNode["Rotation"], transform.Rotation);
			ReadVec3(transformNode["Scale"], transform.Scale);
		}
		if (YAML::Node modelNode = node["Model"])
		{
			ModelComponent& model = scene.Add<ModelComponent>(entity);
			model.FilePath = AssetReference::Read(modelNode, "File");
			model.HiddenInMainView = modelNode["HiddenInMainView"].as<bool>(false);
			model.ViewModel = modelNode["ViewModel"].as<bool>(false);
			model.Visible = modelNode["Visible"].as<bool>(true);
			model.CastShadows = modelNode["CastShadows"].as<bool>(true);
		}
		if (YAML::Node partNode = node["MeshPart"])
		{
			MeshPartComponent& part = scene.Add<MeshPartComponent>(entity);
			part.SourceMeshIndex = partNode["SourceMeshIndex"].as<uint32_t>(0);
			part.MeshIndex = part.SourceMeshIndex; // the caller sets it once the model's meshes are known
			if (YAML::Node materialNode = partNode["Material"])
			{
				materialRefs[entity] = { materialNode["ID"].as<uint64_t>(0), AssetReference::Read(materialNode, "File", "ID") };
			}
		}
		if (YAML::Node sunNode = node["Sun"])
		{
			SunComponent& sun = scene.Add<SunComponent>(entity);
			Read(sunNode, "Enabled", sun.Enabled);
			ReadVec3(sunNode["Color"], sun.Color);
			Read(sunNode, "Intensity", sun.Intensity);
			Read(sunNode, "FollowEnvironmentRotation", sun.FollowEnvironmentRotation);
			Read(sunNode, "CastShadows", sun.CastShadows);
			Read(sunNode, "IconPlaced", sun.IconPlaced);
		}
		if (YAML::Node lightNode = node["PointLight"])
		{
			PointLightComponent& light = scene.Add<PointLightComponent>(entity);
			Read(lightNode, "Enabled", light.Enabled);
			ReadVec3(lightNode["Color"], light.Color);
			Read(lightNode, "Intensity", light.Intensity);
			Read(lightNode, "Range", light.Range);
			Read(lightNode, "CastShadows", light.CastShadows);
			if (YAML::Node boundsNode = lightNode["Bounds"])
			{
				light.Bounded = true;
				ReadVec3(boundsNode["Min"], light.BoundsMin);
				ReadVec3(boundsNode["Max"], light.BoundsMax);
			}
		}
		if (YAML::Node lightNode = node["SpotLight"])
		{
			SpotLightComponent& light = scene.Add<SpotLightComponent>(entity);
			Read(lightNode, "Enabled", light.Enabled);
			ReadVec3(lightNode["Color"], light.Color);
			Read(lightNode, "Intensity", light.Intensity);
			Read(lightNode, "Range", light.Range);
			Read(lightNode, "InnerAngle", light.InnerAngle);
			Read(lightNode, "OuterAngle", light.OuterAngle);
			Read(lightNode, "Softness", light.Softness);
			Read(lightNode, "NearDistance", light.NearDistance);
			Read(lightNode, "CastShadows", light.CastShadows);
		}
		if (YAML::Node waterNode = node["Water"])
		{
			WaterComponent& water = scene.Add<WaterComponent>(entity);
			ReadWater(waterNode, water.Settings);
		}
		if (YAML::Node terrainNode = node["Terrain"])
		{
			TerrainComponent& terrain = scene.Add<TerrainComponent>(entity);
			TerrainSettings& t = terrain.Settings;
			Read(terrainNode, "Seed", t.Seed);
			Read(terrainNode, "Size", t.Size);
			Read(terrainNode, "Height", t.Height);
			Read(terrainNode, "FeatureSize", t.FeatureSize);
			Read(terrainNode, "Octaves", t.Octaves);
			Read(terrainNode, "Roughness", t.Roughness);
			Read(terrainNode, "Ridges", t.Ridges);
			t.HeightMap = AssetReference::Read(terrainNode, "HeightMap");
			Read(terrainNode, "HeightMapHeight", t.HeightMapHeight);
			Read(terrainNode, "Valleys", t.Valleys);
			Read(terrainNode, "RimHeight", t.RimHeight);
			Read(terrainNode, "RimWidth", t.RimWidth);
			ReadVec2(terrainNode["FlatCenter"], t.FlatCenter);
			Read(terrainNode, "FlatRadius", t.FlatRadius);
			Read(terrainNode, "FlatBlend", t.FlatBlend);
			Read(terrainNode, "Spacing", t.Spacing);
			Read(terrainNode, "MaxVertices", t.MaxVertices);
			Read(terrainNode, "SandHeight", t.SandHeight);
			Read(terrainNode, "RockSlope", t.RockSlope);
			Read(terrainNode, "RockHeight", t.RockHeight);
			Read(terrainNode, "Friction", t.Friction);
			Read(terrainNode, "LodTolerance", t.LodTolerance);
			if (YAML::Node guidesNode = terrainNode["Guides"]; guidesNode && guidesNode.IsSequence())
			{
				for (const YAML::Node& guide : guidesNode)
				{
					terrain.Guides.push_back(guide.as<uint64_t>(NoEntity));
				}
			}
			Read(terrainNode, "GuideClearance", t.GuideClearance);
			Read(terrainNode, "GuideShoulder", t.GuideShoulder);
			Read(terrainNode, "GuideRise", t.GuideRise);
			Read(terrainNode, "GuideRaise", t.GuideRaise);
			Read(terrainNode, "GuideRoom", t.GuideRoom);
			Read(terrainNode, "GuideHills", t.GuideHills);
			Read(terrainNode, "GuideHillSize", t.GuideHillSize);
			Read(terrainNode, "GuideBand", t.GuideBand);
			Read(terrainNode, "GuideBlend", t.GuideBlend);
			Read(terrainNode, "GuideDetail", t.GuideDetail);
			t.Clamp();
			if (YAML::Node layersNode = terrainNode["Layers"])
			{
				for (uint32_t layer = 0; layer < TerrainComponent::LayerCount; layer++)
				{
					if (YAML::Node materialNode = layersNode[TerrainComponent::GetLayerName(layer)])
					{
						terrain.Layers[layer].ID = materialNode["ID"].as<uint64_t>(0);
						terrain.Layers[layer].File = AssetReference::Read(materialNode, "File", "ID");
					}
				}
			}
		}
		if (YAML::Node foliageNode = node["Foliage"])
		{
			FoliageComponent& foliage = scene.Add<FoliageComponent>(entity);
			FoliageSettings& f = foliage.Settings;
			Read(foliageNode, "Enabled", foliage.Enabled);
			Read(foliageNode, "Seed", f.Seed);
			Read(foliageNode, "CellSize", f.CellSize);
			Read(foliageNode, "DrawDistance", f.DrawDistance);
			Read(foliageNode, "ShadowDistance", f.ShadowDistance);
			Read(foliageNode, "ClearHeight", f.ClearHeight);
			Read(foliageNode, "ImpostorFade", f.ImpostorFade);
			if (YAML::Node speciesNode = foliageNode["Species"]; speciesNode && speciesNode.IsSequence())
			{
				for (const YAML::Node& item : speciesNode)
				{
					FoliageSpecies species;
					species.Model = AssetReference::Read(item, "Model");
					Read(item, "Density", species.Density);
					if (YAML::Node scale = item["Scale"]; scale && scale.IsSequence() && scale.size() == 2)
					{
						species.MinScale = scale[0].as<float>(species.MinScale);
						species.MaxScale = scale[1].as<float>(species.MaxScale);
					}
					Read(item, "MaxSlope", species.MaxSlope);
					if (YAML::Node height = item["Height"]; height && height.IsSequence() && height.size() == 2)
					{
						species.MinHeight = height[0].as<float>(species.MinHeight);
						species.MaxHeight = height[1].as<float>(species.MaxHeight);
					}
					Read(item, "KeepOut", species.KeepOut);
					Read(item, "MaxDistance", species.MaxDistance);
					Read(item, "AlignToSlope", species.AlignToSlope);
					Read(item, "Sink", species.Sink);
					species.Impostor = AssetReference::Read(item, "Impostor");
					Read(item, "ImpostorDistance", species.ImpostorDistance);
					f.Species.push_back(species);
				}
			}
			f.Clamp();
		}
		if (YAML::Node navNode = node["NavMesh"]; navNode && navNode.IsMap())
		{
			// The settings only: the baked mesh is the .mnav next to the scene file (SceneLoader reads it)
			NavMeshSettings& n = scene.Add<NavMeshComponent>(entity).Settings;
			Read(navNode, "AgentRadius", n.AgentRadius);
			Read(navNode, "AgentHeight", n.AgentHeight);
			Read(navNode, "AgentClimb", n.AgentClimb);
			Read(navNode, "MaxSlope", n.MaxSlopeDegrees);
			Read(navNode, "CellSize", n.CellSize);
			Read(navNode, "CellHeight", n.CellHeight);
			Read(navNode, "TileSize", n.TileSize);
			Read(navNode, "RegionMinArea", n.RegionMinArea);
			Read(navNode, "EdgeMaxError", n.EdgeMaxError);
			Read(navNode, "DetailSampleDistance", n.DetailSampleDistance);
			Read(navNode, "DetailSampleMaxError", n.DetailSampleMaxError);
			if (YAML::Node limitCenter = navNode["LimitCenter"]; limitCenter && limitCenter.IsSequence() && limitCenter.size() == 2)
			{
				n.LimitCenterX = limitCenter[0].as<float>(0.0f);
				n.LimitCenterZ = limitCenter[1].as<float>(0.0f);
			}
			if (YAML::Node limitSize = navNode["LimitSize"]; limitSize && limitSize.IsSequence() && limitSize.size() == 2)
			{
				n.LimitSizeX = limitSize[0].as<float>(0.0f);
				n.LimitSizeZ = limitSize[1].as<float>(0.0f);
			}
			n.KeepReachable = navNode["KeepReachable"].as<bool>(false);
			n.Clamp();
		}
		if (YAML::Node areaNode = node["NavArea"]; areaNode && areaNode.IsMap())
		{
			NavAreaComponent& area = scene.Add<NavAreaComponent>(entity);
			const std::string type = areaNode["Type"].as<std::string>("Door");
			for (int i = 0; i <= (int)NavAreaComponent::AreaType::Blocked; i++)
			{
				if (type == NavAreaComponent::GetTypeName((NavAreaComponent::AreaType)i))
				{
					area.Type = (NavAreaComponent::AreaType)i;
				}
			}
			ReadVec3(areaNode["HalfExtents"], area.HalfExtents);
			Read(areaNode, "Cost", area.Cost);
			Read(areaNode, "Open", area.Open);
		}
		if (YAML::Node linkNode = node["NavLink"]; linkNode && linkNode.IsMap())
		{
			NavLinkComponent& link = scene.Add<NavLinkComponent>(entity);
			const std::string type = linkNode["Type"].as<std::string>("Ladder");
			for (int i = 0; i <= (int)NavLinkComponent::LinkType::Walk; i++)
			{
				if (type == NavLinkComponent::GetTypeName((NavLinkComponent::LinkType)i))
				{
					link.Type = (NavLinkComponent::LinkType)i;
				}
			}
			ReadVec3(linkNode["End"], link.End);
			Read(linkNode, "Bidirectional", link.Bidirectional);
			Read(linkNode, "Radius", link.Radius);
			Read(linkNode, "Enabled", link.Enabled);
		}
		if (YAML::Node routeNode = node["Route"]; routeNode && routeNode.IsMap())
		{
			RouteComponent& route = scene.Add<RouteComponent>(entity);
			Read(routeNode, "Loop", route.Loop);
			if (YAML::Node points = routeNode["Points"]; points && points.IsSequence())
			{
				for (const YAML::Node& value : points)
				{
					if (value.IsSequence() && value.size() >= 3)
					{
						RoutePoint point;
						point.Position = glm::vec3(value[0].as<float>(0.0f), value[1].as<float>(0.0f), value[2].as<float>(0.0f));
						point.Wait = value.size() >= 4 ? std::max(value[3].as<float>(0.0f), 0.0f) : 0.0f;
						route.Points.push_back(point);
					}
				}
			}
		}
		if (YAML::Node emitterNode = node["ParticleEmitter"]; emitterNode && emitterNode.IsMap())
		{
			ParticleEmitterSettings& p = scene.Add<ParticleEmitterComponent>(entity).Settings;
			auto readRange = [&emitterNode](const char* key, float& min, float& max)
			{
				if (YAML::Node range = emitterNode[key]; range && range.IsSequence() && range.size() == 2)
				{
					min = range[0].as<float>();
					max = range[1].as<float>();
				}
			};
			Read(emitterNode, "Emitting", p.Emitting);
			Read(emitterNode, "Rate", p.Rate);
			Read(emitterNode, "RatePerMeter", p.RatePerMeter);
			Read(emitterNode, "MaxParticles", p.MaxParticles);
			readRange("Lifetime", p.LifetimeMin, p.LifetimeMax);
			readRange("Speed", p.SpeedMin, p.SpeedMax);
			Read(emitterNode, "ConeAngle", p.ConeAngle);
			Read(emitterNode, "StartRadius", p.StartRadius);
			Read(emitterNode, "InheritVelocity", p.InheritVelocity);
			ReadVec3(emitterNode["Acceleration"], p.Acceleration);
			Read(emitterNode, "Drag", p.Drag);
			readRange("Size", p.SizeStart, p.SizeEnd);
			ReadVec4(emitterNode["ColorStart"], p.ColorStart);
			ReadVec4(emitterNode["ColorEnd"], p.ColorEnd);
			Read(emitterNode, "SpinSpeed", p.SpinSpeed);
			p.Texture = AssetReference::Read(emitterNode, "Texture");
			if (!ParticleEmitterSettings::FindBlend(emitterNode["Blend"].as<std::string>("Alpha"), p.Blend))
			{
				p.Blend = ParticleEmitterSettings::BlendMode::Alpha;
			}
			Read(emitterNode, "Lit", p.Lit);
			Read(emitterNode, "SoftDistance", p.SoftDistance);
			Read(emitterNode, "Stretch", p.Stretch);
			Read(emitterNode, "ViewModel", p.ViewModel);
			p.MaxParticles = std::min(p.MaxParticles, ParticleEmitterSettings::MaxParticlesLimit);
		}
		if (YAML::Node decalNode = node["Decal"]; decalNode && decalNode.IsMap())
		{
			DecalSettings& p = scene.Add<DecalComponent>(entity).Settings;
			p.Texture = AssetReference::Read(decalNode, "Texture");
			ReadVec4(decalNode["Color"], p.Color);
			DecalSettings::FindBlend(decalNode["Blend"].as<std::string>("Darken"), p.Blend);
		}
		if (YAML::Node trailNode = node["Trail"]; trailNode && trailNode.IsMap())
		{
			TrailSettings& p = scene.Add<TrailComponent>(entity).Settings;
			Read(trailNode, "Emitting", p.Emitting);
			Read(trailNode, "Width", p.Width);
			Read(trailNode, "MinDistance", p.MinDistance);
			Read(trailNode, "MaxPoints", p.MaxPoints);
			Read(trailNode, "Lifetime", p.Lifetime);
			ReadVec4(trailNode["Color"], p.Color);
			p.Texture = AssetReference::Read(trailNode, "Texture");
			Read(trailNode, "TileLength", p.TileLength);
			p.Clamp();
		}
		if (YAML::Node cameraNode = node["Camera"])
		{
			// Scenes saved before 6.3: the one camera, primary, with the planes every view had
			CameraComponent& camera = scene.Add<CameraComponent>(entity);
			Read(cameraNode, "Primary", camera.Primary);
			Read(cameraNode, "FieldOfView", camera.FieldOfView); // scenes saved before the camera had a lens: 45
			Read(cameraNode, "NearClip", camera.NearClip);
			Read(cameraNode, "FarClip", camera.FarClip);
			Read(cameraNode, "ViewModelFieldOfView", camera.ViewModelFieldOfView);
			Read(cameraNode, "NormalFieldOfView", camera.NormalFieldOfView);
			camera.Target = AssetReference::Read(cameraNode, "Target");
			Read(cameraNode, "DrawEvery", camera.DrawEvery);
			camera.DrawEvery = std::max(camera.DrawEvery, 1u);
			camera.Antialiasing = GetAntialiasingModeFromName(cameraNode["Antialiasing"].as<std::string>("Off").c_str());
			if (camera.Antialiasing == AntialiasingMode::TAA)
			{
				camera.Antialiasing = AntialiasingMode::Off; // texture views have no history
			}
			Read(cameraNode, "Enabled", camera.Enabled); // scenes saved before 7.5.4: enabled
			Read(cameraNode, "Shadows", camera.Shadows); // saved only when off
			Read(cameraNode, "CutTerrain", camera.CutTerrain); // saved only when off
			Read(cameraNode, "Haze", camera.Haze); // saved only when off
		}
		if (YAML::Node testNode = node["InputTest"])
		{
			InputTestComponent& test = scene.Add<InputTestComponent>(entity);
			Read(testNode, "Speed", test.Speed);
			Read(testNode, "JumpSpeed", test.JumpSpeed);
			Read(testNode, "Gravity", test.Gravity);
			Read(testNode, "TurnSpeed", test.TurnSpeed);
			Read(testNode, "CaptureMouse", test.CaptureMouse);
		}
		if (YAML::Node colliderNode = node["Collider"])
		{
			ColliderComponent& collider = scene.Add<ColliderComponent>(entity);
			const std::string shape = colliderNode["Shape"].as<std::string>("Box");
			for (ColliderComponent::Shape s : { ColliderComponent::Shape::Box, ColliderComponent::Shape::Sphere, ColliderComponent::Shape::Capsule,
				ColliderComponent::Shape::ConvexMesh, ColliderComponent::Shape::TriangleMesh })
			{
				if (shape == ColliderComponent::GetShapeName(s))
				{
					collider.Type = s;
				}
			}
			ReadVec3(colliderNode["Offset"], collider.Offset);
			ReadVec3(colliderNode["HalfExtents"], collider.HalfExtents);
			Read(colliderNode, "Radius", collider.Radius);
			Read(colliderNode, "HalfHeight", collider.HalfHeight);
			Read(colliderNode, "Friction", collider.Friction);
			Read(colliderNode, "Restitution", collider.Restitution);
			Read(colliderNode, "IsTrigger", collider.IsTrigger);
			Read(colliderNode, "NotWalkable", collider.NotWalkable);
		}
		if (YAML::Node bodyNode = node["RigidBody"])
		{
			RigidBodyComponent& body = scene.Add<RigidBodyComponent>(entity);
			const std::string type = bodyNode["Type"].as<std::string>("Dynamic");
			for (RigidBodyComponent::BodyType t : { RigidBodyComponent::BodyType::Static, RigidBodyComponent::BodyType::Dynamic,
				RigidBodyComponent::BodyType::Kinematic })
			{
				if (type == RigidBodyComponent::GetTypeName(t))
				{
					body.Type = t;
				}
			}
			Read(bodyNode, "Mass", body.Mass);
			Read(bodyNode, "LinearDamping", body.LinearDamping);
			Read(bodyNode, "AngularDamping", body.AngularDamping);
			Read(bodyNode, "GravityFactor", body.GravityFactor);
			if (YAML::Node locks = bodyNode["LockRotation"]; locks && locks.IsSequence() && locks.size() == 3)
			{
				body.LockRotationX = locks[0].as<bool>();
				body.LockRotationY = locks[1].as<bool>();
				body.LockRotationZ = locks[2].as<bool>();
			}
			Read(bodyNode, "ContinuousCollision", body.ContinuousCollision);
		}
		if (YAML::Node characterNode = node["CharacterController"])
		{
			CharacterControllerComponent& character = scene.Add<CharacterControllerComponent>(entity);
			Read(characterNode, "Height", character.Height);
			Read(characterNode, "Radius", character.Radius);
			ReadVec3(characterNode["Offset"], character.Offset);
			Read(characterNode, "MaxSlopeDegrees", character.MaxSlopeDegrees);
			Read(characterNode, "StepHeight", character.StepHeight);
			Read(characterNode, "Mass", character.Mass);
			Read(characterNode, "PushStrength", character.PushStrength);
		}
		if (YAML::Node agentNode = node["NavAgent"]; agentNode && agentNode.IsMap())
		{
			NavAgentComponent& agent = scene.Add<NavAgentComponent>(entity);
			Read(agentNode, "Speed", agent.Speed);
			Read(agentNode, "Acceleration", agent.Acceleration);
			Read(agentNode, "StoppingDistance", agent.StoppingDistance);
			Read(agentNode, "TakesLinks", agent.TakesLinks);
			const std::string avoidance = agentNode["Avoidance"].as<std::string>("Medium");
			for (int i = 0; i <= (int)NavAgentComponent::AvoidanceQuality::High; i++)
			{
				if (avoidance == NavAgentComponent::GetAvoidanceName((NavAgentComponent::AvoidanceQuality)i))
				{
					agent.Avoidance = (NavAgentComponent::AvoidanceQuality)i;
				}
			}
		}
		if (YAML::Node vehicleNode = node["Vehicle"]; vehicleNode && vehicleNode.IsMap())
		{
			VehicleComponent& vehicle = scene.Add<VehicleComponent>(entity);
			vehicle.Controls = vehicleNode["Controls"].as<std::string>("Player") == "Script" ? VehicleComponent::ControlMode::Script
				: VehicleComponent::ControlMode::Player;
			Read(vehicleNode, "EngineTorque", vehicle.EngineTorque);
			Read(vehicleNode, "MaxRpm", vehicle.MaxRpm);
			Read(vehicleNode, "MaxSteerAngle", vehicle.MaxSteerAngle);
			Read(vehicleNode, "BrakeTorque", vehicle.BrakeTorque);
			Read(vehicleNode, "HandbrakeTorque", vehicle.HandbrakeTorque);
			Read(vehicleNode, "SuspensionTravel", vehicle.SuspensionTravel);
			Read(vehicleNode, "SuspensionFrequency", vehicle.SuspensionFrequency);
			Read(vehicleNode, "SuspensionDamping", vehicle.SuspensionDamping);
			Read(vehicleNode, "AntiRollBars", vehicle.AntiRollBars);
			Read(vehicleNode, "MaxTilt", vehicle.MaxTilt);
			ReadVec3(vehicleNode["CenterOfMassOffset"], vehicle.CenterOfMassOffset);
			Read(vehicleNode, "FrontGrip", vehicle.FrontGrip);
			Read(vehicleNode, "RearGrip", vehicle.RearGrip);
			Read(vehicleNode, "TopSpeed", vehicle.TopSpeed);
			Read(vehicleNode, "ShiftTime", vehicle.ShiftTime);
			Read(vehicleNode, "ShiftUpRpm", vehicle.ShiftUpRpm);
			Read(vehicleNode, "ShiftDownRpm", vehicle.ShiftDownRpm);
			Read(vehicleNode, "EngineBraking", vehicle.EngineBraking);
			Read(vehicleNode, "OverRevRpm", vehicle.OverRevRpm);
			if (YAML::Node gears = vehicleNode["GearRatios"]; gears && gears.IsSequence())
			{
				for (const YAML::Node& gear : gears)
				{
					vehicle.GearRatios.push_back(gear.as<float>(1.0f));
				}
			}
			if (YAML::Node wheels = vehicleNode["Wheels"]; wheels && wheels.IsSequence())
			{
				for (const YAML::Node& wheelNode : wheels)
				{
					VehicleComponent::Wheel wheel;
					wheel.Entity = wheelNode["Entity"].as<uint64_t>(NoEntity);
					ReadVec3(wheelNode["Position"], wheel.Position);
					Read(wheelNode, "Radius", wheel.Radius);
					Read(wheelNode, "Width", wheel.Width);
					Read(wheelNode, "Steers", wheel.Steers);
					Read(wheelNode, "Driven", wheel.Driven);
					Read(wheelNode, "Handbrake", wheel.Handbrake);
					vehicle.Wheels.push_back(wheel);
				}
			}
		}
		if (YAML::Node scriptNode = node["Script"]; scriptNode && scriptNode.IsMap())
		{
			ReadScript(scriptNode, scene.Add<ScriptComponent>(entity));
		}
		if (YAML::Node sourceNode = node["AudioSource"]; sourceNode && sourceNode.IsMap())
		{
			AudioSourceComponent& source = scene.Add<AudioSourceComponent>(entity);
			source.Clip = AssetReference::Read(sourceNode, "Clip");
			if (!FindAudioBus(sourceNode["Bus"].as<std::string>("Effects").c_str(), source.Bus))
			{
				source.Bus = AudioBus::Effects;
			}
			Read(sourceNode, "Volume", source.Volume);
			Read(sourceNode, "Pitch", source.Pitch);
			Read(sourceNode, "Loop", source.Loop);
			Read(sourceNode, "PlayOnStart", source.PlayOnStart);
			Read(sourceNode, "Stream", source.Stream);
			Read(sourceNode, "Spatial", source.Spatial);
			Read(sourceNode, "MinDistance", source.MinDistance);
			Read(sourceNode, "MaxDistance", source.MaxDistance);
		}
		if (YAML::Node listenerNode = node["AudioListener"]; listenerNode && listenerNode.IsMap())
		{
			AudioListenerComponent& listener = scene.Add<AudioListenerComponent>(entity);
			Read(listenerNode, "Active", listener.Active);
			Read(listenerNode, "Occlusion", listener.Occlusion);
			Read(listenerNode, "Reverb", listener.Reverb);
		}
		if (YAML::Node animatorNode = node["Animator"]; animatorNode && animatorNode.IsMap())
		{
			scene.Add<AnimatorComponent>(entity).Controller = AssetReference::Read(animatorNode, "Controller");
		}
		if (YAML::Node attachmentNode = node["BoneAttachment"]; attachmentNode && attachmentNode.IsMap())
		{
			scene.Add<BoneAttachmentComponent>(entity).Bone = attachmentNode["Bone"].as<std::string>("");
		}
		if (YAML::Node prefabNode = node["Prefab"]; prefabNode && prefabNode.IsMap())
		{
			PrefabComponent& prefab = scene.Add<PrefabComponent>(entity);
			prefab.File = AssetReference::Read(prefabNode, "File");
			prefab.HashVersion = prefabNode["HashVersion"].as<uint32_t>(1); // older: see UpdatePrefabInstancesOfOpenedScene
			Read(prefabNode, "PrefabHash", prefab.PrefabHash);
			Read(prefabNode, "InstanceHash", prefab.InstanceHash);
		}
		if (YAML::Node canvasNode = node["UICanvas"]; canvasNode && canvasNode.IsMap())
		{
			UICanvasComponent& canvas = scene.Add<UICanvasComponent>(entity);
			ReadVec2(canvasNode["ReferenceResolution"], canvas.ReferenceResolution);
			Read(canvasNode, "MatchWidthOrHeight", canvas.MatchWidthOrHeight);
			Read(canvasNode, "SortOrder", canvas.SortOrder);
		}
		if (YAML::Node rectNode = node["UIRect"]; rectNode && rectNode.IsMap())
		{
			UIRectComponent& rect = scene.Add<UIRectComponent>(entity);
			ReadVec2(rectNode["AnchorMin"], rect.AnchorMin);
			ReadVec2(rectNode["AnchorMax"], rect.AnchorMax);
			ReadVec2(rectNode["Pivot"], rect.Pivot);
			ReadVec2(rectNode["Position"], rect.Position);
			ReadVec2(rectNode["Size"], rect.Size);
			Read(rectNode, "Rotation", rect.Rotation);
			Read(rectNode, "Visible", rect.Visible);
		}
		if (YAML::Node textNode = node["UIText"]; textNode && textNode.IsMap())
		{
			UITextComponent& text = scene.Add<UITextComponent>(entity);
			Read(textNode, "Text", text.Text);
			text.Font = AssetReference::Read(textNode, "Font");
			Read(textNode, "Size", text.Size);
			ReadVec4(textNode["Color"], text.Color);
			const std::string align = textNode["Align"].as<std::string>("Center");
			for (UITextAlign a : { UITextAlign::Left, UITextAlign::Center, UITextAlign::Right })
			{
				if (align == UITextComponent::GetAlignName(a)) text.Align = a;
			}
			const std::string verticalAlign = textNode["VerticalAlign"].as<std::string>("Middle");
			for (UITextVerticalAlign a : { UITextVerticalAlign::Top, UITextVerticalAlign::Middle, UITextVerticalAlign::Bottom })
			{
				if (verticalAlign == UITextComponent::GetVerticalAlignName(a)) text.VerticalAlign = a;
			}
			Read(textNode, "Wrap", text.Wrap);
			Read(textNode, "LineSpacing", text.LineSpacing);
			Read(textNode, "OutlineWidth", text.OutlineWidth); // (Shooter 7.2.3: written only when there is one)
			ReadVec4(textNode["OutlineColor"], text.OutlineColor);
			ReadVec2(textNode["ShadowOffset"], text.ShadowOffset);
			Read(textNode, "ShadowSoftness", text.ShadowSoftness);
			ReadVec4(textNode["ShadowColor"], text.ShadowColor);
		}
		if (YAML::Node imageNode = node["UIImage"]; imageNode && imageNode.IsMap())
		{
			UIImageComponent& image = scene.Add<UIImageComponent>(entity);
			image.Texture = AssetReference::Read(imageNode, "Texture");
			ReadVec4(imageNode["Color"], image.Color);
		}
		if (YAML::Node buttonNode = node["UIButton"]; buttonNode && buttonNode.IsMap())
		{
			UIButtonComponent& button = scene.Add<UIButtonComponent>(entity);
			Read(buttonNode, "Interactable", button.Interactable);
			ReadVec4(buttonNode["Normal"], button.Normal);
			ReadVec4(buttonNode["Highlighted"], button.Highlighted);
			ReadVec4(buttonNode["Pressed"], button.Pressed);
			ReadVec4(buttonNode["Disabled"], button.Disabled);
			Read(buttonNode, "FadeDuration", button.FadeDuration);
			if (YAML::Node onClick = buttonNode["OnClick"]; onClick && onClick.IsMap())
			{
				button.OnClickTarget = onClick["Target"].as<uint64_t>(NoEntity);
				button.OnClickMethod = onClick["Method"].as<std::string>("");
			}
		}
		if (YAML::Node sliderNode = node["UISlider"]; sliderNode && sliderNode.IsMap())
		{
			UISliderComponent& slider = scene.Add<UISliderComponent>(entity);
			Read(sliderNode, "Min", slider.Min);
			Read(sliderNode, "Max", slider.Max);
			Read(sliderNode, "WholeNumbers", slider.WholeNumbers);
			Read(sliderNode, "Step", slider.Step);
			Read(sliderNode, "Value", slider.Value);
			slider.Value = slider.Constrain(slider.Value);
			Read(sliderNode, "Interactable", slider.Interactable);
			ReadVec4(sliderNode["FillColor"], slider.FillColor);
			ReadVec4(sliderNode["HandleColor"], slider.HandleColor);
			ReadVec2(sliderNode["HandleSize"], slider.HandleSize);
			ReadVec4(sliderNode["Normal"], slider.Normal);
			ReadVec4(sliderNode["Highlighted"], slider.Highlighted);
			ReadVec4(sliderNode["Pressed"], slider.Pressed);
			ReadVec4(sliderNode["Disabled"], slider.Disabled);
			Read(sliderNode, "FadeDuration", slider.FadeDuration);
			if (YAML::Node onChange = sliderNode["OnValueChanged"]; onChange && onChange.IsMap())
			{
				slider.OnValueChangedTarget = onChange["Target"].as<uint64_t>(NoEntity);
				slider.OnValueChangedMethod = onChange["Method"].as<std::string>("");
			}
		}
		if (YAML::Node dropdownNode = node["UIDropdown"]; dropdownNode && dropdownNode.IsMap())
		{
			UIDropdownComponent& dropdown = scene.Add<UIDropdownComponent>(entity);
			if (YAML::Node options = dropdownNode["Options"]; options && options.IsSequence())
			{
				for (const YAML::Node& option : options)
				{
					dropdown.Options.push_back(option.as<std::string>(""));
				}
			}
			Read(dropdownNode, "Value", dropdown.Value);
			dropdown.Value = dropdown.Constrain(dropdown.Value);
			Read(dropdownNode, "Interactable", dropdown.Interactable);
			ReadVec4(dropdownNode["ListColor"], dropdown.ListColor);
			ReadVec4(dropdownNode["ItemHighlight"], dropdown.ItemHighlight);
			ReadVec4(dropdownNode["Normal"], dropdown.Normal);
			ReadVec4(dropdownNode["Highlighted"], dropdown.Highlighted);
			ReadVec4(dropdownNode["Pressed"], dropdown.Pressed);
			ReadVec4(dropdownNode["Disabled"], dropdown.Disabled);
			Read(dropdownNode, "FadeDuration", dropdown.FadeDuration);
			if (YAML::Node onChange = dropdownNode["OnValueChanged"]; onChange && onChange.IsMap())
			{
				dropdown.OnValueChangedTarget = onChange["Target"].as<uint64_t>(NoEntity);
				dropdown.OnValueChangedMethod = onChange["Method"].as<std::string>("");
			}
		}
		if (YAML::Node touchNode = node["UITouchControl"]; touchNode && touchNode.IsMap())
		{
			UITouchControlComponent& touch = scene.Add<UITouchControlComponent>(entity);
			const std::string kind = touchNode["Kind"].as<std::string>("Stick");
			for (TouchControlKind other : { TouchControlKind::Stick, TouchControlKind::LookArea, TouchControlKind::Button })
			{
				touch.Kind = kind == UITouchControlComponent::GetKindName(other) ? other : touch.Kind;
			}
			Read(touchNode, "Control", touch.Control);
			Read(touchNode, "DragControl", touch.DragControl);
			Read(touchNode, "Radius", touch.Radius);
			ReadVec4(touchNode["Color"], touch.Color);
			ReadVec4(touchNode["Pressed"], touch.Pressed);
		}
		if (YAML::Node probesNode = node["ProbeVolume"])
		{
			ProbeVolumeSettings& p = scene.Add<ProbeVolumeComponent>(entity).Settings;
			Read(probesNode, "Enabled", p.Enabled);
			if (YAML::Node counts = probesNode["Counts"]; counts && counts.IsSequence() && counts.size() == 3)
			{
				p.Counts = glm::ivec3(counts[0].as<int>(), counts[1].as<int>(), counts[2].as<int>());
			}
			Read(probesNode, "NormalBias", p.NormalBias);
			Read(probesNode, "ViewBias", p.ViewBias);
			Read(probesNode, "AutoUpdate", p.AutoUpdate);
			Read(probesNode, "ProbesPerFrame", p.ProbesPerFrame);
			Read(probesNode, "TracedProbesPerFrame", p.TracedProbesPerFrame);
			Read(probesNode, "RaysPerProbe", p.RaysPerProbe);
			Read(probesNode, "Hysteresis", p.Hysteresis);
			Read(probesNode, "RelocateProbes", p.RelocateProbes);
			Read(probesNode, "OccludeReflections", p.OccludeReflections);
			Read(probesNode, "ShowProbes", p.ShowProbes);
			Read(probesNode, "ProbeRadius", p.ProbeRadius);
			Read(probesNode, "Show", p.Show);
		}
		if (YAML::Node environmentNode = node["Environment"])
		{
			EnvironmentComponent& environment = scene.Add<EnvironmentComponent>(entity);
			environment.FilePath = AssetReference::Read(environmentNode, "File");
			Read(environmentNode, "Rotation", environment.Rotation);
			Read(environmentNode, "Exposure", environment.Exposure);
			Read(environmentNode, "AutoExposure", environment.AutoExposure);
			Read(environmentNode, "HuePreservation", environment.HuePreservation);
			Read(environmentNode, "ExtractSun", environment.ExtractSun);
			Read(environmentNode, "Intensity", environment.Intensity);
			Read(environmentNode, "SunGlow", environment.SunGlow);
			Read(environmentNode, "SunDiscSize", environment.SunDiscSize);
			Read(environmentNode, "SunDiscBrightness", environment.SunDiscBrightness);
			Read(environmentNode, "SkyboxLod", environment.SkyboxLod);
			if (YAML::Node eyeNode = environmentNode["EyeAdaptation"])
			{
				Read(eyeNode, "Enabled", environment.EyeAdaptation.Enabled);
				Read(eyeNode, "Strength", environment.EyeAdaptation.Strength);
				Read(eyeNode, "Comfort", environment.EyeAdaptation.Comfort);
				Read(eyeNode, "MaxBrighter", environment.EyeAdaptation.MaxBrighter);
				Read(eyeNode, "MaxDarker", environment.EyeAdaptation.MaxDarker);
				Read(eyeNode, "ToDarkSeconds", environment.EyeAdaptation.ToDarkSeconds);
				Read(eyeNode, "ToBrightSeconds", environment.EyeAdaptation.ToBrightSeconds);
			}
			if (YAML::Node airNode = environmentNode["VolumetricLight"])
			{
				Read(airNode, "Enabled", environment.VolumetricLight.Enabled);
				Read(airNode, "Density", environment.VolumetricLight.Density);
				Read(airNode, "HeightFalloff", environment.VolumetricLight.HeightFalloff);
				Read(airNode, "BaseHeight", environment.VolumetricLight.BaseHeight);
				Read(airNode, "Anisotropy", environment.VolumetricLight.Anisotropy);
				Read(airNode, "SunIntensity", environment.VolumetricLight.SunIntensity);
				Read(airNode, "LampIntensity", environment.VolumetricLight.LampIntensity);
				Read(airNode, "MaxDistance", environment.VolumetricLight.MaxDistance);
			}
			if (YAML::Node hazeNode = environmentNode["Haze"])
			{
				Read(hazeNode, "Enabled", environment.Haze.Enabled);
				Read(hazeNode, "Density", environment.Haze.Density);
				Read(hazeNode, "StartDistance", environment.Haze.StartDistance);
				Read(hazeNode, "HeightFalloff", environment.Haze.HeightFalloff);
				Read(hazeNode, "BaseHeight", environment.Haze.BaseHeight);
			}
		}
	}

	// The editor's view in a scene file's parsed content
	static bool ReadEditorView(const YAML::Node& root, EditorView& view)
	{
		const YAML::Node camera = root["EditorCamera"];
		if (!camera || !camera.IsMap())
		{
			return false;
		}
		ReadVec3(camera["Translation"], view.Translation);
		ReadVec3(camera["Rotation"], view.Rotation);
		Read(camera, "FieldOfView", view.FieldOfView);
		return true;
	}

	bool ReadEditorView(const std::string& filepath, EditorView& view)
	{
		try
		{
			return ReadEditorView(AssetFiles::LoadYaml(filepath), view);
		}
		catch (const std::exception&)
		{
			return false; // Deserialize says what is wrong with the file
		}
	}

	bool Deserialize(const std::string& filepath, Scene& scene, std::string& sceneName, RenderSettings& renderSettings,
		std::unordered_map<EntityID, MaterialRef>& materialRefs, std::string& error, std::optional<EditorView>* editorView)
	{
		YAML::Node root;
		try
		{
			root = AssetFiles::LoadYaml(filepath);
		}
		catch (const std::exception& e)
		{
			error = e.what();
			return false;
		}
		if (!root["Scene"] || !root["Entities"] || !root["Entities"].IsSequence())
		{
			error = "not a scene file (no Scene and Entities)";
			return false;
		}
		if (editorView)
		{
			editorView->reset();
			EditorView view;
			try
			{
				if (ReadEditorView(root, view))
				{
					*editorView = view;
				}
			}
			catch (const std::exception&)
			{
				// none: the scene is still read
			}
		}
		sceneName = root["Scene"]["Name"].as<std::string>(std::filesystem::path(filepath).stem().string());
		renderSettings = RenderSettings::Deserialize(root["RenderSettings"]);

		try
		{
			for (const YAML::Node& node : root["Entities"])
			{
				const EntityID id = node["ID"].as<uint64_t>(NoEntity);
				const EntityID parent = node["Parent"].as<uint64_t>(NoEntity);
				const EntityID entity = scene.CreateEntity(node["Name"].as<std::string>("Entity"), parent, id);
				ReadComponents(node, scene, entity, materialRefs);
			}
		}
		catch (const std::exception& e)
		{
			error = std::string("an entity could not be read: ") + e.what();
			return false;
		}
		return true;
	}

	std::string SerializePrefab(Scene& prefab, const std::string& name)
	{
		YAML::Emitter out;
		out << YAML::BeginMap;
		out << YAML::Key << "Prefab" << YAML::Value << YAML::BeginMap;
		out << YAML::Key << "Version" << YAML::Value << 1;
		out << YAML::Key << "Name" << YAML::Value << name;
		out << YAML::EndMap;
		out << YAML::Key << "Entities" << YAML::Value << YAML::BeginSeq;
		for (EntityID root : prefab.GetRoots())
		{
			WriteEntity(out, prefab, root);
		}
		out << YAML::EndSeq;
		out << YAML::EndMap;
		return std::string(out.c_str()) + "\n";
	}

	bool DeserializePrefab(const std::string& filepath, Scene& scene, EntityID parent,
		const std::function<EntityID(size_t)>& newId, std::unordered_map<EntityID, MaterialRef>& materialRefs,
		std::vector<EntityID>& created, std::string& error)
	{
		created.clear();
		YAML::Node root;
		try
		{
			root = AssetFiles::LoadYaml(filepath);
		}
		catch (const std::exception& e)
		{
			error = e.what();
			return false;
		}
		if (!root["Prefab"] || !root["Entities"] || !root["Entities"].IsSequence() || root["Entities"].size() == 0)
		{
			error = "not a prefab file (no Prefab and Entities)";
			return false;
		}
		std::unordered_map<EntityID, EntityID> newOf; // the file's IDs: the new ones
		try
		{
			for (const YAML::Node& node : root["Entities"])
			{
				const EntityID fileId = node["ID"].as<uint64_t>(NoEntity);
				const EntityID fileParent = node["Parent"].as<uint64_t>(NoEntity);
				auto parentIt = newOf.find(fileParent);
				const EntityID entityParent = created.empty() || parentIt == newOf.end() ? parent : parentIt->second;
				const EntityID entity = scene.CreateEntity(node["Name"].as<std::string>("Entity"), entityParent,
					newId ? newId(created.size()) : NoEntity);
				newOf[fileId] = entity;
				created.push_back(entity);
				ReadComponents(node, scene, entity, materialRefs);
			}
		}
		catch (const std::exception& e)
		{
			if (!created.empty())
			{
				scene.DestroyEntity(created.front());
			}
			created.clear();
			error = std::string("an entity could not be read: ") + e.what();
			return false;
		}
		// References between the prefab's entities: to their new IDs
		for (EntityID entity : created)
		{
			scene.RemapEntityReferences(entity, newOf);
		}
		return true;
	}
}
