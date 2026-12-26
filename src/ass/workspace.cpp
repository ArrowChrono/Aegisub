#include "workspace.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../ass_info.h"
#include "../ass_style.h"
#include "../ass_style_resolution.h"
#include <libaegisub/string_utils.h>
#include <algorithm>
#include <cmath>
#include <ranges>
#include <set>
#include <stdexcept>
#include <utility>

namespace aegisub::ass {
StyleValues ReadStyleValues(AssStyle const& s) {
	auto bgr = [](agi::Color c) { return c.r + (c.g << 8) + (c.b << 16); };
	return {
		.border = s.outline_w, .alignment = static_cast<double>(s.alignment), .size = s.fontsize,
		.scale_x = s.scalex, .scale_y = s.scaley,
		.alpha = {s.primary.a, s.secondary.a, s.outline.a, s.shadow.a},
		.attributes = {
			.encoding = s.encoding, .weight = s.bold, .italic = s.italic, .underline = s.underline, .strike = s.strikeout,
			.spacing = s.spacing, .angle_z = s.angle, .shadow_x = s.shadow_w, .shadow_y = s.shadow_w,
			.colors = {bgr(s.primary), bgr(s.secondary), bgr(s.outline), bgr(s.shadow)}},
		.family = s.font, .border_style = s.borderstyle};
}

namespace {
bool HasRendererScript(AssFile const& file, Target target) {
	return target == Target::VSFilterMod && std::ranges::any_of(file.Info, [](AssInfo const& entry) {
		return agi::util::strings::iequals(entry.Key(), "Lua") && !entry.Value().empty();
	});
}

}

EventCapture::EventCapture(AssFile& file)
: graph(ass_style_resolution::BuildStyleDefinitions(file)), mod_script(HasRendererScript(file, Target::VSFilterMod)), styles(graph.styles.size()) {
	script.wrap = file.GetScriptInfoAsInt("WrapStyle");
	file.GetResolution(script.width, script.height);
	// The preferred resolution can hide changes to the other header pair.
	script.play_width = file.GetScriptInfoAsInt("PlayResX");
	script.play_height = file.GetScriptInfoAsInt("PlayResY");
	file.GetLayoutResolution(script.layout_width, script.layout_height);
	script.scaled_border_and_shadow = file.GetScriptInfo("ScaledBorderAndShadow");
	script.styles_complete = true;
}

StyleValues const& EventCapture::Resolve(int row) {
	auto& value = styles.at(row);
	if (!value) value = ReadStyleValues(graph.styles.at(row).style->RenderedDefinition());
	return *value;
}

EventSnapshot EventCapture::Capture(AssDialogue const& line, Snapshot tree, Target target, DocumentRow const *previous) {
	script.target = target;
	script.renderer_script = target == Target::VSFilterMod && mod_script;
	auto event = graph.Event(line.Style.get());
	bool libass = script.target == Target::Libass;
	auto const& lookup = libass ? graph.libass : graph.xy;
	bool unspecified = script.target == Target::Unspecified;
	int row = unspecified ? -1 : libass ? event.libass.row : event.xy.row;
	EventSnapshot snapshot{.id = line.Id, .start = line.Start.GetMillisecond(), .style = line.Style.get(), .event_style = row, .tree = std::move(tree), .context = script};
	auto& context = snapshot.context;
	context.effect = line.Effect.get();
	context.input = FileInput(!line.ExtradataIds.get().empty());
	context.duration_ms = line.End.GetMillisecond() - snapshot.start;
	if (row >= 0) {
		context.event = Resolve(row);
	}
	if (previous != nullptr && previous->tree == snapshot.tree && previous->base->target == script.target) {
		snapshot.resets = previous->resets;
	}
	else if (snapshot.tree->Source().find('r') != std::string::npos) {
		// Comments and escaped braces can expose different resets on each target.
		VisitBoundResets(snapshot.tree, script.target, [&](std::string_view name) {
			snapshot.resets.emplace(name, -1);
		});
	}
	for (auto& [name, index] : snapshot.resets) {
		if (unspecified) continue;
		auto match = lookup.find(name);
		index = match == lookup.end() ? -1 : match->second.row;
		if (index >= 0) {
			context.styles.emplace(name, Resolve(index));
		}
		else if (match != lookup.end() && match->second.reason == ass_style_resolution::Reason::Unknown) {
			context.unknown_styles.insert(name);
		}
	}
	return snapshot;
}

std::vector<Issue> DiagnosticsAt(Evaluation const& line, size_t byte) {
	std::vector<Issue> result;
	for (auto issues : {&line.tree->Diagnostics(), &line.issues})
		for (auto const& issue : *issues)
			if (byte == issue.span.start || (byte > issue.span.start && byte < issue.span.End())) result.push_back(issue);
	return result;
}

std::span<std::string_view const> ParameterChoices(SyntaxTree const& tree, size_t caret) {
	static constexpr std::string_view alignment[]{"1", "2", "3", "4", "5", "6", "7", "8", "9"};
	static constexpr std::string_view wrap[]{"0", "1", "2", "3"};
	static constexpr std::string_view toggle[]{"0", "1"};
	static constexpr std::string_view alpha[]{"&H00&", "&H40&", "&H80&", "&HC0&", "&HFF&"};
	for (auto const& tag : tree.Tags()) {
		if (tag.argument.start != caret || tag.argument.length) continue;
		auto name = tree.Slice(tag.name);
		if (name == "an") return alignment;
		if (name == "q") return wrap;
		if (name == "b" || name == "i" || name == "s" || name == "u") return toggle;
		if (name == "alpha" || (name.size() == 2 && name.back() == 'a' && name.front() >= '1' && name.front() <= '4')) return alpha;
	}
	return {};
}

namespace {
Tag const *CompletionTag(SyntaxTree const& tree, size_t caret) {
	for (auto const& tag : tree.Tags() | std::views::reverse) {
		if (caret < tag.name.start || caret > tag.span.End()) continue;
		if (tree.Blocks()[tag.block].kind != BlockKind::Override || tag.name.start != tag.span.start + 1) return nullptr;
		return &tag;
	}
	return nullptr;
}

std::vector<Completion> CompletionCandidates(AssFile& file, AssDialogue const& row, std::span<Evaluation const> models, size_t caret) {
	using Kind = Completion::Kind;
	if (models.empty()) return {};
	auto const& source = row.Text.get();
	auto tree = TargetView(models.front().tree, Target::Unspecified);
	if (source != tree->Source() || !tree->Utf16Offset(caret)) return {};
	auto tag = CompletionTag(*tree, caret);
	if (!tag) return {};
	bool mod_only = true;
	bool syntax_only = false;
	for (auto const& model : models) {
		auto bound = CompletionTag(*model.tree, caret);
		if (model.tree->Source() != source || !bound || bound->span != tag->span || bound->name != tag->name) return {};
		mod_only &= model.target == Target::VSFilterMod;
		syntax_only |= model.target == Target::Unspecified;
	}
	std::vector<Completion> choices;
	auto add = [&](Kind kind, TextSpan range, std::string text, int style = -1) {
		if (kind == Kind::Style && tree->Slice(range) == text) return;
		auto end = range.start + text.size() - (kind == Kind::Snippet ? 1 : 0);
		choices.push_back({.kind = kind, .replace = range, .text = std::move(text), .caret = end, .style = style});
	};
	for (auto value : ParameterChoices(*tree, caret)) add(Kind::Parameter, {.start = caret}, std::string(value));
	if (syntax_only) return choices;
	if (caret == tag->name.End()) {
		auto prefix = tree->Slice(tag->name);
		// Keep an exact tag ahead of longer spellings unless the list already offers its arguments.
		bool const show_exact = !tag->argument.length && choices.empty() && prefix != "r";
		for (auto const& def : Definitions()) {
			if ((!def.editor && !mod_only) || !def.name.starts_with(prefix) || def.name == "lua") continue;
			bool const snippet = !tag->argument.length && (def.name == "pos" || def.name == "move");
			if (def.name != prefix || (show_exact && !snippet)) add(Kind::Tag, tag->name, std::string(def.name));
			if (snippet) add(Kind::Snippet, tag->name, std::string(def.name) + "()");
		}
	}
	if (tree->Slice(tag->name) == "r" && !tag->parent && caret == tag->argument.End()
		&& std::ranges::none_of(models, [&](auto const& model) { return HasRendererScript(file, model.target); })) {
		auto graph = ass_style_resolution::BuildStyleDefinitions(file);
		auto lookup = [&](Target target) -> auto const& { return target == Target::Libass ? graph.libass : graph.xy; };
		auto const prefix = tree->Slice(tag->argument);
		for (auto const& [name, match] : lookup(models.front().target)) {
			if (match.row < 0 || !name.starts_with(prefix) || !ass_style_resolution::IsSafeResetName(name)) continue;
			auto command = "r" + name;
			if (Recognize(command).name != "r") continue;
			if (std::ranges::all_of(models, [&](Evaluation const& model) {
				auto const& table = lookup(model.target);
				auto found = table.find(name);
				return found != table.end() && found->second.row == match.row && ReadResetName(command, model.target) == name;
			})) add(Kind::Style, tag->argument, name, match.row);
		}
	}
	std::ranges::stable_sort(choices, {}, &Completion::text);
	choices.erase(std::ranges::unique(choices).begin(), choices.end());
	return choices;
}

bool BindsCompletion(AssFile& file, AssDialogue const& row, std::span<Evaluation const> models, size_t caret, Completion const& choice) {
	auto text = row.Text.get();
	text.replace(choice.replace.start, choice.replace.length, choice.text);
	auto candidate = ParseDialogueText(std::move(text));
	std::optional<EventCapture> capture;
	for (auto const& model : models) {
		auto view = TargetView(candidate, model.target);
		auto const& before = *model.tree;
		if (view->Blocks().size() != before.Blocks().size() || view->Tags().size() != before.Tags().size()) return false;
		auto ops = Bind(*view, model.target);
		auto tag = CompletionTag(*view, choice.caret);
		if (!tag) return false;
		for (auto const& op : ops) {
			auto const& next = view->Tags()[op.node];
			auto const& old = before.Tags()[op.node];
			if (old.parent != next.parent || old.block != next.block) return false;
			if (&next != tag) {
				if (old.span.start >= caret && (view->Slice(next.span) != before.Slice(old.span)
					|| op.transform != model.operations[op.node].transform)) return false;
				continue;
			}
			if (next.span.start != old.span.start || op.definition == nullptr || op.definition->name != view->Slice(next.name)
				|| op.binding == Binding::Ignored || op.binding == Binding::Unsupported) return false;
			if (choice.kind == Completion::Kind::Style) {
				if (op.transform || op.consumed != next.span || op.argument != next.argument || view->Slice(op.argument) != choice.text) return false;
				if (!capture) capture.emplace(file);
				auto event = capture->Capture(row, candidate, model.target);
				auto found = event.resets.find(choice.text);
				if (event.context.renderer_script || found == event.resets.end() || found->second != choice.style) return false;
			}
		}
	}
	return true;
}
}

std::vector<Completion> Completions(AssFile& file, AssDialogue const& row, std::span<Evaluation const> models, size_t caret) {
	auto choices = CompletionCandidates(file, row, models, caret);
	// Changing the command can change its transform support or how an existing argument list binds.
	std::erase_if(choices, [&](Completion const& choice) {
		return (choice.kind == Completion::Kind::Tag || choice.kind == Completion::Kind::Snippet)
			&& !BindsCompletion(file, row, models, caret, choice);
	});
	// A lone exact match has nothing to insert. Let the signature guide free-form input.
	if (choices.size() == 1 && choices.front().kind == Completion::Kind::Tag && choices.front().caret == caret) return {};
	return choices;
}

bool CheckCompletion(AssFile& file, AssDialogue const& row, std::span<Evaluation const> models, size_t caret, Completion const& choice) {
	auto current = CompletionCandidates(file, row, models, caret);
	return std::ranges::find(current, choice) != current.end() && BindsCompletion(file, row, models, caret, choice);
}

std::optional<LanguageParameter> ParameterAt(Evaluation const& line, size_t byte, HoverPosition position) {
	auto const& tags = line.tree->Tags();
	for (size_t i = tags.size(); i-- > 0;) {
		auto const& tag = tags[i];
		if (byte < tag.span.start || byte >= tag.span.End()) continue;
		// The insertion point before a command still belongs to its enclosing transform.
		if (position == HoverPosition::Caret && byte == tag.span.start && line.tree->Source()[byte] == '\\') continue;
		auto const& op = line.operations.at(i);
		auto def = op.definition;
		if (!def) return {};
		LanguageParameter result{.tree = line.tree, .target = line.target, .node = i, .definition = def,
			.parameter_count = op.parameters.size(), .unit = def->unit, .consumed = op.consumed};
		for (auto slot : tag.slots) {
			if (byte > slot.End()) continue;
			if (byte >= slot.start) result.source_slot = slot;
			auto parameter = std::ranges::lower_bound(op.parameters, slot.start, {}, &TextSpan::start);
			if (parameter != op.parameters.end() && parameter->start < slot.End()) {
				result.active_parameter = static_cast<size_t>(parameter - op.parameters.begin());
				if (result.source_slot && def->name == line.tree->Slice(tag.name) && parameter->End() <= slot.End()) result.value_span = *parameter;
			}
			break;
		}
		bool const function = def->shape == Shape::Function || def->shape == Shape::Transform;
		auto count = function ? result.parameter_count : 1U;
		if (!def->editor || (function && !ValidArity(*def, count, line.target))) {
			result.value_span.reset();
			return result;
		}
		auto active = function ? result.active_parameter : std::optional<size_t>{0};
		if (!active) return result;
		if (!function && tag.slots.empty() && byte >= tag.argument.start && op.argument == tag.argument && op.binding == Binding::Exact) {
			auto raw = line.tree->Slice(tag.argument);
			auto start = raw.find_first_not_of(" \t");
			if (start != raw.npos) result.value_span = TextSpan{.start = tag.argument.start + start, .length = raw.find_last_not_of(" \t") + 1 - start};
		}
		size_t index = 0;
		for (auto const& param : def->EditorParameters(count)) {
			if (!(param.arity_mask & (1U << (count - 1)))) continue;
			if (index++ != *active) continue;
			result.parameter = param;
			if (param.type == VariableDataType::BLOCK || param.classification == AssParameterClass::DRAWING) {
				result.value_span.reset();
				result.unit = {};
			}
			else if (param.classification == AssParameterClass::RELATIVE_TIME_START || param.classification == AssParameterClass::RELATIVE_TIME_END)
				result.unit = "ms";
			else if (def->writes == field::Fade) result.unit = "byte";
			else if (def->shape == Shape::Transform) result.unit = "ratio";
			else if (def->writes == field::Clip && count == 2) result.unit = "level";
			break;
		}
		if (!result.parameter) result.value_span.reset();
		return result;
	}
	return {};
}

std::optional<LanguageHover> HoverAt(Evaluation const& line, size_t byte, HoverPosition position) {
	auto parameter = ParameterAt(line, byte, position);
	if (!parameter) return {};
	auto i = parameter->node;
	auto def = parameter->definition;
	LanguageHover hover{std::move(*parameter), line.Affected(i)};
	if (def->writes == field::Position) hover.position = line.position;
	if (def->writes == field::Origin) hover.origin = line.OriginPoint();
	if (def->writes == field::Clip) {
		if (line.rectangle_clip.source == i) hover.rectangle = line.RectangleClip();
		if (line.vector_clip == i || line.vector_motion == i) hover.vector_clip = line.VectorClip();
	}
	Fields written = 0;
	for (auto const& write : line.writes) {
		if (write.node == i) {
			hover.writes.push_back(write);
			written |= write.field;
		}
		else if ((written & write.field) && !write.reads_previous && write.state == ValueState::Known)
			hover.overridden |= write.field;
	}
	// A replacement after visible text only shadows the remainder of the line.
	for (auto const& range : hover.impact.ranges) hover.overridden &= ~range.field;
	return hover;
}

EventSnapshot InspectEvent(AssFile& file, AssDialogue const& line, Snapshot tree, Target target) {
	return EventCapture(file).Capture(line, std::move(tree), target);
}
EventModels InspectTargets(AssFile& file, AssDialogue const& row, Snapshot const& tree, std::span<Target const> targets) {
	if (targets.empty()) return {};
	return EventCapture(file).CaptureTargets(row, tree, targets);
}
EventModels EventCapture::CaptureTargets(AssDialogue const& row, Snapshot const& tree, std::span<Target const> targets) {
	EventModels events;
	events.reserve(targets.size());
	for (auto target : targets) events.push_back(Capture(row, tree, target));
	return events;
}
std::vector<Context> TargetContexts(EventModels const& events) {
	std::vector<Context> contexts;
	contexts.reserve(events.size());
	for (auto const& event : events) {
		contexts.push_back(event.context);
	}
	return contexts;
}

Evaluation EventSnapshot::At(std::optional<int> video_ms, EvaluateMode mode, BoundDialogue const* bound) const {
	auto at = context;
	if (video_ms) {
		auto relative = static_cast<int64_t>(*video_ms) - start;
		if (!std::in_range<int>(relative)) throw std::out_of_range("relative event time");
		at.relative_ms = static_cast<int>(relative);
		at.video_ms = video_ms;
	}
	return Evaluate(tree, at, mode, bound);
}

Evaluation PictureAt(EventSnapshot const& event, std::pair<int, int> output, int video_ms, EvaluateMode mode) {
	if (video_ms < output.first || video_ms >= output.second) throw std::invalid_argument("outside_event");
	auto projected = event;
	projected.start = output.first;
	projected.context.duration_ms = output.second - output.first;
	return projected.At(video_ms, mode);
}

PictureMatch RankPicture(Evaluation const& line, PicturePoint point) {
	constexpr double tolerance = 6;
	PictureMatch match;
	auto span = [&](size_t i) { return line.tree->Tags().at(i).span; };
	if (line.placement) match.anchor = span(*line.placement);
	if (line.rectangle_clip.source) match.clip = span(*line.rectangle_clip.source);
	else if (line.vector_clip) match.clip = span(*line.vector_clip);
	match.source = match.anchor.value_or(match.clip.value_or(TextSpan{}));
	auto rect = line.RectangleClip();
	match.inverse = rect && rect->inverse;
	auto exclude = [&](PictureReason reason) {
		match.reason = reason;
		return match;
	};
	if (line.effect.Active()) return exclude(PictureReason::Scrolling);
	if (line.vector_clip) return exclude(PictureReason::Vector);
	if (line.target == Target::Unspecified || line.runs.empty() || !line.relative_ms || !std::isfinite(point.x) || !std::isfinite(point.y)
		|| !std::isfinite(point.scale_x) || !std::isfinite(point.scale_y) || point.scale_x <= 0 || point.scale_y <= 0
		|| (line.uncertain_line & (field::Position | field::Clip)) || (line.placement && !line.position) || (match.clip && !rect))
		return exclude(PictureReason::Unresolved);
	if (line.FullyTransparent()) return exclude(PictureReason::Transparent);
	auto distance = [&](double x, double y) { return std::hypot((x - point.x) * point.scale_x, (y - point.y) * point.scale_y); };
	double edge = 0;
	if (rect) {
		auto [l, t, r, b] = rect->coordinates;
		if (!(l < r && t < b)) return exclude(PictureReason::Unresolved);
		bool inside = point.x >= l && point.x < r && point.y >= t && point.y < b;
		if (inside == rect->inverse) return exclude(PictureReason::Clipped);
		auto x = std::clamp(point.x, l, r), y = std::clamp(point.y, t, b);
		edge = std::min({distance(x, t), distance(x, b), distance(l, y), distance(r, y)});
	}
	if (auto p = line.position; p && distance(p->x, p->y) <= tolerance) {
		match.rank = PictureRank::Anchor;
		match.distance = distance(p->x, p->y);
		match.source = span(p->source);
	}
	else if (rect) {
		match.rank = edge <= tolerance ? PictureRank::Edge : PictureRank::Inside;
		match.distance = edge <= tolerance ? edge : 0;
		match.source = span(rect->source);
	}
	return match;
}

std::optional<int> EventSnapshot::StyleDefinitionAt(Evaluation const& line, size_t byte) const {
	if (line.target != context.target || !line.tree || !tree || byte > tree->Source().size() || line.tree->Source() != tree->Source()) {
		return {};
	}
	int index = event_style;
	for (auto const& op : line.operations) {
		auto const span = op.consumed;
		if (byte < span.start || byte >= span.End() || op.definition == nullptr || op.definition->name != "r") {
			continue;
		}
		// The editor may supply a buffer-only evaluation without the document script header.
		if (op.transform || context.renderer_script) {
			return {};
		}
		if (op.argument.length != 0) {
			auto const found = resets.find(line.tree->Slice(op.argument));
			if (found == resets.end()) {
				return {};
			}
			index = found->second;
		}
		break;
	}
	if (index < 0) {
		return {};
	}
	return index;
}

EventSnapshot DocumentRow::Event() const {
	EventSnapshot event{.id = id, .start = start, .style = style, .event_style = event_style, .resets = resets, .tree = tree, .context = *base};
	event.context.input = input;
	event.context.effect = effect;
	event.context.duration_ms = duration;
	return event;
}

Evaluation DocumentRow::At(std::optional<int> video_ms) const {
	return Event().At(video_ms);
}

std::shared_ptr<DocumentRow const> DocumentSnapshot::Find(int id) const {
	auto it = std::ranges::lower_bound(rows, id, {}, &DocumentRow::id);
	return it != rows.end() && (*it)->id == id ? *it : nullptr;
}

std::optional<EventQuery> Workspace::Query(Document const& source, int id, std::optional<int> video_ms,
	std::stop_token const& stop) const {
	if (!Current(source) || stop.stop_requested()) {
		return {};
	}
	auto const row = source->Find(id);
	if (!row) {
		return {};
	}
	auto line = row->At(video_ms);
	if (stop.stop_requested()) {
		return {};
	}
	return EventQuery{.source = source, .id = id, .line = std::move(line)};
}

FrameObservation Workspace::ObserveFrame(Document const& source, std::string renderer, int video_ms,
	VideoFrame const& background, VideoFrame const& composite) const {
	if (!Current(source)) throw std::invalid_argument("stale_snapshot");
	if (source->target == Target::Unspecified || renderer.empty()) throw std::invalid_argument("missing_renderer");
	return {DiffVideoFrames(background, composite), source, std::move(renderer), video_ms};
}

Document Workspace::Update(AssFile& file, uint64_t document, int64_t revision, Target target, std::stop_token const& stop) {
	if (stop.stop_requested()) return {};
	EventCapture definitions(file);
	auto next = std::make_shared<DocumentSnapshot>();
	for (auto const& entry : definitions.graph.styles) {
		auto const style = entry.style->RenderedDefinition();
		auto& value = definitions.styles.at(entry.index);
		value = ReadStyleValues(style);
		next->styles.emplace_back(style.name, *value);
	}
	next->order.reserve(file.Events.size());
	next->document = document;
	next->revision = revision;
	next->target = target;
	next->script = definitions.script;
	next->script.target = target;
	next->script.renderer_script = target == Target::VSFilterMod && definitions.mod_script;
	next->lookup = target == Target::Libass ? definitions.graph.libass : definitions.graph.xy;
	bool const same_document = current && current->document == document;
	bool const same_definitions = same_document && current->script == next->script
		&& current->styles == next->styles && current->lookup == next->lookup;
	std::vector<std::shared_ptr<Context const>> bases(next->styles.size() + 1);
	next->rows.reserve(file.Events.size());
	bool ordered = true;
	for (auto const& line : file.Events) {
		if (stop.stop_requested()) return {};
		auto previous = same_document ? current->Find(line.Id) : nullptr;
		bool same_text = previous && previous->tree->Source() == line.Text.get();
		if (!same_text || !same_definitions || previous->style != line.Style.get() || previous->effect != line.Effect.get()
			|| previous->input != FileInput(!line.ExtradataIds.get().empty()) || previous->start != line.Start.GetMillisecond()
			|| previous->duration != line.End.GetMillisecond() - previous->start) {
			auto tree = same_text ? previous->tree : ParseDialogueText(line.Text.get());
			auto event = definitions.Capture(line, std::move(tree), target, previous.get());
			if (!previous || previous->Event() != event) {
				auto& context = event.context;
				DocumentRow row{.id = event.id, .start = event.start, .duration = context.duration_ms.value(), .event_style = event.event_style,
					.style = std::move(event.style), .effect = std::move(context.effect), .input = context.input, .tree = std::move(event.tree), .resets = std::move(event.resets)};
				context.effect.clear();
				context.duration_ms.reset();
				context.input = EventInput::Direct;
				if (row.resets.empty()) {
					auto& base = bases.at(row.event_style + 1);
					if (!base) base = std::make_shared<Context const>(std::move(context));
					row.base = base;
				}
				else row.base = std::make_shared<Context const>(std::move(context));
				previous = std::make_shared<DocumentRow const>(std::move(row));
			}
		}
		next->order.push_back(line.Id);
		// All references from this event are contiguous in each style's list.
		auto reference = [&](int index) {
			if (index < 0) return;
			auto& ids = next->references[index];
			if (ids.empty() || ids.back() != line.Id) ids.push_back(line.Id);
		};
		reference(previous->event_style);
		for (auto const& [name, index] : previous->resets) reference(index);
		if (!next->rows.empty() && next->rows.back()->id >= previous->id) ordered = false;
		next->rows.push_back(std::move(previous));
	}
	if (!ordered) {
		std::ranges::sort(next->rows, {}, &DocumentRow::id);
		if (std::ranges::adjacent_find(next->rows, {}, &DocumentRow::id) != next->rows.end())
			throw std::logic_error("duplicate event identity");
	}
	if (stop.stop_requested()) return {};
	current = std::move(next);
	return current;
}
}
