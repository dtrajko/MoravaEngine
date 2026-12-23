/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#pragma once

#include "EntityLegacy.h"


namespace H2M
{

	class ScriptableEntityLegacy
	{
	public:
		virtual ~ScriptableEntityLegacy() {}

		template<typename T>
		T& GetComponent()
		{
			return m_Entity.GetComponent<T>();
		}
	protected:
		virtual void OnCreate() {}
		virtual void OnDestroy() {}
		virtual void OnUpdate(Timestep ts) {}

	private:
		EntityLegacy m_Entity;
		friend class SceneLegacy;
	};

}
