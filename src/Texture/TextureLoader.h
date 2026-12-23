#pragma once

#include "Texture/MoravaTexture.h"

#include <map>
#include <string>


class TextureLoader
{
public:
	TextureLoader();
	static TextureLoader* Get();
	Ref<MoravaTexture> GetTexture(const char* fileLoc, bool flipVert, bool force);
	Ref<MoravaTexture> GetTexture(const char* fileLoc, bool flipVert, GLenum filter, bool force);
	void Print();
	void Clean();
	~TextureLoader();

private:
	static TextureLoader* s_Instance;
	std::map<std::string, Ref<MoravaTexture>> m_Textures;

};
