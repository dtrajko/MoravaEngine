/**
 * @package H2M (Hazel to Morava)
 * @author  Yan Chernikov (TheCherno)
 * @licence Apache License 2.0
 */

#include "UserPreferences.h"

#include "Core/Log.h"


namespace H2M
{

	UserPreferencesSerializer::UserPreferencesSerializer(const Ref<UserPreferences>& preferences)
	{
		Log::GetLogger()->warn("UserPreferencesSerializer::UserPreferencesSerializer: Method not yet implemented!");
	}

	UserPreferencesSerializer::~UserPreferencesSerializer()
	{
		Log::GetLogger()->warn("UserPreferencesSerializer::~UserPreferencesSerializer: Method not yet implemented!");
	}

	void UserPreferencesSerializer::Serialize(const std::filesystem::path& filepath)
	{
		Log::GetLogger()->warn("UserPreferencesSerializer::Serialize: Method not yet implemented!");
	}

	void UserPreferencesSerializer::Deserialize(const std::filesystem::path& filepath)
	{
		Log::GetLogger()->warn("UserPreferencesSerializer::Deserialize: Method not yet implemented!");
	}

}
