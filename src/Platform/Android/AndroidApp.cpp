#include "AndroidApp.h"

#include <game-activity/native_app_glue/android_native_app_glue.h>
#include <jni.h>

#include <atomic>
#include <cstdint>
#include <sstream>


static android_app* s_App = nullptr;
static std::atomic<uint64_t> s_SurfaceSize{ 0 }; // width << 32 | height: written by the system's thread

static std::atomic<bool> s_GamepadsChanged{ true }; // (the first look finds those that were there at the start)

// MoravaActivity's listener
extern "C" JNIEXPORT void JNICALL Java_com_moravaengine_player_MoravaActivity_gamepadsChanged(JNIEnv*, jclass)
{
	s_GamepadsChanged.store(true);
}

static std::atomic<bool> s_Back{ false };

extern "C" JNIEXPORT void JNICALL Java_com_moravaengine_player_MoravaActivity_backPressed(JNIEnv*, jclass)
{
	s_Back.store(true);
}

// MoravaActivity.surfaceChanged
extern "C" JNIEXPORT void JNICALL Java_com_moravaengine_player_MoravaActivity_setSurfaceSize(JNIEnv*, jclass, jint width, jint height)
{
	s_SurfaceSize.store((uint64_t)(uint32_t)width << 32 | (uint32_t)height);
}

namespace AndroidApp
{
	// This thread's way into Java, for the time of one call
	class Java
	{
	public:
		Java()
		{
			JavaVM* vm = s_App->activity->vm;
			m_Attached = vm->GetEnv(reinterpret_cast<void**>(&m_Env), JNI_VERSION_1_6) != JNI_OK && vm->AttachCurrentThread(&m_Env, nullptr) == JNI_OK;
			if (m_Env)
			{
				m_Env->PushLocalFrame(16);
			}
		}

		~Java()
		{
			if (m_Env)
			{
				m_Env->ExceptionClear();
				m_Env->PopLocalFrame(nullptr);
			}
			if (m_Attached)
			{
				s_App->activity->vm->DetachCurrentThread();
			}
		}

		Java(const Java&) = delete;
		Java& operator=(const Java&) = delete;

		JNIEnv* operator->() const { return m_Env; }
		explicit operator bool() const { return m_Env != nullptr; }

		jobject Activity() const { return s_App->activity->javaGameActivity; }
		jmethodID Find(const char* name, const char* signature) const // (nullptr: the activity hasn't got it)
		{
			const jmethodID method = m_Env->GetMethodID(m_Env->GetObjectClass(Activity()), name, signature);
			m_Env->ExceptionClear();
			return method;
		}

		// Java's own UTF-8 writes characters above U+FFFF otherwise: the text goes as UTF-8 bytes
		jbyteArray ToBytes(const std::string& text) const
		{
			const jbyteArray bytes = m_Env->NewByteArray((jsize)text.size());
			m_Env->SetByteArrayRegion(bytes, 0, (jsize)text.size(), reinterpret_cast<const jbyte*>(text.data()));
			return bytes;
		}

		std::string ToString(jstring text) const // (nullptr: an empty one)
		{
			const char* characters = text ? m_Env->GetStringUTFChars(text, nullptr) : nullptr;
			const std::string result = characters ? characters : "";
			if (characters)
			{
				m_Env->ReleaseStringUTFChars(text, characters);
			}
			return result;
		}

	private:
		JNIEnv* m_Env = nullptr;
		bool m_Attached = false;
	};

	void Set(android_app* app)
	{
		s_App = app;
	}

	android_app* Get()
	{
		return s_App;
	}

	std::vector<std::string> GetArguments()
	{
		std::vector<std::string> arguments;
		Java java;
		const jmethodID method = java ? java.Find("getArguments", "()Ljava/lang/String;") : nullptr;
		if (method)
		{
			std::istringstream words(java.ToString(static_cast<jstring>(java->CallObjectMethod(java.Activity(), method))));
			for (std::string word; words >> word;)
			{
				arguments.push_back(word);
			}
		}
		return arguments;
	}

	bool ShowMessage(const std::string& title, const std::string& message, bool question)
	{
		if (!s_App || s_App->destroyRequested)
		{
			return false;
		}
		Java java;
		const jmethodID method = java ? java.Find("showMessage", "([B[BZ)Z") : nullptr;
		return method && java->CallBooleanMethod(java.Activity(), method, java.ToBytes(title), java.ToBytes(message), (jboolean)question);
	}

	static void Call(const char* name)
	{
		Java java;
		if (const jmethodID method = java ? java.Find(name, "()V") : nullptr)
		{
			java->CallVoidMethod(java.Activity(), method);
		}
	}

	void HideLoading()
	{
		Call("hideLoading");
	}

	void MoveToBack()
	{
		Call("moveToBack");
	}

	bool TakeBack()
	{
		return s_Back.exchange(false);
	}

	void GetSurfaceSize(int& width, int& height)
	{
		const uint64_t size = s_SurfaceSize.load();
		width = (int)(size >> 32);
		height = (int)(size & 0xFFFFFFFFu);
	}

	float GetRefreshRate()
	{
		Java java;
		const jmethodID method = java ? java.Find("getRefreshRate", "()F") : nullptr;
		return method ? java->CallFloatMethod(java.Activity(), method) : 0.0f;
	}

	std::vector<Gamepad> GetGamepads()
	{
		std::vector<Gamepad> gamepads;
		Java java;
		if (const jmethodID method = java ? java.Find("getGamepads", "()Ljava/lang/String;") : nullptr)
		{
			// A line for each: its number, a space, its name
			std::istringstream lines(java.ToString(static_cast<jstring>(java->CallObjectMethod(java.Activity(), method))));
			Gamepad gamepad;
			while (lines >> gamepad.Device && std::getline(lines >> std::ws, gamepad.Name))
			{
				gamepads.push_back(gamepad);
			}
		}
		return gamepads;
	}

	bool TakeGamepadsChanged()
	{
		return s_GamepadsChanged.exchange(false);
	}
}
