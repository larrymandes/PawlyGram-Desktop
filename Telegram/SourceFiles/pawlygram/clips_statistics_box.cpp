// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_statistics_box.h"

#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "pawlygram/clips_catalog.h"
#include "pawlygram/clips_statistics.h"
#include "pawlygram/clips_topics.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include <QtCore/QDateTime>
#include <algorithm>

namespace Pawlygram::Clips {
namespace {

QString Tr(const char16_t *en, const char16_t *ru) {
	const auto &lang = Lang::GetInstance();
	return QString::fromUtf16(lang.id().startsWith(u"ru", Qt::CaseInsensitive)
		|| lang.baseId().startsWith(u"ru", Qt::CaseInsensitive) ? ru : en);
}

template <typename Map, typename Key>
auto Get(const Map &map, Key key) -> typename Map::mapped_type {
	const auto i = map.find(key);
	return i == map.end() ? typename Map::mapped_type() : i->second;
}

QString CountText(const StatCounts &v) {
	using Field = std::uint64_t StatCounts::*;
	struct Pair { const char16_t *en; const char16_t *ru; Field field; };
	static constexpr Pair labels[] = {
		{ u"Viewed", u"Просмотрено", &StatCounts::views }, { u"Photo posts", u"Из них с фото", &StatCounts::photos },
		{ u"Carousels", u"Карусели", &StatCounts::albums }, { u"Completed", u"Досмотры", &StatCounts::completions },
		{ u"Skipped early", u"Быстрые пропуски", &StatCounts::skips }, { u"Likes", u"Лайки", &StatCounts::likes },
		{ u"Commented", u"С комментариями", &StatCounts::comments }, { u"Shared", u"Отправлено", &StatCounts::shares },
		{ u"Interesting", u"Интересно", &StatCounts::positive }, { u"Not interested", u"Неинтересно", &StatCounts::negative },
	};
	QStringList lines;
	for (const auto &label : labels) {
		lines.push_back(Tr(label.en, label.ru) + u": "_q + QString::number(v.*(label.field)));
	}
	return lines.join(u'\n');
}

QString Score(double weight) {
	return (weight >= .005 ? u"+"_q : QString()) +
		(std::abs(weight) < .005 ? u"0"_q : QString::number(weight, 'f', 2));
}

struct Choice { std::uint64_t id; QString name; double score = 0; };

// Selected ids live in the enclosing box, not in widgets: search and pagination
// can rebuild rows without losing edits. Only the visible batch is materialized.
void SearchRows(not_null<Ui::GenericBox*> box, std::vector<Choice> choices,
		Fn<void(not_null<Ui::VerticalLayout*>, const Choice&)> row) {
	const auto search = box->addRow(object_ptr<Ui::InputField>(
		box, st::settingsDeviceName, rpl::single(Tr(u"Search", u"Поиск"))));
	const auto list = box->addRow(object_ptr<Ui::VerticalLayout>(box), style::margins());
	struct State { QString query; int limit = 30; };
	const auto state = box->lifetime().make_state<State>();
	const auto rebuild = box->lifetime().make_state<Fn<void()>>();
	*rebuild = [=, choices = std::move(choices), row = std::move(row)] {
		list->clear();
		auto count = 0;
		for (const auto &value : choices) {
			if (!value.name.contains(state->query, Qt::CaseInsensitive)
					&& !QString::number(value.id).contains(state->query)) continue;
			if (count < state->limit) row(list, value);
			++count;
		}
		if (!count) Ui::AddDividerText(list, rpl::single(Tr(u"No results", u"Ничего не найдено")));
		if (count > state->limit) {
			Settings::AddButtonWithIcon(list,
				rpl::single(Tr(u"Show more", u"Показать ещё")), st::settingsButtonNoIcon)
				->setClickedCallback([=] {
					state->limit += 30;
					crl::on_main(box, [=] { (*rebuild)(); });
				});
		}
	};
	search->changes() | rpl::on_next([=] {
		state->query = search->getLastText().trimmed();
		state->limit = 30;
		(*rebuild)();
	}, search->lifetime());
	(*rebuild)();
}

} // namespace

void ShowHiddenClips(not_null<Window::SessionController*> controller, bool authors) {
	const auto session = &controller->session();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto h = LoadLocalHistory(*session);
		struct State { std::set<std::uint64_t> initial, staged; };
		const auto state = box->lifetime().make_state<State>();
		auto names = std::map<std::uint64_t,QString>();
		if (authors) {
			state->initial.insert(h.hiddenAuthors.begin(), h.hiddenAuthors.end());
			for (const auto &[id, s] : h.authorNames) names.emplace(id, QString::fromStdString(s));
			for (const auto &[key, e] : h.events) {
				if (e.author && *e.author) names.try_emplace(*e.author, QString::number(*e.author));
			}
		} else {
			state->initial.insert(h.hiddenTags.begin(), h.hiddenTags.end());
			const auto rules = CurrentTopicRules();
			for (const auto &[id, name] : rules.names()) names.emplace(id, name);
		}
		for (const auto id : state->initial) names.try_emplace(id, QString::number(id));
		state->staged = state->initial;
		std::vector<Choice> choices;
		for (auto &[id,name] : names) choices.push_back({ id, std::move(name) });
		std::sort(choices.begin(), choices.end(), [=](const auto &a, const auto &b) {
			const auto ah = state->initial.contains(a.id), bh = state->initial.contains(b.id);
			return ah != bh ? ah : QString::localeAwareCompare(a.name,b.name) < 0;
		});
		box->setTitle(rpl::single(authors ? Tr(u"Hidden creators", u"Скрытые авторы") : Tr(u"Hidden topics", u"Скрытые темы")));
		Ui::AddDividerText(box->verticalLayout(), rpl::single(Tr(
			u"Checked entries will be hidden from your feed. Changes apply when saved.",
			u"Отмеченные элементы будут скрыты из вашей ленты после сохранения.")));
		SearchRows(box, std::move(choices), [=](not_null<Ui::VerticalLayout*> list,const Choice &c) {
			const auto id = c.id;
			const auto button = Settings::AddButtonWithIcon(list, rpl::single(c.name), st::settingsButtonNoIcon);
			button->toggleOn(rpl::single(state->staged.contains(id)));
			button->toggledChanges() | rpl::on_next([=](bool enabled) {
				if (enabled) state->staged.insert(id); else state->staged.erase(id);
			}, button->lifetime());
		});
		box->addButton(tr::lng_settings_save(), [=] {
			auto live = LoadLocalHistory(*session);
			const auto apply = [&](auto &set) {
				using Id = typename std::decay_t<decltype(set)>::value_type;
				for (const auto id : state->staged) if (!state->initial.contains(id)) set.insert(Id(id));
				for (const auto id : state->initial) if (!state->staged.contains(id)) set.erase(Id(id));
			};
			if (authors) apply(live.hiddenAuthors); else apply(live.hiddenTags);
			SaveLocalHistory(*session, live);
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void ShowClipStatistics(not_null<Window::SessionController*> controller) {
	// All metrics remain local. Missing current index rows use retained event
	// features, so history remains inspectable even with no network or consent.
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto history = LoadLocalHistory(controller->session());
		const auto rules = CurrentTopicRules();
		const auto &names = rules.names();
		std::vector<RankTag> subjects;
		for (const auto &[id, name] : names) subjects.push_back({ id, {}, {}, {}, 2 });
		const auto stats = std::make_shared<LocalStatistics>(CalculateStats(history, subjects,
			QDateTime::currentMSecsSinceEpoch() / 1000.));
		box->setTitle(rpl::single(Tr(u"Clips statistics", u"Статистика клипов")));
		Ui::AddDividerText(box->verticalLayout(), rpl::single(CountText(stats->total)));
		std::vector<Choice> choices;
		for (const auto &[id, name] : names) choices.push_back({ id, name, Get(stats->model.longTerm, id) });
		std::sort(choices.begin(), choices.end(), [](const auto &a, const auto &b) {
			return a.score != b.score ? a.score > b.score : a.id < b.id;
		});
		SearchRows(box, std::move(choices), [=, imported = history.imported, manual = history.adjustments]
				(not_null<Ui::VerticalLayout*> rows, const Choice &c) {
			const auto id = TopicId(c.id);
			const auto name = c.name;
			Settings::AddButtonWithLabel(rows, rpl::single(name), rpl::single(Score(c.score)),
				st::settingsButtonNoIcon)->setClickedCallback([=] {
				const auto seed = Get(imported, id) * stats->importedDecay;
				const auto adjustment = Get(manual, id);
				const auto summary = name + u"\n\n"_q + CountText(Get(stats->counts, id))
					+ u"\n\n"_q + Tr(u"Learned", u"По просмотрам") + u": "_q + Score(c.score - seed - adjustment)
					+ u"\n"_q + Tr(u"Recent", u"Недавно") + u": "_q + Score(Get(stats->model.recent, id))
					+ u"\n"_q + Tr(u"Imported", u"Импорт") + u": "_q + Score(seed)
					+ u"\n"_q + Tr(u"Manual", u"Вручную") + u": "_q + Score(adjustment);
				controller->show(Ui::MakeInformBox(summary));
			});
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ConfirmResetWatched(not_null<Window::SessionController*> controller) {
	controller->show(Ui::MakeConfirmBox({
		.text = rpl::single(Tr(u"Show watched clips again? Your likes, interests, statistics and hidden topics will stay.",
			u"Снова показывать просмотренные клипы? Лайки, интересы, статистика и скрытые темы сохранятся.")),
		.confirmed = [=] {
			auto history = LoadLocalHistory(controller->session());
			history.resetSeen();
			SaveLocalHistory(controller->session(), history);
		},
	}));
}

} // namespace Pawlygram::Clips
