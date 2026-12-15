#include "ScriptRuntime.h"

#include "ScriptHost.h"

#include "EnvMapVulkan/EnvMapVulkanScene.h"

#include "Core/CpuStats.h"
#include "Core/Log.h"

#include <chrono>
#include <set>


// The entities with a script, in the order the Scene Hierarchy shows them: the order their scripts are made and called in
static void CollectScripted(const EnvMapVulkanScene& scene, const std::vector<EnvMapVulkanEntityID>& entities, std::vector<EnvMapVulkanEntityID>& out)
{
	for (EnvMapVulkanEntityID entity : entities)
	{
		if (scene.Has<ScriptComponent>(entity))
		{
			out.push_back(entity);
		}
		CollectScripted(scene, scene.GetChildren(entity), out);
	}
}

static std::string EntityName(const EnvMapVulkanScene& scene, EnvMapVulkanEntityID entity)
{
	const NameComponent* name = scene.TryGet<NameComponent>(entity);
	return name ? name->Name : std::to_string(entity);
}

void ScriptRuntime::Start(EnvMapVulkanScene& scene)
{
	Stop();
	m_ExceptionCount = 0;
	m_LastException.clear();
	m_Scene = &scene; // also without scripts now: a prefab placed later may bring some

	std::vector<EnvMapVulkanEntityID> scripted;
	CollectScripted(scene, scene.GetRoots(), scripted);
	CreateInstances(scripted, true);
}

void ScriptRuntime::AddEntities(const std::vector<EnvMapVulkanEntityID>& entities)
{
	if (!m_Scene)
	{
		return;
	}
	std::vector<EnvMapVulkanEntityID> scripted;
	for (EnvMapVulkanEntityID entity : entities)
	{
		if (m_Scene->Has<ScriptComponent>(entity))
		{
			scripted.push_back(entity);
		}
	}
	CreateInstances(scripted, false);
}

void ScriptRuntime::CreateInstances(const std::vector<EnvMapVulkanEntityID>& scripted, bool atStart)
{
	if (scripted.empty())
	{
		return;
	}
	EnvMapVulkanScene& scene = *m_Scene;
	if (!ScriptHost::IsGameAssemblyLoaded())
	{
		Log::GetLogger()->error("Scripts: {0} entities have a script, but no game assembly is loaded ({1}): they don't run", scripted.size(),
			ScriptHost::IsAvailable() ? "Project Settings: Script Assembly" : "C# scripting isn't available");
		return;
	}

	// First every instance, then their fields (a field can refer to another entity's script), then each OnCreate
	const size_t first = m_Instances.size();
	std::set<std::string> classes;
	for (EnvMapVulkanEntityID entity : scripted)
	{
		const ScriptComponent& script = scene.Get<ScriptComponent>(entity);
		if (script.ClassName.empty())
		{
			Log::GetLogger()->warn("Scripts: '{0}' has a Script without a class: skipped", EntityName(scene, entity));
			continue;
		}
		if (!ScriptHost::FindClass(script.ClassName))
		{
			Log::GetLogger()->error("Scripts: '{0}' has the script '{1}', which isn't in the game's assembly (renamed, or not built yet)",
				EntityName(scene, entity), script.ClassName);
			continue;
		}
		void* handle = ScriptHost::CreateInstance(script.ClassName, entity);
		if (!handle)
		{
			continue; // C# logged why (its constructor threw)
		}
		m_ByEntity[entity] = m_Instances.size();
		Instance instance;
		instance.Entity = entity;
		instance.Handle = handle;
		instance.ClassName = script.ClassName;
		instance.Class = FindClassTime(script.ClassName);
		m_Instances.push_back(std::move(instance));
		classes.insert(script.ClassName);
	}
	const size_t end = m_Instances.size();
	for (size_t i = first; i < end; i++)
	{
		ApplyFields(m_Instances[i], scene.Get<ScriptComponent>(m_Instances[i].Entity));
	}
	if (atStart)
	{
		Log::GetLogger()->info("Scripts: {0} instance(s) of {1} class(es)", m_Instances.size(), classes.size());
	}
	// An OnCreate that places a prefab makes its instances (and calls their OnCreate) before it returns: not again here
	for (size_t i = first; i < end; i++)
	{
		if (!ScriptHost::InvokeCreate(m_Instances[i].Handle))
		{
			Threw(m_Instances[i], "OnCreate");
		}
	}
}

void ScriptRuntime::Stop()
{
	for (const Instance& instance : m_Instances)
	{
		ScriptHost::DestroyInstance(instance.Handle);
	}
	m_Instances.clear();
	m_ByEntity.clear();
	m_ClassTimes.clear();
	m_MissingMethods.clear();
	m_Scene = nullptr;
}

void ScriptRuntime::ApplyFields(const Instance& instance, const ScriptComponent& script)
{
	const ScriptClass* scriptClass = ScriptHost::FindClass(instance.ClassName);
	if (!scriptClass)
	{
		return;
	}
	for (const ScriptComponent::Field& stored : script.Fields)
	{
		const ScriptFieldInfo* field = scriptClass->FindField(stored.Name);
		if (!field)
		{
			Log::GetLogger()->warn("Scripts: '{0}' sets {1}.{2}, which the class doesn't have (any more): not used", EntityName(*m_Scene, instance.Entity),
				scriptClass->GetShortName(), stored.Name);
			continue;
		}
		ScriptFieldValue value;
		if (!stored.Value.ConvertTo(field->Type, value))
		{
			Log::GetLogger()->warn("Scripts: '{0}' sets {1}.{2} to a {3} value, but the field's type is {4} now: not used", EntityName(*m_Scene, instance.Entity),
				scriptClass->GetShortName(), stored.Name, ScriptFieldValue::GetTypeName(stored.Value.Type), field->TypeName);
			continue;
		}
		if (value.Type == ScriptFieldType::Entity && value.Entity != NoEntity && !m_Scene->Exists(value.Entity))
		{
			Log::GetLogger()->warn("Scripts: '{0}': {1}.{2} refers to an entity that isn't in the scene (removed): it stays null",
				EntityName(*m_Scene, instance.Entity), scriptClass->GetShortName(), stored.Name);
			value.Entity = NoEntity;
		}
		ScriptHost::SetField(instance.Handle, *field, value);
	}
}

size_t ScriptRuntime::FindClassTime(const std::string& className)
{
	for (size_t i = 0; i < m_ClassTimes.size(); i++)
	{
		if (m_ClassTimes[i].Name == className)
		{
			return i;
		}
	}
	m_ClassTimes.push_back({ className });
	return m_ClassTimes.size() - 1;
}

void ScriptRuntime::ReportClassTimes(const char* stage)
{
	for (ClassTime& time : m_ClassTimes)
	{
		CpuStats::Add(time.Name.c_str(), time.Ms, stage);
		time.Ms = 0.0;
	}
}

// The update loops call the instances there were when they began: one a script places in them starts in the next update
// (its OnCreate has run). They go by index, as an instance placed during a call may move the others in memory

void ScriptRuntime::FixedUpdate(float fixedStep)
{
	const size_t count = m_Instances.size();
	auto last = std::chrono::steady_clock::now();
	for (size_t i = 0; i < count; i++)
	{
		if (!ScriptHost::InvokeFixedUpdate(m_Instances[i].Handle, fixedStep))
		{
			Threw(m_Instances[i], "OnFixedUpdate");
		}
		const auto now = std::chrono::steady_clock::now();
		m_ClassTimes[m_Instances[i].Class].Ms += std::chrono::duration<double, std::milli>(now - last).count();
		last = now;
	}
	ReportClassTimes(CpuStats::StageScriptsFixedUpdate);
}

void ScriptRuntime::Update(float frameTime)
{
	const size_t count = m_Instances.size();
	auto last = std::chrono::steady_clock::now();
	for (size_t i = 0; i < count; i++)
	{
		if (!ScriptHost::InvokeUpdate(m_Instances[i].Handle, frameTime))
		{
			Threw(m_Instances[i], "OnUpdate");
		}
		const auto now = std::chrono::steady_clock::now();
		m_ClassTimes[m_Instances[i].Class].Ms += std::chrono::duration<double, std::milli>(now - last).count();
		last = now;
	}
	ReportClassTimes(CpuStats::StageScriptsUpdate);
}

void ScriptRuntime::DispatchEvents(const std::vector<ScenePhysics::Event>& events)
{
	if (m_Instances.empty())
	{
		return;
	}
	for (const ScenePhysics::Event& event : events)
	{
		ScriptCollisionKind kind = ScriptCollisionKind::CollisionEnter;
		const char* method = "OnCollisionEnter";
		switch (event.Type)
		{
		case ScenePhysics::EventType::CollisionEnter: kind = ScriptCollisionKind::CollisionEnter; method = "OnCollisionEnter"; break;
		case ScenePhysics::EventType::CollisionExit:  kind = ScriptCollisionKind::CollisionExit; method = "OnCollisionExit"; break;
		case ScenePhysics::EventType::TriggerEnter:   kind = ScriptCollisionKind::TriggerEnter; method = "OnTriggerEnter"; break;
		case ScenePhysics::EventType::TriggerExit:    kind = ScriptCollisionKind::TriggerExit; method = "OnTriggerExit"; break;
		}
		// Each side gets the other one; the normal points from the receiving entity towards the other. By index: a call
		// that places a prefab may move the instances in memory
		if (const Instance* instance = Find(event.Entity))
		{
			const size_t index = size_t(instance - m_Instances.data());
			if (!ScriptHost::InvokeCollision(instance->Handle, kind, event.Other, event.Point, event.Normal))
			{
				Threw(m_Instances[index], method);
			}
		}
		if (const Instance* instance = Find(event.Other))
		{
			const size_t index = size_t(instance - m_Instances.data());
			if (!ScriptHost::InvokeCollision(instance->Handle, kind, event.Entity, event.Point, -event.Normal))
			{
				Threw(m_Instances[index], method);
			}
		}
	}
}

void ScriptRuntime::DispatchAnimationEvents(const std::vector<SceneAnimation::Event>& events)
{
	for (const SceneAnimation::Event& event : events)
	{
		if (const Instance* instance = Find(event.Entity))
		{
			const size_t index = size_t(instance - m_Instances.data());
			if (!ScriptHost::InvokeAnimationEvent(instance->Handle, event.Name, event.State))
			{
				Threw(m_Instances[index], "OnAnimationEvent");
			}
		}
	}
}

void ScriptRuntime::CallUIMethod(EnvMapVulkanEntityID element, EnvMapVulkanEntityID target, const std::string& method, const float* value,
	const int32_t* choice)
{
	// The target's script, or the first script from the element up to its canvas that has the method
	std::vector<EnvMapVulkanEntityID> candidates;
	if (target != NoEntity)
	{
		candidates.push_back(target);
	}
	else
	{
		for (EnvMapVulkanEntityID id = element; id != NoEntity; id = m_Scene->GetParent(id))
		{
			candidates.push_back(id);
			if (m_Scene->Has<UICanvasComponent>(id))
			{
				break;
			}
		}
	}
	for (EnvMapVulkanEntityID candidate : candidates)
	{
		const Instance* instance = Find(candidate);
		if (!instance)
		{
			continue;
		}
		const size_t index = size_t(instance - m_Instances.data());
		const int result = value ? ScriptHost::InvokeMethodFloat(instance->Handle, method, *value) :
			choice ? ScriptHost::InvokeMethodInt(instance->Handle, method, *choice) : ScriptHost::InvokeMethod(instance->Handle, method);
		if (result == 2)
		{
			continue; // not this script's
		}
		if (result != 0)
		{
			Threw(m_Instances[index], method.c_str());
		}
		return;
	}
	if (m_MissingMethods.insert({ element, method }).second)
	{
		const char* what = value ? "slider" : choice ? "drop-down" : "button";
		const std::string where = target != NoEntity ? "its target '" + EntityName(*m_Scene, target) + "'" :
			std::string("the ") + what + " and its parents up to the canvas";
		Log::GetLogger()->error("UI: the {0} '{1}' calls {2}(), but no script of {3} has a method {2} {4}", what,
			EntityName(*m_Scene, element), method, where, value ? "with one float parameter" : choice ? "with one int parameter" : "without parameters");
	}
}

void ScriptRuntime::DispatchButtonClicks(const std::vector<SceneUI::Click>& clicks)
{
	for (const SceneUI::Click& click : clicks)
	{
		const UIButtonComponent* button = m_Scene ? m_Scene->TryGet<UIButtonComponent>(click.Button) : nullptr;
		if (!button)
		{
			continue;
		}
		const std::string method = button->OnClickMethod; // a copy: the method may change the button
		if (!method.empty())
		{
			CallUIMethod(click.Button, button->OnClickTarget, method, nullptr);
		}
		if (m_Scene->Exists(click.Button) && !ScriptHost::InvokeButtonClicked(click.Button))
		{
			Threw("UIButton.Clicked", click.Button);
		}
	}
}

void ScriptRuntime::DispatchSliderChanges(const std::vector<SceneUI::ValueChange>& changes)
{
	for (const SceneUI::ValueChange& change : changes)
	{
		const UISliderComponent* slider = m_Scene ? m_Scene->TryGet<UISliderComponent>(change.Slider) : nullptr;
		if (!slider)
		{
			continue;
		}
		const std::string method = slider->OnValueChangedMethod; // a copy: the method may change the slider
		if (!method.empty())
		{
			CallUIMethod(change.Slider, slider->OnValueChangedTarget, method, &change.Value);
		}
		if (m_Scene->Exists(change.Slider) && !ScriptHost::InvokeSliderChanged(change.Slider, change.Value))
		{
			Threw("UISlider.ValueChanged", change.Slider);
		}
	}
}

void ScriptRuntime::DispatchDropdownChanges(const std::vector<SceneUI::DropdownChange>& changes)
{
	for (const SceneUI::DropdownChange& change : changes)
	{
		const UIDropdownComponent* dropdown = m_Scene ? m_Scene->TryGet<UIDropdownComponent>(change.Dropdown) : nullptr;
		if (!dropdown)
		{
			continue;
		}
		const std::string method = dropdown->OnValueChangedMethod; // a copy: the method may change the drop-down
		const int32_t value = change.Value;
		if (!method.empty())
		{
			CallUIMethod(change.Dropdown, dropdown->OnValueChangedTarget, method, nullptr, &value);
		}
		if (m_Scene->Exists(change.Dropdown) && !ScriptHost::InvokeDropdownChanged(change.Dropdown, value))
		{
			Threw("UIDropdown.ValueChanged", change.Dropdown);
		}
	}
}

void ScriptRuntime::RemoveDestroyed()
{
	if (!m_Scene)
	{
		return;
	}
	bool removed = false;
	for (size_t i = 0; i < m_Instances.size();)
	{
		if (m_Scene->Exists(m_Instances[i].Entity))
		{
			i++;
			continue;
		}
		ScriptHost::DestroyInstance(m_Instances[i].Handle);
		m_Instances.erase(m_Instances.begin() + i);
		removed = true;
	}
	if (removed)
	{
		m_ByEntity.clear();
		for (size_t i = 0; i < m_Instances.size(); i++)
		{
			m_ByEntity[m_Instances[i].Entity] = i;
		}
	}
}

void* ScriptRuntime::GetInstance(EnvMapVulkanEntityID entity) const
{
	const Instance* instance = Find(entity);
	return instance ? instance->Handle : nullptr;
}

const ScriptRuntime::Instance* ScriptRuntime::Find(EnvMapVulkanEntityID entity) const
{
	auto found = m_ByEntity.find(entity);
	return found != m_ByEntity.end() ? &m_Instances[found->second] : nullptr;
}

void ScriptRuntime::Threw(const std::string& what, EnvMapVulkanEntityID entity)
{
	m_ExceptionCount++;
	m_LastException = what;
	Log::GetLogger()->error("Script error: {0} on '{1}' threw an exception (above, with the file and line)", what,
		m_Scene ? EntityName(*m_Scene, entity) : std::to_string(entity));
}

void ScriptRuntime::Threw(const Instance& instance, const char* method)
{
	m_ExceptionCount++;
	m_LastException = instance.ClassName + "." + method;
	instance.ExceptionCount++;
	instance.LastExceptionMethod = method;
	Log::GetLogger()->error("Script error: {0} on '{1}' threw an exception (above, with the file and line)", m_LastException,
		m_Scene ? EntityName(*m_Scene, instance.Entity) : std::to_string(instance.Entity));
}
