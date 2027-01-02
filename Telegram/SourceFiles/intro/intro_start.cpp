/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "intro/intro_start.h"

#include "intro/intro_qr.h"
#include "pawlygram/clips_appearance.h"
#include "ui/widgets/buttons.h"
#include "styles/style_intro.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_app_config.h"

namespace Intro {
namespace details {

StartWidget::StartWidget(
	QWidget *parent,
	not_null<Main::Account*> account,
	not_null<Data*> data)
: Step(parent, account, data, true) {
	setMouseTracking(true);
	const auto id = Lang::Id();
	const auto ru = id.isEmpty() ? QLocale::system().language() == QLocale::Russian : id.startsWith(u"ru");
	_previous = Ui::CreateChild<Ui::LinkButton>(this, ru ? u"← Назад"_q : u"← Back"_q);
	_next = Ui::CreateChild<Ui::LinkButton>(this, ru ? u"Дальше →"_q : u"Next →"_q);
	_previous->setFocusPolicy(Qt::TabFocus);
	_next->setFocusPolicy(Qt::TabFocus);
	_previous->setClickedCallback([=, this] { setPage(_page-1); });
	_next->setClickedCallback([=, this] { setPage(_page+1); });
	setPage(0);
	show();
}

void StartWidget::setPage(int value) {
	if (value < 0 || value >= Pawlygram::Appearance::PageCount) return;
	_page = value;
	const auto id = Lang::Id();
	const auto ru = id.isEmpty() ? QLocale::system().language() == QLocale::Russian : id.startsWith(u"ru");
	const auto page = Pawlygram::Appearance::Tour(_page, ru);
	setTitleText(rpl::single(page.title + u" · %1/%2"_q.arg(_page+1).arg(Pawlygram::Appearance::PageCount)));
	setDescriptionText(rpl::single(page.text));
	_previous->setDisabled(_page == 0);
	_next->setDisabled(_page+1 == Pawlygram::Appearance::PageCount);
	positionTourLinks();
}

void StartWidget::positionTourLinks() {
	if (!_next || !_previous) return;
	const auto y = contentTop() + st::introNextTop - st::introLinkTop - _next->height()/2;
	_previous->moveToLeft(width()/2 - _previous->width() - st::introSettingsSkip, y);
	_next->moveToLeft(width()/2 + st::introSettingsSkip, y);
}

void StartWidget::resizeEvent(QResizeEvent *event) {
	Step::resizeEvent(event);
	positionTourLinks();
}

void StartWidget::keyPressEvent(QKeyEvent *event) {
	if (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right) {
		setPage(_page + (event->key() == Qt::Key_Right ? 1 : -1));
		event->accept();
		return;
	}
	Step::keyPressEvent(event);
}

void StartWidget::submit() {
	account().destroyStaleAuthorizationKeys();
	goNext<QrWidget>();
}

rpl::producer<QString> StartWidget::nextButtonText() const {
	return tr::lng_start_msgs();
}

rpl::producer<> StartWidget::nextButtonFocusRequests() const {
	return _nextButtonFocusRequests.events();
}

void StartWidget::activate() {
	Step::activate();
	setInnerFocus();
}

void StartWidget::setInnerFocus() {
	_nextButtonFocusRequests.fire({});
}

} // namespace details
} // namespace Intro
