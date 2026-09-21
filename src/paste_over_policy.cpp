#include "paste_over_policy.h"

#include "ass_dialogue.h"

#include <algorithm>

namespace aegisub::paste_over_policy {

std::vector<bool> NormalizeFields(std::vector<bool> fields) {
	if (fields.size() == FieldCount - 1)
		fields.insert(fields.begin(), false);
	if (fields.size() < FieldCount)
		fields.resize(FieldCount, false);
	if (fields.size() > FieldCount)
		fields.resize(FieldCount);
	return fields;
}

std::vector<bool> BuildAllFields(bool checked) {
	return std::vector<bool>(FieldCount, checked);
}

std::vector<bool> BuildTimesFields() {
	auto fields = BuildAllFields(false);
	fields[StartTime] = true;
	fields[EndTime] = true;
	return fields;
}

std::vector<bool> BuildTextFields() {
	auto fields = BuildAllFields(false);
	fields[Text] = true;
	return fields;
}

Plan BuildPlan(int row_count, int active_row, std::vector<int> const& selected_rows, std::size_t source_count) {
	Plan plan;
	if (row_count <= 0 || selected_rows.empty() || source_count == 0)
		return plan;
	if (selected_rows.size() > 1) {
		plan.available_count = selected_rows.size();
		plan.requires_confirmation = source_count != plan.available_count;
		auto count = std::min(source_count, plan.available_count);
		plan.targets.assign(selected_rows.begin(), selected_rows.begin() + static_cast<std::ptrdiff_t>(count));
	}
	else {
		int first = active_row >= 0 && active_row < row_count ? active_row : selected_rows.front();
		plan.available_count = static_cast<std::size_t>(row_count - first);
		plan.requires_confirmation = source_count > plan.available_count;
		auto count = std::min(source_count, plan.available_count);
		plan.targets.reserve(count);
		for (std::size_t index = 0; index < count; ++index)
			plan.targets.push_back(first + static_cast<int>(index));
	}
	return plan;
}

bool ApplyFields(AssDialogue& destination, AssDialogue const& source, std::vector<bool> const& fields) {
	auto mask = NormalizeFields(fields);
	bool changed = false;
	auto assign = [&](FieldIndex field, auto& target, auto const& value) {
		if (mask[field] && target != value) {
			target = value;
			changed = true;
		}
	};
	assign(Comment, destination.Comment, source.Comment);
	assign(Layer, destination.Layer, source.Layer);
	if (mask[StartTime] && destination.Start.GetMillisecond() != source.Start.GetMillisecond()) {
		destination.Start = source.Start;
		changed = true;
	}
	if (mask[EndTime] && destination.End.GetMillisecond() != source.End.GetMillisecond()) {
		destination.End = source.End;
		changed = true;
	}
	assign(Style, destination.Style, source.Style);
	assign(Actor, destination.Actor, source.Actor);
	assign(MarginLeft, destination.Margin[0], source.Margin[0]);
	assign(MarginRight, destination.Margin[1], source.Margin[1]);
	assign(MarginVertical, destination.Margin[2], source.Margin[2]);
	assign(Effect, destination.Effect, source.Effect);
	assign(Text, destination.Text, source.Text);
	return changed;
}

} // namespace aegisub::paste_over_policy
