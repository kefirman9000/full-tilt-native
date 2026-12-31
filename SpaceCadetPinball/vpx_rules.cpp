#include "pch.h"
#include "vpx_rules.h"

#include "addams.h"
#include "ft_log.h"
#include "gdrv.h"
#include "loader.h"
#include "newyork.h"
#include "pb.h"
#include "romtable.h"
#include "TBall.h"
#include "TFlipper.h"
#include "TFlipperEdge.h"
#include "TPinballTable.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

namespace
{
	// One line for each table with rules
	const vpx_rules::Rules Known[] = {
		{"New York (Gottlieb 1976)", newyork::Link, newyork::Clear, newyork::Handle, newyork::TableHandler,
		 newyork::Nudged, newyork::Recording, newyork::Loudness, nullptr, nullptr, false},
		{"The Addams Family (Bally 1992)", addams::Link, addams::Clear, addams::Handle, addams::TableHandler,
		 addams::Nudged, nullptr, addams::Loudness, addams::Frame, addams::Input, true},
	};

	// Any other table that has a wiring file and its machine's ROM
	const vpx_rules::Rules Wired = {"", romtable::Link, romtable::Clear, romtable::Handle, romtable::TableHandler, romtable::Nudged, nullptr,
	                                romtable::Loudness, romtable::Frame, romtable::Input, true};

	const vpx_rules::Rules* Active = nullptr;
	std::map<int, std::vector<int>> AllRecordings; // sound -> all its recordings
	int RollSound, FlipperHitSound;
	float LastFlipperHit, FlipperHitLoudness;

	int SoundNamed(const char* name)
	{
		auto group = loader::query_handle(name);
		return group > 0 ? loader::get_sound_id(group) : 0;
	}

	void FindRecordings()
	{
		for (auto first : loader::sound_groups())
		{
			auto name = loader::query_name(first);
			if (!name)
				continue;
			std::vector<int> all;
			for (int n = 2; ; n++)
			{
				auto group = loader::query_handle((name + ("_" + std::to_string(n))).c_str());
				if (group <= 0)
					break;
				all.push_back(loader::get_sound_id(group));
			}
			if (!all.empty())
			{
				all.insert(all.begin(), loader::get_sound_id(first));
				AllRecordings[all[0]] = all;
			}
		}
	}
}

void vpx_rules::SetFlipper(TFlipper* flipper, float speed, float throws)
{
	if (!flipper || !flipper->FlipperEdge)
		return;
	auto edge = flipper->FlipperEdge;
	edge->ExtendSpeed = edge->ExtendSpeed < 0 ? -speed : speed;
	edge->CollisionMult = throws;
}

bool vpx_rules::Link(TPinballTable* table)
{
	Clear();
	for (auto flipper : table->FlipperList)
		SetFlipper(flipper, 30.0f, 1.1f);
	FindRecordings();
	RollSound = SoundNamed("snd_roll");
	FlipperHitSound = SoundNamed("snd_fliphit");
	LastFlipperHit = 0;
	for (auto& rules : Known)
		if (pb::VpxTableName == rules.Table)
		{
			Active = &rules;
			return rules.Link(table);
		}
	if (romtable::Exists())
	{
		Active = &Wired;
		if (romtable::Link(table))
			return true;
		Active = nullptr;
		return false;
	}
	ftlog::Line("Visual Pinball table without rules of its own: " + pb::VpxTableName);
	return false;
}

void vpx_rules::Clear()
{
	if (Active)
		Active->Clear();
	Active = nullptr;
	AllRecordings.clear();
	if (RollSound)
		loader::roll_sound(0, 0);
	RollSound = FlipperHitSound = 0;
}

bool vpx_rules::Handle(MessageCode code, TPinballComponent* cmp)
{
	return Active && Active->Handle(code, cmp);
}

bool vpx_rules::TableHandler(MessageCode code)
{
	return Active && Active->TableHandler(code);
}

bool vpx_rules::Input(MessageCode code)
{
	return Active && Active->Input && Active->Input(code);
}

bool vpx_rules::OwnBalls()
{
	return Active && Active->OwnBalls;
}

bool vpx_rules::CountsTilt()
{
	return Active && Active->Nudged;
}

void vpx_rules::Nudged()
{
	if (CountsTilt())
		Active->Nudged();
}

int vpx_rules::Recording(int soundIndex, TPinballComponent* source)
{
	if (Active && Active->Recording)
	{
		auto chosen = Active->Recording(soundIndex, source);
		if (chosen >= 0)
			return chosen;
	}
	auto all = Recordings(soundIndex);
	return all ? (*all)[std::rand() % all->size()] : soundIndex;
}

const std::vector<int>* vpx_rules::Recordings(int soundIndex)
{
	auto it = AllRecordings.find(soundIndex);
	return it == AllRecordings.end() ? nullptr : &it->second;
}

float vpx_rules::Loudness(int soundIndex, TPinballComponent* source)
{
	if (soundIndex == FlipperHitSound && FlipperHitSound)
		return FlipperHitLoudness;
	return Active && Active->Loudness ? Active->Loudness(soundIndex, source) : 1.0f;
}

void vpx_rules::Frame(float seconds) // RollingUpdate, VolPlayfieldRoll
{
	if (Active && Active->Frame && pb::MainTable)
		Active->Frame(seconds);
	if (!RollSound || !pb::MainTable)
		return;
	float fastest = 0;
	for (auto ball : pb::MainTable->BallList)
		if (ball->ActiveFlag)
			fastest = std::max(fastest, ball->Speed / VpSpeed);
	fastest = std::floor(fastest); // BallVel is a whole number
	// RollingSoundFactor 1.1 / 5, BallRollVolume 0.5. The script's rise in pitch is left out (APPROXIMATION)
	loader::roll_sound(RollSound, fastest > 1 ? 0.22f * 0.5f * 0.0005f * fastest * fastest * fastest : 0.0f);
}

void vpx_rules::FlipperHit(TBall* ball, float speed) // RandomSoundRubberFlipper
{
	// a ball lying on a flipper touches it all the time: only blows, and not twice within 50 ms (APPROXIMATION)
	if (!FlipperHitSound || speed < VpSpeed || std::abs(pb::time_now - LastFlipperHit) < 0.05f)
		return;
	LastFlipperHit = pb::time_now;
	FlipperHitLoudness = std::min(1.0f, speed / VpSpeed * 0.075f / 5); // RubberFlipperSoundFactor
	loader::play_sound(FlipperHitSound, ball, "flipper");
}

void vpx_rules::PaintDots(gdrv_bitmap8* bmp, const uint8_t* dots)
{
	// orange plasma, as on the machines
	static const ColorRgba tints[] = {ColorRgba(26, 10, 4, 255), ColorRgba(110, 44, 8, 255), ColorRgba(190, 82, 14, 255),
	                                  ColorRgba(255, 128, 28, 255)};
	static const ColorRgba gap{8, 3, 2, 255};
	// The picture reaches a little over the panel's frame: a margin all round, or the outermost dots are cut. Whole pixels a
	// dot where there is room for three or more
	auto pitch = [](int size, int count)
	{
		float most = (size - 6) / static_cast<float>(count);
		return most >= 3 ? std::floor(most) : most;
	};
	float wide = pitch(bmp->Width, 128), high = pitch(bmp->Height, 32);
	int left = static_cast<int>((bmp->Width - wide * 128) / 2), top = static_cast<int>((bmp->Height - high * 32) / 2);
	bool round = wide >= 2.5f; // with dark lines between the dots, where there are pixels for them
	for (int y = 0; y < bmp->Height; y++)
	{
		int row = y < top ? -1 : static_cast<int>((y - top) / high);
		bool edgeY = row < 0 || row > 31 || (round && static_cast<int>((y - top + 1) / high) != row);
		for (int x = 0; x < bmp->Width; x++)
		{
			int column = x < left ? -1 : static_cast<int>((x - left) / wide);
			bool edge = edgeY || column < 0 || column > 127 || (round && static_cast<int>((x - left + 1) / wide) != column);
			bmp->BmpBufPtr1[y * bmp->Stride + x] = edge ? gap : tints[dots[row * 128 + column]];
		}
	}
}
