#include "pch.h"
#include "vpx_rules.h"

#include "ft_log.h"
#include "loader.h"
#include "newyork.h"
#include "pb.h"

#include <cstdlib>
#include <map>

namespace
{
	// One line for each table with rules
	const vpx_rules::Rules Known[] = {
		{"New York (Gottlieb 1976)", newyork::Link, newyork::Clear, newyork::Handle, newyork::TableHandler,
		 newyork::Nudged, newyork::Recording},
	};

	const vpx_rules::Rules* Active = nullptr;
	std::map<int, std::vector<int>> AllRecordings; // sound -> all its recordings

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

bool vpx_rules::Link(TPinballTable* table)
{
	Clear();
	FindRecordings();
	for (auto& rules : Known)
		if (pb::VpxTableName == rules.Table)
		{
			Active = &rules;
			return rules.Link(table);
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
}

bool vpx_rules::Handle(MessageCode code, TPinballComponent* cmp)
{
	return Active && Active->Handle(code, cmp);
}

bool vpx_rules::TableHandler(MessageCode code)
{
	return Active && Active->TableHandler(code);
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
