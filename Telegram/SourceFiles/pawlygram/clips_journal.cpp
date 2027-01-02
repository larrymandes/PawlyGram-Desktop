// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_journal.h"

#include "core/application.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "ui/boxes/confirm_box.h"
#include "window/window_session_controller.h"

#include <QtCore/QDateTime>
#include <QtCore/QMimeData>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QSysInfo>
#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>
#include <deque>
#include <map>

namespace Pawlygram::Clips {
namespace {
// All journal surfaces and hooks run on the account's UI thread.
using SessionKey = const Main::Session*;
struct Entry { QTime at; JournalEvent event; int metric; };
using Entries = std::deque<Entry>;
std::map<SessionKey,Entries> &Sessions() { static std::map<SessionKey,Entries> data; return data; }
QString L(const char *ru,const char *en){return QString::fromUtf8(Lang::Id().startsWith(u"ru")?ru:en);}
QString Name(JournalEvent e) {
	switch(e){
	case JournalEvent::CatalogReady:return L("Индекс проверен","Index verified");
	case JournalEvent::CatalogDenied:return L("Индекс недоступен по правилам","Index disabled by policy");
	case JournalEvent::CatalogFailed:return L("Не удалось проверить индекс","Index check failed");
	case JournalEvent::CatalogPage:return L("Страница рекомендаций","Recommendations page");
	case JournalEvent::ConsentConfirmed:return L("Доступ подтверждён","Access confirmed");
	case JournalEvent::ConsentDenied:return L("Доступ не подтверждён","Access not confirmed");
	case JournalEvent::FriendPage:return L("Страница ленты друзей","Friends page");
	case JournalEvent::LikedPage:return L("Страница понравившихся","Liked page");
	case JournalEvent::ReactionApplied:return L("Реакция подтверждена","Reaction confirmed");
	case JournalEvent::ReactionFailed:return L("Реакция не подтверждена","Reaction not confirmed");
	case JournalEvent::ThreadOpened:return L("Открыты комментарии","Discussion opened");
	case JournalEvent::MediaReady:return L("Медиа готово","Media ready");
	case JournalEvent::MediaFailed:return L("Медиа недоступно","Media unavailable");
	case JournalEvent::PlaybackRetry:return L("Повтор воспроизведения","Playback retry");
	case JournalEvent::InterestsImported:return L("Интересы применены","Interests applied");
	case JournalEvent::InterestsExported:return L("Интересы экспортированы","Interests exported");
	case JournalEvent::InterestsReset:return L("Интересы сброшены","Interests reset");
	case JournalEvent::GuestComplete:return L("Анализ репостов завершён","Repost analysis complete");
	case JournalEvent::GuestUnavailable:return L("Анализ репостов не завершён","Repost analysis incomplete");
	case JournalEvent::ReviewConfirmed:return L("Решение подтверждено","Review decision confirmed");
	case JournalEvent::ReviewUnconfirmed:return L("Нет подтверждения решения","Review decision not confirmed");
	}
	return {};
}
QString Text(Main::Session &session,const QString &query) {
	QStringList lines;
	const auto header=QStringLiteral("PawlyGram · %1 · %2").arg(QCoreApplication::applicationVersion(),QSysInfo::prettyProductName());
	if(query.isEmpty()||header.contains(query,Qt::CaseInsensitive))lines.push_back(header);
	const auto it=Sessions().find(&session);
	if(it!=Sessions().end())for(const auto &row:it->second){
		auto line=row.at.toString(QStringLiteral("HH:mm:ss.zzz"))+QStringLiteral("  ")+Name(row.event);
		if(row.metric>=0)line+=QStringLiteral(" · ")+QString::number(row.metric);
		if(query.isEmpty()||line.contains(query,Qt::CaseInsensitive))lines.push_back(line);
	}
	return lines.join(QLatin1Char('\n'));
}
class JournalBox final : public QObject {
public:
	JournalBox(not_null<Ui::GenericBox*> box,not_null<Window::SessionController*> c)
	:QObject(box),_box(box),_controller(base::make_weak(c)),_session(base::make_weak(&c->session())){
		box->setTitle(rpl::single(L("Журнал клипов","Clips log")));
		box->setWidth(st::boxWideWidth);
		_host=box->addRow(object_ptr<Ui::RpWidget>(box));_host->resize(_host->width(),320);
		auto p=_host->palette();p.setColor(QPalette::Window,st::windowBg->c);p.setColor(QPalette::Base,st::windowBg->c);
		p.setColor(QPalette::Text,st::windowFg->c);p.setColor(QPalette::Button,st::windowBg->c);p.setColor(QPalette::ButtonText,st::windowFg->c);
		p.setColor(QPalette::Highlight,st::activeButtonBg->c);_host->setPalette(p);
		auto layout=new QVBoxLayout(_host);layout->setContentsMargins(0,0,0,0);
		_search=new QLineEdit(_host);_search->setPlaceholderText(L("Поиск по журналу","Search log"));layout->addWidget(_search);
		_text=new QPlainTextEdit(_host);_text->setReadOnly(true);layout->addWidget(_text,1);
		auto actions=new QHBoxLayout;layout->addLayout(actions);
		button(actions,L("Обновить","Refresh"),[this]{reload();});
		button(actions,L("Копировать","Copy"),[this]{
			// Limit clipboard history/cloud sync on Windows (as iOS uses localOnly).
			auto data=new QMimeData;data->setText(_text->toPlainText());
			data->setData(QStringLiteral("application/x-qt-windows-mime;value=\"ExcludeClipboardContentFromMonitorProcessing\""),QByteArray(4,char(0)));
			data->setData(QStringLiteral("application/x-qt-windows-mime;value=\"CanIncludeInClipboardHistory\""),QByteArray(4,char(0)));
			data->setData(QStringLiteral("application/x-qt-windows-mime;value=\"CanUploadToCloudClipboard\""),QByteArray(4,char(0)));
			QApplication::clipboard()->setMimeData(data);
		});
		button(actions,L("Сохранить TXT","Save TXT"),[this]{save();});
		button(actions,L("Очистить","Clear"),[this]{auto it=Sessions().find(_session.get());if(it!=Sessions().end())it->second.clear();reload();});
		connect(_search,&QLineEdit::textChanged,this,[this]{reload();});
		box->addButton(tr::lng_close(),[this]{_box->closeBox();});
		box->boxClosing()|rpl::on_next([this]{_closed=true;},box->lifetime());
		reload();
	}
private:
	template<class Callable>void button(QHBoxLayout *layout,QString text,Callable callback) {
		auto b=new QPushButton(text,_host);layout->addWidget(b);
		connect(b,&QPushButton::clicked,this,[this,callback]{if(live())callback();});
	}
	bool live() const{return !_closed&&_controller&&_session&&&_controller->session()==_session.get()&&!Core::App().passcodeLocked();}
	void reload(){if(live())_text->setPlainText(Text(*_session.get(),_search->text().trimmed()));}
	void save(){
		if(_picker)return;
		auto picker=new QFileDialog(_host,L("Сохранить полный журнал","Save full log"));_picker=picker;
		picker->setAttribute(Qt::WA_DeleteOnClose);picker->setWindowModality(Qt::WindowModal);
		picker->setAcceptMode(QFileDialog::AcceptSave);picker->setDefaultSuffix(QStringLiteral("txt"));
		picker->setNameFilter(QStringLiteral("Text (*.txt)"));picker->selectFile(QStringLiteral("PawlyGram-log.txt"));
		connect(picker,&QFileDialog::fileSelected,this,[this](QString path){
			if(!live()||path.isEmpty())return;
			const auto bytes=Text(*_session.get(),{}).toUtf8();QSaveFile file(path);
			if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit())_controller->showToast(L("Не удалось сохранить журнал.","Could not save log."));
			else _controller->showToast(L("Журнал сохранён.","Log saved."));
		});
		picker->open();
	}
	not_null<Ui::GenericBox*> _box;
	base::weak_ptr<Window::SessionController> _controller;
	base::weak_ptr<Main::Session> _session;
	Ui::RpWidget *_host=nullptr;
	QLineEdit *_search=nullptr;
	QPlainTextEdit *_text=nullptr;
	QPointer<QFileDialog> _picker;
	bool _closed=false;
};
} // namespace
void NoteJournal(Main::Session &session,JournalEvent event,int metric) {
	auto [it,inserted]=Sessions().try_emplace(&session);
	if (inserted)session.lifetime().add([key=&session]{Sessions().erase(key);});
	auto &entries=it->second;
	if(entries.size()>=500)entries.pop_front();
	entries.push_back({QTime::currentTime(),event,(metric>=0&&metric<=10000000)?metric:-1});
}
void ShowJournal(not_null<Window::SessionController*> c) {
	c->show(Box([=](not_null<Ui::GenericBox*> box){new JournalBox(box,c);}));
}
} // namespace Pawlygram::Clips
