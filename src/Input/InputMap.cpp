#include "InputMap.h"
#include "InputBackend.h"
#include "Assets/AssetFiles.h"

#include "Core/Log.h"
#include "Core/SafeFile.h"

#include <yaml-cpp/yaml.h>

#include <utility>


// The names input files use: keys, mouse buttons, gamepad buttons and axes
struct InputName
{
	const char* Name;
	int Code;

	template<typename T>
	constexpr InputName(const char* name, T code) : Name(name), Code((int)code) {}
};

static const InputName s_KeyNames[] =
{
	{ "Space", KeyCode::Space }, { "Enter", KeyCode::Enter }, { "Escape", KeyCode::Escape }, { "Tab", KeyCode::Tab },
	{ "Backspace", KeyCode::Backspace }, { "Up", KeyCode::Up }, { "Down", KeyCode::Down }, { "Left", KeyCode::Left },
	{ "Right", KeyCode::Right }, { "LeftShift", KeyCode::LeftShift }, { "RightShift", KeyCode::RightShift },
	{ "LeftControl", KeyCode::LeftControl }, { "RightControl", KeyCode::RightControl }, { "LeftAlt", KeyCode::LeftAlt },
	{ "RightAlt", KeyCode::RightAlt }, { "Insert", KeyCode::Insert }, { "Delete", KeyCode::Delete }, { "Home", KeyCode::Home },
	{ "End", KeyCode::End }, { "PageUp", KeyCode::PageUp }, { "PageDown", KeyCode::PageDown },
	{ "Minus", KeyCode::Minus }, { "Equal", KeyCode::Equal }, { "Comma", KeyCode::Comma }, { "Period", KeyCode::Period },
	{ "Slash", KeyCode::Slash }, { "Semicolon", KeyCode::Semicolon }, { "Apostrophe", KeyCode::Apostrophe },
	{ "LeftBracket", KeyCode::LeftBracket }, { "RightBracket", KeyCode::RightBracket }, { "Backslash", KeyCode::Backslash },
	{ "GraveAccent", KeyCode::GraveAccent }, { "KeypadEnter", KeyCode::KPEnter }, { "KeypadAdd", KeyCode::KPAdd },
	{ "KeypadSubtract", KeyCode::KPSubtract },
};

static const InputName s_MouseNames[] =
{
	{ "Left", MouseCode::ButtonLeft }, { "Right", MouseCode::ButtonRight }, { "Middle", MouseCode::ButtonMiddle },
};

static const InputName s_GamepadButtonNames[] =
{
	{ "A", GamepadButton::A }, { "B", GamepadButton::B }, { "X", GamepadButton::X }, { "Y", GamepadButton::Y },
	{ "LeftBumper", GamepadButton::LeftBumper }, { "RightBumper", GamepadButton::RightBumper },
	{ "Back", GamepadButton::Back }, { "Start", GamepadButton::Start }, { "Guide", GamepadButton::Guide },
	{ "LeftThumb", GamepadButton::LeftThumb }, { "RightThumb", GamepadButton::RightThumb },
	{ "DPadUp", GamepadButton::DPadUp }, { "DPadRight", GamepadButton::DPadRight },
	{ "DPadDown", GamepadButton::DPadDown }, { "DPadLeft", GamepadButton::DPadLeft },
};

static const InputName s_GamepadAxisNames[] =
{
	{ "LeftStickX", GamepadAxis::LeftX }, { "LeftStickY", GamepadAxis::LeftY }, { "RightStickX", GamepadAxis::RightX },
	{ "RightStickY", GamepadAxis::RightY }, { "LeftTrigger", GamepadAxis::LeftTrigger },
	{ "RightTrigger", GamepadAxis::RightTrigger },
};

static const InputName s_GamepadStickNames[] = { { "LeftStick", 0 }, { "RightStick", 1 } };

template<size_t N>
static int FindCode(const InputName (&names)[N], const std::string& name)
{
	for (const InputName& entry : names)
	{
		if (name == entry.Name)
		{
			return entry.Code;
		}
	}
	return -1;
}

template<size_t N>
static const char* FindName(const InputName (&names)[N], int code)
{
	for (const InputName& entry : names)
	{
		if (code == entry.Code)
		{
			return entry.Name;
		}
	}
	return nullptr;
}

int InputMap::FindKey(const std::string& name)
{
	// Letters and digits are their own names (a KeyCode is their ASCII code)
	if (name.size() == 1 && ((name[0] >= 'A' && name[0] <= 'Z') || (name[0] >= '0' && name[0] <= '9')))
	{
		return name[0];
	}
	if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z')
	{
		return name[0] - 'a' + 'A';
	}
	if (name.size() >= 2 && name[0] == 'F' && name.find_first_not_of("0123456789", 1) == std::string::npos)
	{
		const int number = std::stoi(name.substr(1));
		return (number >= 1 && number <= 12) ? (int)KeyCode::F1 + number - 1 : -1;
	}
	if (name.size() == 7 && name.compare(0, 6, "Keypad") == 0 && name[6] >= '0' && name[6] <= '9')
	{
		return (int)KeyCode::KP0 + (name[6] - '0');
	}
	return FindCode(s_KeyNames, name);
}

const char* InputMap::GetKeyName(int key)
{
	static const char* letters[] = { "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S",
		"T", "U", "V", "W", "X", "Y", "Z" };
	static const char* digits[] = { "0", "1", "2", "3", "4", "5", "6", "7", "8", "9" };
	static const char* functionKeys[] = { "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12" };
	static const char* keypad[] = { "Keypad0", "Keypad1", "Keypad2", "Keypad3", "Keypad4", "Keypad5", "Keypad6", "Keypad7",
		"Keypad8", "Keypad9" };
	if (key >= (int)KeyCode::A && key <= (int)KeyCode::Z)   return letters[key - (int)KeyCode::A];
	if (key >= (int)KeyCode::D0 && key <= (int)KeyCode::D9)   return digits[key - (int)KeyCode::D0];
	if (key >= (int)KeyCode::F1 && key <= (int)KeyCode::F12) return functionKeys[key - (int)KeyCode::F1];
	if (key >= (int)KeyCode::KP0 && key <= (int)KeyCode::KP9) return keypad[key - (int)KeyCode::KP0];
	const char* name = FindName(s_KeyNames, key);
	return name ? name : "?";
}

const char* InputMap::GetTypeName(InputActionType type)
{
	switch (type)
	{
		case InputActionType::Button: return "Button";
		case InputActionType::Axis1D: return "Axis1D";
		case InputActionType::Axis2D: return "Axis2D";
	}
	return "?";
}

const InputAction* InputMap::Find(const std::string& name) const
{
	for (const InputAction& action : Actions)
	{
		if (action.Name == name)
		{
			return &action;
		}
	}
	return nullptr;
}

bool InputMap::BindsKey(KeyCode code) const
{
	const int key = (int)code;
	for (const InputAction& action : Actions)
	{
		for (const InputBinding& binding : action.Bindings)
		{
			if (binding.Source == InputBindingSource::Key ? binding.Code == key :
				binding.Source == InputBindingSource::Composite && (binding.Up == key || binding.Down == key || binding.Left == key || binding.Right == key))
			{
				return true;
			}
		}
	}
	return false;
}

// A name of the input files as a player reads it: "LeftShift" is "Left Shift", "Keypad0" "Keypad 0"
static std::string Spaced(const char* name)
{
	std::string text;
	for (size_t i = 0; name && name[i]; i++)
	{
		const char c = name[i];
		const char previous = i > 0 ? name[i - 1] : 0;
		const bool upper = c >= 'A' && c <= 'Z', digit = c >= '0' && c <= '9';
		const bool previousLower = previous >= 'a' && previous <= 'z';
		if (i > 0 && previousLower && (upper || digit))
		{
			text += ' ';
		}
		text += c;
	}
	return text;
}

int* InputMap::GetCompositeKey(InputBinding& binding, InputBindingPart part)
{
	if (binding.Source != InputBindingSource::Composite)
	{
		return nullptr;
	}
	switch (part)
	{
		case InputBindingPart::Up:    return &binding.Up;
		case InputBindingPart::Down:  return &binding.Down;
		case InputBindingPart::Left:  return &binding.Left;
		case InputBindingPart::Right: return &binding.Right;
		case InputBindingPart::Whole: break;
	}
	return nullptr;
}

std::string InputMap::DescribeBinding(const InputBinding& binding, InputBindingPart part)
{
	switch (binding.Source)
	{
		case InputBindingSource::Key:
			return Spaced(GetKeyName(binding.Code));
		case InputBindingSource::Composite:
		{
			if (part != InputBindingPart::Whole)
			{
				InputBinding copy = binding;
				const int key = *GetCompositeKey(copy, part);
				return key >= 0 ? Spaced(GetKeyName(key)) : std::string();
			}
			std::string text;
			for (int key : { binding.Up, binding.Down, binding.Left, binding.Right })
			{
				if (key >= 0)
				{
					text += (text.empty() ? "" : ", ") + Spaced(GetKeyName(key));
				}
			}
			return text;
		}
		case InputBindingSource::MouseButton:
		{
			const char* name = FindName(s_MouseNames, binding.Code);
			return std::string("Mouse ") + (name ? name : "?");
		}
		case InputBindingSource::MouseDelta:
			return "Mouse";
		case InputBindingSource::MouseWheel:
			return "Mouse Wheel";
		case InputBindingSource::GamepadButton:
			return "Gamepad " + Spaced(FindName(s_GamepadButtonNames, binding.Code));
		case InputBindingSource::GamepadAxis:
			return "Gamepad " + Spaced(FindName(s_GamepadAxisNames, binding.Code));
		case InputBindingSource::GamepadStick:
			return "Gamepad " + Spaced(FindName(s_GamepadStickNames, binding.Code));
		case InputBindingSource::GamepadDPad:
			return "Gamepad D-Pad";
		case InputBindingSource::Touch:
			return "Touch " + Spaced(binding.Control.c_str());
	}
	return "?";
}

InputDevice InputMap::GetDevice(const InputBinding& binding)
{
	switch (binding.Source)
	{
		case InputBindingSource::Key:
		case InputBindingSource::Composite:
			return InputDevice::Keyboard;
		case InputBindingSource::MouseButton:
		case InputBindingSource::MouseDelta:
		case InputBindingSource::MouseWheel:
			return InputDevice::Mouse;
		case InputBindingSource::Touch:
			return InputDevice::Touch;
		default:
			return InputDevice::Gamepad;
	}
}

// ---- Reading and writing

// A key of a composite: -1 when the node doesn't name one; false when it names a key that doesn't exist
static bool ReadCompositeKey(const YAML::Node& node, const char* field, int& key, std::string& error)
{
	if (!node[field])
	{
		return true;
	}
	const std::string name = node[field].as<std::string>();
	key = InputMap::FindKey(name);
	if (key < 0)
	{
		error = "no key is called '" + name + "'";
		return false;
	}
	return true;
}

bool InputMap::ReadBinding(const YAML::Node& node, InputBinding& binding, std::string& error)
{
	if (!node.IsMap())
	{
		error = "a binding is a map, like { Key: Space }";
		return false;
	}
	if (const YAML::Node key = node["Key"])
	{
		binding.Source = InputBindingSource::Key;
		binding.Code = InputMap::FindKey(key.as<std::string>());
		binding.Text = "Key: " + key.as<std::string>();
		if (binding.Code < 0)
		{
			error = "no key is called '" + key.as<std::string>() + "'";
			return false;
		}
	}
	else if (const YAML::Node composite = node["Composite"])
	{
		binding.Source = InputBindingSource::Composite;
		binding.Text = "Composite: " + composite.as<std::string>();
		if (!ReadCompositeKey(node, "Up", binding.Up, error) || !ReadCompositeKey(node, "Down", binding.Down, error) ||
			!ReadCompositeKey(node, "Left", binding.Left, error) || !ReadCompositeKey(node, "Right", binding.Right, error) ||
			!ReadCompositeKey(node, "Negative", binding.Left, error) || !ReadCompositeKey(node, "Positive", binding.Right, error))
		{
			return false;
		}
		if (binding.Up < 0 && binding.Down < 0 && binding.Left < 0 && binding.Right < 0)
		{
			error = "a composite needs keys: Up, Down, Left, Right (or Negative, Positive)";
			return false;
		}
	}
	else if (const YAML::Node mouse = node["Mouse"])
	{
		const std::string name = mouse.as<std::string>();
		binding.Text = "Mouse: " + name;
		if (name == "Delta")
		{
			binding.Source = InputBindingSource::MouseDelta;
		}
		else if (name == "Wheel")
		{
			binding.Source = InputBindingSource::MouseWheel;
		}
		else
		{
			binding.Source = InputBindingSource::MouseButton;
			binding.Code = FindCode(s_MouseNames, name);
			if (binding.Code < 0)
			{
				error = "the mouse has no '" + name + "' (Left, Right, Middle, Delta or Wheel)";
				return false;
			}
		}
	}
	else if (const YAML::Node gamepad = node["Gamepad"])
	{
		const std::string name = gamepad.as<std::string>();
		binding.Text = "Gamepad: " + name;
		if ((binding.Code = FindCode(s_GamepadButtonNames, name)) >= 0)
		{
			binding.Source = InputBindingSource::GamepadButton;
		}
		else if ((binding.Code = FindCode(s_GamepadAxisNames, name)) >= 0)
		{
			binding.Source = InputBindingSource::GamepadAxis;
		}
		else if ((binding.Code = FindCode(s_GamepadStickNames, name)) >= 0)
		{
			binding.Source = InputBindingSource::GamepadStick;
		}
		else if (name == "DPad")
		{
			binding.Source = InputBindingSource::GamepadDPad;
			binding.Code = 0;
		}
		else
		{
			error = "a gamepad has no '" + name + "'";
			return false;
		}
	}
	else if (const YAML::Node touch = node["Touch"])
	{
		binding.Source = InputBindingSource::Touch;
		binding.Control = touch.as<std::string>("");
		binding.Text = "Touch: " + binding.Control;
		binding.DeadZone = 0.1f; // (a thumb on glass: no drift, but it wobbles)
		if (binding.Control.empty())
		{
			error = "a Touch binding needs the name of a control on the screen";
			return false;
		}
	}
	else
	{
		error = "a binding names a Key, a Composite, the Mouse, the Gamepad or a Touch control";
		return false;
	}
	binding.Scale = node["Scale"].as<float>(binding.Scale);
	binding.DeadZone = node["DeadZone"].as<float>(binding.DeadZone);
	return true;
}

bool InputMap::Load(const std::string& filepath, InputMap& map, std::string& error)
{
	YAML::Node root;
	try
	{
		root = AssetFiles::LoadYaml(filepath);
	}
	catch (const std::exception& e)
	{
		error = std::string("it can't be read (") + e.what() + ")";
		return false;
	}
	const YAML::Node actions = root["Actions"];
	if (!actions || !actions.IsSequence())
	{
		error = "it is not an input file (it has no Actions)";
		return false;
	}

	map = InputMap();
	try
	{
		for (const YAML::Node& node : actions)
		{
			InputAction action;
			action.Name = node["Name"].as<std::string>("");
			if (action.Name.empty())
			{
				Log::GetLogger()->warn("Input file '{0}': an action without a Name is left out", filepath);
				continue;
			}
			const std::string type = node["Type"].as<std::string>("Button");
			if (type == "Button")      action.Type = InputActionType::Button;
			else if (type == "Axis1D") action.Type = InputActionType::Axis1D;
			else if (type == "Axis2D") action.Type = InputActionType::Axis2D;
			else
			{
				Log::GetLogger()->warn("Input file '{0}': action '{1}' has the type '{2}' (Button, Axis1D or Axis2D): a Button then",
					filepath, action.Name, type);
			}
			if (const YAML::Node bindings = node["Bindings"]; bindings && bindings.IsSequence())
			{
				for (const YAML::Node& bindingNode : bindings)
				{
					InputBinding binding;
					std::string bindingError;
					if (ReadBinding(bindingNode, binding, bindingError))
					{
						action.Bindings.push_back(std::move(binding));
					}
					else
					{
						Log::GetLogger()->warn("Input file '{0}': a binding of '{1}' is left out: {2}", filepath, action.Name, bindingError);
					}
				}
			}
			map.Actions.push_back(std::move(action));
		}
	}
	catch (const std::exception& e)
	{
		error = std::string("it can't be read (") + e.what() + ")";
		return false;
	}
	return true;
}

// A binding as its node: the names it was read with, or the names of its codes
void InputMap::WriteBinding(YAML::Emitter& out, const InputBinding& binding)
{
	out << YAML::Flow << YAML::BeginMap;
	switch (binding.Source)
	{
		case InputBindingSource::Key:
			out << YAML::Key << "Key" << YAML::Value << InputMap::GetKeyName(binding.Code);
			break;
		case InputBindingSource::Composite:
		{
			const size_t colon = binding.Text.find(": ");
			out << YAML::Key << "Composite" << YAML::Value << (colon != std::string::npos ? binding.Text.substr(colon + 2) : "Keys");
			const std::pair<const char*, int> keys[] = { { "Up", binding.Up }, { "Down", binding.Down }, { "Left", binding.Left },
				{ "Right", binding.Right } };
			for (const auto& [field, key] : keys)
			{
				if (key >= 0)
				{
					out << YAML::Key << field << YAML::Value << InputMap::GetKeyName(key);
				}
			}
			break;
		}
		case InputBindingSource::MouseButton:
			out << YAML::Key << "Mouse" << YAML::Value << FindName(s_MouseNames, binding.Code);
			break;
		case InputBindingSource::MouseDelta:
			out << YAML::Key << "Mouse" << YAML::Value << "Delta";
			break;
		case InputBindingSource::MouseWheel:
			out << YAML::Key << "Mouse" << YAML::Value << "Wheel";
			break;
		case InputBindingSource::GamepadButton:
			out << YAML::Key << "Gamepad" << YAML::Value << FindName(s_GamepadButtonNames, binding.Code);
			break;
		case InputBindingSource::GamepadAxis:
			out << YAML::Key << "Gamepad" << YAML::Value << FindName(s_GamepadAxisNames, binding.Code);
			break;
		case InputBindingSource::GamepadStick:
			out << YAML::Key << "Gamepad" << YAML::Value << FindName(s_GamepadStickNames, binding.Code);
			break;
		case InputBindingSource::GamepadDPad:
			out << YAML::Key << "Gamepad" << YAML::Value << "DPad";
			break;
		case InputBindingSource::Touch:
			out << YAML::Key << "Touch" << YAML::Value << binding.Control;
			break;
	}
	if (binding.Scale != 1.0f)
	{
		out << YAML::Key << "Scale" << YAML::Value << binding.Scale;
	}
	const bool gamepadAnalog = binding.Source == InputBindingSource::GamepadAxis || binding.Source == InputBindingSource::GamepadStick;
	if (gamepadAnalog || binding.Source == InputBindingSource::Touch)
	{
		out << YAML::Key << "DeadZone" << YAML::Value << binding.DeadZone;
	}
	out << YAML::EndMap;
}

bool InputMap::Save(const std::string& filepath, std::string& error) const
{
	YAML::Emitter out;
	out << YAML::BeginMap;
	out << YAML::Key << "Actions" << YAML::Value << YAML::BeginSeq;
	for (const InputAction& action : Actions)
	{
		out << YAML::BeginMap;
		out << YAML::Key << "Name" << YAML::Value << action.Name;
		out << YAML::Key << "Type" << YAML::Value << GetTypeName(action.Type);
		out << YAML::Key << "Bindings" << YAML::Value << YAML::BeginSeq;
		for (const InputBinding& binding : action.Bindings)
		{
			WriteBinding(out, binding);
		}
		out << YAML::EndSeq;
		out << YAML::EndMap;
	}
	out << YAML::EndSeq;
	out << YAML::EndMap;

	return SafeFile::Write(filepath, std::string(out.c_str()) + "\n", SafeFile::Format::Text, error);
}

InputMap InputMap::Default()
{
	auto key = [](KeyCode code, const char* name)
	{
		InputBinding binding;
		binding.Source = InputBindingSource::Key;
		binding.Code = (int)code;
		binding.Text = std::string("Key: ") + name;
		return binding;
	};
	auto composite = [](const char* name, KeyCode up, KeyCode down, KeyCode left, KeyCode right)
	{
		InputBinding binding;
		binding.Source = InputBindingSource::Composite;
		binding.Up = (int)up;
		binding.Down = (int)down;
		binding.Left = (int)left;
		binding.Right = (int)right;
		binding.Text = std::string("Composite: ") + name;
		return binding;
	};
	auto gamepad = [](InputBindingSource source, int code, const char* name, float scale = 1.0f)
	{
		InputBinding binding;
		binding.Source = source;
		binding.Code = code;
		binding.Scale = scale;
		binding.Text = std::string("Gamepad: ") + name;
		return binding;
	};
	auto touch = [](const char* control, float scale = 1.0f)
	{
		InputBinding binding;
		binding.Source = InputBindingSource::Touch;
		binding.Control = control;
		binding.Scale = scale;
		binding.DeadZone = 0.1f;
		binding.Text = std::string("Touch: ") + control;
		return binding;
	};
	InputBinding mouseDelta;
	mouseDelta.Source = InputBindingSource::MouseDelta;
	mouseDelta.Scale = 0.1f;
	mouseDelta.Text = "Mouse: Delta";

	InputMap map;
	map.Actions.push_back({ "Move", InputActionType::Axis2D, {
		composite("WASD", KeyCode::W, KeyCode::S, KeyCode::A, KeyCode::D),
		composite("Arrows", KeyCode::Up, KeyCode::Down, KeyCode::Left, KeyCode::Right),
		gamepad(InputBindingSource::GamepadStick, 0, "LeftStick"),
		touch("LeftStick") } });
	map.Actions.push_back({ "Look", InputActionType::Axis2D, {
		mouseDelta,
		gamepad(InputBindingSource::GamepadStick, 1, "RightStick", 180.0f),
		touch("Look", 0.2f) } });
	map.Actions.push_back({ "Jump", InputActionType::Button, {
		key(KeyCode::Space, "Space"),
		gamepad(InputBindingSource::GamepadButton, (int)GamepadButton::A, "A"),
		touch("Jump") } });
	// The game UI's (UI/SceneUI): between buttons, and pressing the selected one
	map.Actions.push_back({ UINavigateAction, InputActionType::Axis2D, {
		composite("Arrows", KeyCode::Up, KeyCode::Down, KeyCode::Left, KeyCode::Right),
		gamepad(InputBindingSource::GamepadDPad, 0, "DPad"),
		gamepad(InputBindingSource::GamepadStick, 0, "LeftStick") } });
	map.Actions.push_back({ UISubmitAction, InputActionType::Button, {
		key(KeyCode::Enter, "Enter"),
		gamepad(InputBindingSource::GamepadButton, (int)GamepadButton::A, "A") } });
	return map;
}
