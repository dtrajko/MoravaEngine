/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "Layer.h"

#include "Core/Log.h"


namespace H2M
{

	Layer::Layer(const std::string& debugName)
		: m_DebugName(debugName)
	{
		Log::GetLogger()->info("Loading layer '{0}'", m_DebugName);
	}

	Layer::~Layer() {}

}
