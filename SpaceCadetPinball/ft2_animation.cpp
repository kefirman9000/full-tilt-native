#include "pch.h"
#include "ft2_animation.h"

#include "fullscrn.h"
#include "loader.h"
#include "maths.h"
#include "proj.h"
#include "render.h"
#include "timer.h"
#include "TPinballTable.h"

static std::string FrameBaseName(const char* name)
{
	std::string base = name ? name : "";
	while (!base.empty() && (isdigit(static_cast<unsigned char>(base.back())) || base.back() == '_'))
		base.pop_back();
	return base;
}

TFT2Animation::TFT2Animation(TPinballTable* table, int groupIndex) : TPinballComponent(table, groupIndex, false)
{
	BaseName = FrameBaseName(GroupName);
	auto pos = loader::query_float_attribute(groupIndex, 0, 700 + fullscrn::GetResolution());
	if (pos)
	{
		X = static_cast<int>(pos[0]);
		Y = static_cast<int>(pos[1]);
	}
	auto where = reinterpret_cast<vector3*>(loader::query_float_attribute(groupIndex, 0, 501));
	// (0, 0, z) marks a flat overlay (drawn on top); otherwise the 3D point gives its depth
	if (where && (where->X != 0.0f || where->Y != 0.0f))
		Depth = proj::NormalizeDepth(proj::z_distance(*where));
	auto frameTime = loader::query_float_attribute(groupIndex, 0, 903);
	if (frameTime && frameTime[0] > 0.0f)
		FrameTime = frameTime[0];
	auto rest = loader::query_float_attribute(groupIndex, 0, 409);
	Rest = rest ? static_cast<int>(std::lround(rest[0])) : -1;
	auto autoStart = loader::query_float_attribute(groupIndex, 0, 905);
	AutoStart = autoStart && autoStart[0] > 0.0f;
	PlungerLinked = BaseName == "bubbling";
	if (PlungerLinked)
		AutoStart = false;

	RenderSprite = new render_sprite(VisualTypes::Ball, nullptr, nullptr, X, Y, nullptr);
	AddFrames(groupIndex);
	if (AutoStart)
		Start();
}

TFT2Animation::~TFT2Animation()
{
	if (Timer)
		timer::kill(Timer);
	Timer = 0;
	if (Ft2Timer)
		timer::kill(Ft2Timer);
	Ft2Timer = 0;
}

void (*TFT2Animation::Ft2Arrived)(TFT2Animation*) = nullptr;

void TFT2Animation::ShowFt2Frame(int frame)
{
	if (Ft2Timer)
		timer::kill(Ft2Timer);
	Ft2Timer = 0;
	Frame = static_cast<int8_t>(frame);
	if (Frame < 0 || Frame >= static_cast<int>(Frames.size()))
	{
		RenderSprite->set(nullptr, nullptr, X, Y);
		return;
	}
	RenderSprite->set(Frames[Frame], nullptr, X, Y);
	RenderSprite->Depth = Depth;
}

int TFT2Animation::Ft2Message(int code, float value)
{
	int frames = static_cast<int>(Frames.size());
	switch (code)
	{
	case 113:
		ShowFt2Frame(0);
		break;
	case 114:
		ShowFt2Frame(frames - 1);
		break;
	case 115:
	{
		int bits = static_cast<int>(std::lround(value));
		Target = (bits & 1) ? 0 : frames - 1;
		Loop = (bits & 2) != 0;
		if (Ft2Timer)
			timer::kill(Ft2Timer);
		Ft2Timer = timer::set(FrameTime, this, Ft2Step);
		break;
	}
	case 116:
		Target = static_cast<int8_t>(std::lround(value));
		Loop = false;
		if (Ft2Timer)
			timer::kill(Ft2Timer);
		Ft2Timer = timer::set(FrameTime, this, Ft2Step);
		break;
	case 117:
		// The frame count is checked against the value first: a value past the end shows the last frame
		if (value >= static_cast<float>(frames))
			value = static_cast<float>(frames - 1);
		ShowFt2Frame(static_cast<int>(std::lround(value)));
		break;
	case 118:
	{
		int next = Frame + 1;
		if (next >= frames)
			next = 0;
		ShowFt2Frame(next);
		break;
	}
	case 119:
		Rest = static_cast<int8_t>(std::lround(value));
		break;
	case 1026:
		ShowFt2Frame(Rest);
		break;
	default:
		break;
	}
	return 0;
}

void TFT2Animation::Ft2Step(int, void* caller)
{
	auto a = static_cast<TFT2Animation*>(caller);
	a->Ft2Timer = 0;
	if (a->Frame < a->Target)
	{
		a->ShowFt2Frame(a->Frame + 1);
		a->Ft2Timer = timer::set(a->FrameTime, a, Ft2Step);
		return;
	}
	if (a->Frame > a->Target)
	{
		a->ShowFt2Frame(a->Frame - 1);
		a->Ft2Timer = timer::set(a->FrameTime, a, Ft2Step);
		return;
	}
	// Arrived: jump to the other end (from frame 0) or to the rest frame, then loop or tell the rules
	a->ShowFt2Frame(a->Frame == 0 ? static_cast<int>(a->Frames.size()) - 1 : a->Rest);
	if (a->Loop)
		a->Ft2Timer = timer::set(a->FrameTime, a, Ft2Step);
	else if (Ft2Arrived)
		Ft2Arrived(a);
}

void TFT2Animation::AddFrames(int groupIndex)
{
	auto states = loader::query_visual_states(groupIndex);
	if (states < 1)
		states = 1;
	for (int state = 0; state < states; state++)
	{
		visualStruct visual{};
		loader::query_visual(groupIndex, state, &visual);
		if (visual.Bitmap.Bmp)
			Frames.push_back(visual.Bitmap.Bmp);
	}
}

void TFT2Animation::AddFrameObject(TPinballTable* table, int groupIndex)
{
	auto base = FrameBaseName(loader::query_name(groupIndex));
	for (auto component : table->ComponentList)
	{
		auto animation = dynamic_cast<TFT2Animation*>(component);
		if (animation && animation->BaseName == base)
		{
			animation->AddFrames(groupIndex);
			return;
		}
	}
	new TFT2Animation(table, groupIndex);
}

void TFT2Animation::Start()
{
	if (Running || Frames.empty())
		return;
	Running = true;
	Current = 0;
	ShowFrame();
	Timer = timer::set(FrameTime, this, Tick);
}

void TFT2Animation::Stop()
{
	Running = false;
	if (Timer)
		timer::kill(Timer);
	Timer = 0;
	RenderSprite->set(nullptr, nullptr, X, Y);
}

void TFT2Animation::ShowFrame()
{
	auto bmp = Frames[Current % Frames.size()];
	RenderSprite->set(bmp, nullptr, X, Y);
	RenderSprite->Depth = Depth;
}

void TFT2Animation::Tick(int, void* caller)
{
	auto animation = static_cast<TFT2Animation*>(caller);
	animation->Timer = 0;
	if (!animation->Running)
		return;
	animation->Current = (animation->Current + 1) % animation->Frames.size();
	animation->ShowFrame();
	animation->Timer = timer::set(animation->FrameTime, animation, Tick);
}

int TFT2Animation::Message(MessageCode code, float value)
{
	if (code == MessageCode::Reset)
		Ft2Message(1026, value); // FT2 1026: back to the rest frame
	// Timers are cleared on a new game; keep auto-started animations running
	if ((code == MessageCode::Reset || code == MessageCode::NewGame) && AutoStart)
	{
		Running = false;
		Timer = 0;
		Start();
	}
	return 0;
}
