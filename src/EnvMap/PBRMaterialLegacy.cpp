#include "PBRMaterialLegacy.h"

#include "Core/Util.h"
#include "Material/MaterialLibraryLegacy.h"


PBRMaterialLegacy::PBRMaterialLegacy()
{
	m_Name = MaterialLibraryLegacy::NewMaterialName();
	m_UUID = NewMaterialUUID();
}

PBRMaterialLegacy::PBRMaterialLegacy(std::string name)
{
	m_Name = name;
	m_UUID = NewMaterialUUID();
}

PBRMaterialLegacy::PBRMaterialLegacy(std::string name, H2M::RefH2M<PBRMaterialLegacy> other)
	: PBRMaterialLegacy(name)
{
	m_AlbedoInput = other->m_AlbedoInput;
	m_NormalInput = other->m_NormalInput;
	m_MetalnessInput = other->m_MetalnessInput;
	m_RoughnessInput = other->m_RoughnessInput;
	m_EmissiveInput = other->m_EmissiveInput;
	m_AOInput = other->m_AOInput;
	m_TilingFactor = other->m_TilingFactor;
}

MaterialUUID PBRMaterialLegacy::NewMaterialUUID()
{
	return Util::randomString(10);
}
