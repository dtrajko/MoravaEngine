// The application's files on Android (Core/AppFiles.h): the pack is an asset in the APK, stored there uncompressed and read in place;
// what the app writes goes into its own storage, which the system removes with the app

#include "AndroidApp.h"

#include "Core/AppFiles.h"
#include "Core/Log.h"

#include <android/asset_manager.h>
#include <game-activity/native_app_glue/android_native_app_glue.h>

#include <unistd.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <streambuf>


namespace AppFiles
{
	// A part of a file, read at any place of it
	class FilePartBuffer final : public std::streambuf
	{
	public:
		FilePartBuffer(int file, off64_t start, off64_t size) : m_File(file), m_Start(start), m_Size(size) {}
		~FilePartBuffer() override { close(m_File); }

		FilePartBuffer(const FilePartBuffer&) = delete;
		FilePartBuffer& operator=(const FilePartBuffer&) = delete;

	protected:
		int_type underflow() override
		{
			const std::streamsize read = Read(m_Buffer.data(), (std::streamsize)m_Buffer.size());
			if (read <= 0)
			{
				return traits_type::eof();
			}
			setg(m_Buffer.data(), m_Buffer.data(), m_Buffer.data() + read);
			return traits_type::to_int_type(*gptr());
		}

		std::streamsize xsgetn(char* out, std::streamsize count) override
		{
			std::streamsize done = std::min<std::streamsize>(count, egptr() - gptr()); // what is in the buffer
			std::copy_n(gptr(), done, out);
			gbump((int)done);
			while (done < count) // the rest straight to its place
			{
				const std::streamsize read = Read(out + done, count - done);
				if (read <= 0)
				{
					break;
				}
				done += read;
			}
			return done;
		}

		pos_type seekoff(off_type offset, std::ios_base::seekdir direction, std::ios_base::openmode) override
		{
			const off64_t here = m_Next - (egptr() - gptr());
			const off64_t base = direction == std::ios_base::beg ? 0 : direction == std::ios_base::end ? m_Size : here;
			const off64_t place = base + offset;
			if (place < 0 || place > m_Size)
			{
				return pos_type(off_type(-1));
			}
			if (place != here)
			{
				m_Next = place;
				setg(nullptr, nullptr, nullptr);
			}
			return pos_type(place);
		}

		pos_type seekpos(pos_type position, std::ios_base::openmode mode) override
		{
			return seekoff(off_type(position), std::ios_base::beg, mode);
		}

	private:
		std::streamsize Read(char* out, std::streamsize count)
		{
			count = (std::streamsize)std::min<off64_t>(count, m_Size - m_Next);
			const std::streamsize read = count > 0 ? TEMP_FAILURE_RETRY(pread64(m_File, out, (size_t)count, m_Start + m_Next)) : 0;
			m_Next += std::max<std::streamsize>(read, 0);
			return read;
		}

		int m_File;
		off64_t m_Start, m_Size;
		off64_t m_Next = 0; // the place after what is in the buffer
		std::array<char, 16 * 1024> m_Buffer;
	};

	class FilePartStream final : public std::istream
	{
	public:
		FilePartStream(int file, off64_t start, off64_t size) : std::istream(nullptr), m_Part(file, start, size) { rdbuf(&m_Part); }

	private:
		FilePartBuffer m_Part;
	};

	std::string GetWritableFolder(Folder)
	{
		const char* folder = AndroidApp::Get()->activity->internalDataPath; // (both in one: the system's backup decides what it takes along)
		return folder ? folder : std::string();
	}

	std::string FindInstalledPack(const char* name)
	{
		AAsset* asset = AAssetManager_open(AndroidApp::Get()->activity->assetManager, name, AASSET_MODE_UNKNOWN);
		if (!asset)
		{
			return std::string();
		}
		AAsset_close(asset);
		return name;
	}

	std::unique_ptr<std::istream> OpenPack(const std::string& file)
	{
		if (AAsset* asset = AAssetManager_open(AndroidApp::Get()->activity->assetManager, file.c_str(), AASSET_MODE_UNKNOWN))
		{
			off64_t start = 0, size = 0;
			const int descriptor = AAsset_openFileDescriptor64(asset, &start, &size);
			AAsset_close(asset);
			if (descriptor < 0)
			{
				Log::GetLogger()->error("Assets: '{0}' is compressed in the app's package: it must be stored as it is", file);
				return nullptr;
			}
			return std::make_unique<FilePartStream>(descriptor, start, size);
		}
		auto in = std::make_unique<std::ifstream>(std::filesystem::u8path(file), std::ios::binary); // (--pack: one copied to the phone for a test)
		return *in ? std::move(in) : nullptr;
	}
}
