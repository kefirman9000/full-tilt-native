#pragma once

enum class Msg : int;

enum class Menu1:int
{
	New_Game = 101,
	About_Pinball = 102,
	High_Scores = 103,
	Exit = 105,
	Sounds = 201,
	Music = 202,
	SoundStereo = 203,
	Help_Topics = 301,
	Launch_Ball = 401,
	Pause_Resume_Game = 402,
	Full_Screen = 403,
	Demo = 404,
	Select_Table = 405,
	Player_Controls = 406,
	OnePlayer = 408,
	TwoPlayers = 409,
	ThreePlayers = 410,
	FourPlayers = 411,
	Show_Menu = 412,
	MaximumResolution = 500,
	R640x480 = 501,
	R800x600 = 502,
	R1024x768 = 503,
	WindowUniformScale = 600,
	WindowLinearFilter = 601,
	WindowIntegerScale = 602,
	Prefer3DPBGameData = 700,
};

enum class InputTypes
{
	None = 0,
	Keyboard,
	Mouse,
	GameController,
};

struct GameInput
{
	InputTypes Type;
	int Value;

	GameInput() : GameInput(InputTypes::None, -1)
	{
	}

	GameInput(InputTypes type, int value) : Type(type), Value(value)
	{
	}

	bool operator==(const GameInput& other) const
	{
		return Type == other.Type && Value == other.Value;
	}

	std::string GetFullInputDescription() const;

	std::string GetShortInputDescription() const;
};

enum class GameBindings
{
	Min = 0,
	LeftFlipper = 0,
	RightFlipper,
	Plunger,
	LeftTableBump,
	RightTableBump,
	BottomTableBump,
	NewGame,
	TogglePause,
	ToggleFullScreen,
	ToggleSounds,
	ToggleMusic,
	ShowControlDialog,
	ToggleMenuDisplay,
	Exit,
	Max
};

inline GameBindings& operator++(GameBindings& value, int)
{
	return value = static_cast<GameBindings>(static_cast<int>(value) + 1);
}

constexpr int operator~(const GameBindings& value)
{
	return static_cast<int>(value);
}

class options
{
public:
	// Original does ~120 updates per second.
	// FPS may exceed UPS when frame interpolation is on (ball sprites are blended between physics updates).
	static constexpr int MaxUps = 360, MaxFps = 480, MinUps = 60, MinFps = MinUps,
	                     DefUps = 120, DefFps = 120;
	// Original uses 8 sound channels
	static constexpr int MaxSoundChannels = 32, MinSoundChannels = 1, DefSoundChannels = 8;
	static constexpr int MaxVolume = MIX_MAX_VOLUME, MinVolume = 0, DefVolume = MaxVolume;
	static struct optionsStruct Options;
	static std::vector<struct OptionBase*> AllOptions;

	static void InitPrimary();
	static void InitSecondary();
	static void uninit();
	static const std::string& GetSetting(const std::string& key, const std::string& defaultValue);
	static void SetSetting(const std::string& key, const std::string& value);
	static int get_int(LPCSTR lpValueName, int defaultValue);
	static void set_int(LPCSTR lpValueName, int data);
	static float get_float(LPCSTR lpValueName, float defaultValue);
	static void set_float(LPCSTR lpValueName, float data);
	static void GetInput(const std::string& rowName, GameInput (&values)[3]);
	static void SetInput(const std::string& rowName, GameInput (&values)[3]);
	static void toggle(Menu1 uIDCheckItem);
	static void InputDown(GameInput input);
	static void ShowControlDialog();
	static void RenderControlDialog();
	static bool WaitingForInput() { return ControlWaitingForInput; }
	static std::vector<GameBindings> MapGameInput(GameInput key);
	static void ResetAllOptions();
private:
	static std::unordered_map<std::string, std::string> settings;
	static bool ShowDialog;
	static GameInput* ControlWaitingForInput;

	static void MyUserData_ReadLine(ImGuiContext* ctx, ImGuiSettingsHandler* handler, void* entry, const char* line);
	static void* MyUserData_ReadOpen(ImGuiContext* ctx, ImGuiSettingsHandler* handler, const char* name);
	static void MyUserData_WriteAll(ImGuiContext* ctx, ImGuiSettingsHandler* handler, ImGuiTextBuffer* buf);
	static void PostProcessOptions();
};


struct OptionBase
{
	LPCSTR Name;

	OptionBase(LPCSTR name);
	virtual ~OptionBase();
	virtual void Load() = 0;
	virtual void Save() const = 0;
	virtual void Reset() = 0;
};

template <typename T>
struct OptionBaseT : OptionBase
{
	const T DefaultValue;
	T V;

	OptionBaseT(LPCSTR name, T defaultValue) : OptionBase(name), DefaultValue(std::move(defaultValue)), V()
	{
	}

	void Reset() override { V = DefaultValue; }
	operator T&() { return V; }

	OptionBaseT& operator=(const T& v)
	{
		V = v;
		return *this;
	}
};

struct IntOption : OptionBaseT<int>
{
	IntOption(LPCSTR name, int defaultValue) : OptionBaseT(name, defaultValue)
	{
	}

	void Load() override { V = options::get_int(Name, DefaultValue); }
	void Save() const override { options::set_int(Name, V); }
	using OptionBaseT::operator=;
};

struct StringOption : OptionBaseT<std::string>
{
	StringOption(LPCSTR name, std::string defaultValue) : OptionBaseT(name, std::move(defaultValue))
	{
	}

	void Load() override { V = options::GetSetting(Name, DefaultValue); }
	void Save() const override { options::SetSetting(Name, V); }
};

struct FloatOption : OptionBaseT<float>
{
	FloatOption(LPCSTR name, float defaultValue) : OptionBaseT(name, defaultValue)
	{
	}

	void Load() override { V = options::get_float(Name, DefaultValue); }
	void Save() const override { options::set_float(Name, V); }
};

struct BoolOption : OptionBaseT<bool>
{
	BoolOption(LPCSTR name, bool defaultValue) : OptionBaseT(name, defaultValue)
	{
	}

	void Load() override { V = options::get_int(Name, DefaultValue); }
	void Save() const override { options::set_int(Name, V); }
	using OptionBaseT::operator=;
};

struct ControlOption : OptionBase
{
	const Msg Description;
	GameInput Defaults[3];
	GameInput Inputs[3];

	ControlOption(LPCSTR name, Msg description, GameInput defaultKeyboard, GameInput defaultMouse,
	              GameInput defaultController) :
		OptionBase(name),
		Description(description),
		Defaults{defaultKeyboard, defaultMouse, defaultController},
		Inputs{defaultKeyboard, defaultMouse, defaultController}
	{
	}

	void Load() override
	{
		for (auto i = 0u; i <= 2; i++)
		{
			auto name = std::string{ Name } + " " + std::to_string(i);
			Inputs[i].Type = static_cast<InputTypes>(options::get_int((name + " type").c_str(),
				static_cast<int>(Defaults[i].Type)));
			Inputs[i].Value = options::get_int((name + " input").c_str(), Defaults[i].Value);
		}
	}

	void Save() const override
	{
		for (auto i = 0u; i <= 2; i++)
		{
			auto name = std::string{ Name } + " " + std::to_string(i);
			options::set_int((name + " type").c_str(), static_cast<int>(Inputs[i].Type));
			options::set_int((name + " input").c_str(), Inputs[i].Value);
		}
	}


	void Reset() override
	{
		std::copy(std::begin(Defaults), std::end(Defaults), std::begin(Inputs));
	}

	std::string GetShortcutDescription() const;
};

struct optionsStruct
{
	ControlOption Key[~GameBindings::Max];
	BoolOption Sounds;
	BoolOption Music;
	BoolOption FullScreen;
	IntOption Players;
	IntOption Resolution;
	FloatOption UIScale;
	BoolOption UniformScaling;
	BoolOption LinearFiltering;
	IntOption FramesPerSecond;
	IntOption UpdatesPerSecond;
	BoolOption ShowMenu;
	BoolOption UncappedUpdatesPerSecond;
	BoolOption FrameInterpolation;
	IntOption SoundChannels;
	BoolOption HybridSleep;
	BoolOption Prefer3DPBGameData;
	BoolOption IntegerScaling;
	IntOption SoundVolume;
	IntOption MusicVolume;
	BoolOption SoundStereo;
	BoolOption DebugOverlay;
	BoolOption DebugOverlayGrid;
	BoolOption DebugOverlayAllEdges;
	BoolOption DebugOverlayBallPosition;
	BoolOption DebugOverlayBallEdges;
	BoolOption DebugOverlayCollisionMask;
	BoolOption DebugOverlaySprites;
	BoolOption DebugOverlaySounds;
	BoolOption DebugOverlayBallDepthGrid;
	BoolOption DebugOverlayAabb;
	StringOption FontFileName;
	StringOption Language;
	BoolOption HideCursor;
	IntOption FlipperKeys; // 0 = both, 1 = the configured keys only (Z and / by default), 2 = Left/Right Shift only
	StringOption BallStyle; // "" = standard ball, else a ball set from the table data, e.g. "slime"
	IntOption FlipperPower; // percent, applied on top of the table's own flipper strength
	BoolOption SmoothLights;
	BoolOption SharpScaling;
	IntOption Backdrop; // 0 black, 1 ambient glow, 2 table art
	BoolOption Scanlines;
	BoolOption SmoothFlippers;
	BoolOption SidePanel; // Full Tilt 1-style score panel beside FT2 tables
	BoolOption EnhancedRules; // generic rules extras: target banks, lane sets, bonus, multiplier, extra ball
	IntOption BallSave; // seconds after launch a drained ball is given back (0 = off)
	IntOption OldLook; // converted tables as in 1995: 0 off, 1 256 colours dithered, 2 also larger, smoothed pixels
	IntOption Glow; // bloom around bright lights: 0 off, 1 soft, 2 strong
	IntOption Brightness; // 0 normal, 1 bright, 2 brighter
	BoolOption Vignette;
	BoolOption MotionTrails;
	BoolOption BallShadow; // soft shadow under the ball and a faint gloss reflection on the playfield
	IntOption LightPools; // lit lamps cast coloured light onto the artwork around them: 0 off, 1 soft, 2 strong
	IntOption UpscaleArt; // table picture upscaling (Scale2x): 0 off, 1 = 2x, 2 = 4x, 3 = 2x smooth, 4 = 4x smooth
	IntOption DotMatrix; // dot-matrix display: 0 off (plain text), 1 in the FT2 side panel, 2 also over every table's message box
	BoolOption DisplayOnTop; // the dot-matrix display in a strip above the table instead of in the panel
	BoolOption Rumble; // game controller rumbles on bumpers, slingshots, kickers, flippers and tilt
	BoolOption Practice; // practice: a drained ball always comes back; scores are not saved as high scores
	BoolOption TransparentTable; // the table picture's empty black parts are see-through: the backdrop shows behind
};
