#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>


namespace RHI::WebGPU
{
	/**
	 * What Dawn compiles for this GPU (shaders for the driver, pipelines), kept in files between runs: with Direct3D 12 the
	 * pipelines took about 11 s at every start without it. Dawn asks with a key that holds everything the result depends on
	 * (the shader, the pipeline's state, the GPU, its driver, Dawn's version), so a file is never out of date, only unused.
	 *
	 * A file per key, named after the key's hash: the key again (two keys can share a hash), the data and its checksum. A
	 * file that is damaged or belongs to another key counts as none: Dawn compiles and stores it again.
	 * Called by Dawn, also from its own threads.
	 */
	class PipelineCache
	{
	public:
		// Files are kept in this folder (made when the first is stored). Too many of them: the oldest are deleted
		explicit PipelineCache(const std::string& folder);

		// The data's size, 0: none; copied to value when there is room for it (Dawn asks for the size first)
		size_t Load(const uint8_t* key, size_t keySize, uint8_t* value, size_t valueSize) const;
		void Store(const uint8_t* key, size_t keySize, const uint8_t* value, size_t valueSize) const;

	private:
		std::filesystem::path GetFile(const uint8_t* key, size_t keySize) const;

		std::filesystem::path m_Folder;
	};
}
