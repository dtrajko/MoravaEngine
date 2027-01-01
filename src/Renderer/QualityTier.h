#pragma once

#include <string>


/**
 * How much of the renderer's work a game asks of the computer (docs/engine/Game_Engine_Runtime_Guide.html, 11.4). High is
 * the scene as it was made in the editor. Ultra asks more of it, Medium and Low less, Mobile and Mobile Low least: what each
 * tier does to the scene's render settings is Quality::Apply. Auto is no tier: the game picks one for the GPU
 * (Quality::ChooseTier).
 *
 * The numbers are C#'s QualityLevel. In order, but for Auto: the two for phones came later.
 */
enum class QualityTier : int
{
	MobileLow = -3,
	Mobile = -2,
	Low = 0,
	Medium = 1,
	High = 2,
	Ultra = 3,
	Auto = -1,
};

inline const char* GetQualityTierName(QualityTier tier)
{
	switch (tier)
	{
		case QualityTier::MobileLow: return "MobileLow";
		case QualityTier::Mobile: return "Mobile";
		case QualityTier::Low:    return "Low";
		case QualityTier::Medium: return "Medium";
		case QualityTier::High:   return "High";
		case QualityTier::Ultra:  return "Ultra";
		case QualityTier::Auto:   return "Auto";
	}
	return "Auto";
}

inline bool IsMobileTier(QualityTier tier)
{
	return tier == QualityTier::MobileLow || tier == QualityTier::Mobile;
}

// False when the name is none of the tiers (Auto is one)
inline bool FindQualityTier(const std::string& name, QualityTier& tier)
{
	for (QualityTier candidate : { QualityTier::MobileLow, QualityTier::Mobile, QualityTier::Low, QualityTier::Medium, QualityTier::High, QualityTier::Ultra, QualityTier::Auto })
	{
		if (name == GetQualityTierName(candidate))
		{
			tier = candidate;
			return true;
		}
	}
	return false;
}
