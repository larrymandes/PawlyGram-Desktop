// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_watch_history.h"
#include "pawlygram/clips_domain.h"
#include "pawlygram/clips_section.h"
#include "pawlygram/clips_session_policy.h"
#include "lang/lang_instance.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "ui/boxes/confirm_box.h"
#include "window/section_memento.h"
#include "window/window_session_controller.h"
#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QVBoxLayout>
namespace Pawlygram::Clips {
namespace {
QString L(const char *en,const char *ru){return QString::fromUtf8(Lang::GetInstance().id().startsWith(u"ru")?ru:en);}
QJsonObject Get(Main::Session&s){return QJsonDocument::fromJson(s.settings().clipsLibrary()).object();}
void Set(Main::Session&s,QJsonObject o){s.settings().setClipsLibrary(QJsonDocument(o).toJson(QJsonDocument::Compact));s.saveSettingsDelayed();}
constexpr auto key=u"watchLibraryV1";
}
void RecordWatch(Main::Session &s,const QUrl &url,const QString &author) {
	const auto post=CanonicalPost(url.toString());
	const auto id=Policy::PostId(post);
	if(!s.settings().clipsPreferences().saveHistory || id.isEmpty())return;
	auto obj=Get(s);
	QJsonArray rows;
	rows.append(QJsonObject{{u"link"_q,post.toString()},{u"at"_q,QDateTime::currentSecsSinceEpoch()},{u"author"_q,author.left(160)}});
	for(const auto &row:obj.value(QString(key)).toArray()){
		if(rows.size()==300)break;
		if(Policy::PostId(QUrl(row.toObject().value(u"link"_q).toString()))!=id)rows.append(row);
	}
	obj.insert(QString(key),rows);Set(s,std::move(obj));
}
void ShowWatchHistory(not_null<Window::SessionController*> c) {
	c->show(Box([weak=base::make_weak(c.get())](not_null<Ui::GenericBox*> box){
		if(!weak)return;
		box->setTitle(rpl::single(L("Watch history","История просмотров")));
		box->setWidth(st::boxWideWidth);
		auto host=box->addRow(object_ptr<Ui::RpWidget>(box));
		host->resize(host->width(),style::ConvertScale(325));
		auto list=new QListWidget(host);
		auto palette=list->palette();palette.setColor(QPalette::Base,st::windowBg->c);palette.setColor(QPalette::Text,st::windowFg->c);
		palette.setColor(QPalette::Highlight,st::activeButtonBg->c);list->setPalette(palette);
		list->setAccessibleName(L("Recently watched clips","Недавно просмотренные клипы"));
		auto layout=new QVBoxLayout(host);layout->setContentsMargins(0,0,0,0);layout->addWidget(list);
		const auto fill=[weak,list]{if(!weak)return;list->clear();QDate last;
			for(const auto &value:Get(weak->session()).value(QString(key)).toArray()){
				const auto row=value.toObject();
				const auto url=CanonicalPost(row.value(u"link"_q).toString());if(Policy::PostId(url).isEmpty())continue;
				const auto time=QDateTime::fromSecsSinceEpoch(row.value(u"at"_q).toInteger()).toLocalTime();
				if(time.date()!=last){last=time.date();auto title=new QListWidgetItem(QLocale().toString(last,QLocale::LongFormat),list);
					title->setFlags(Qt::ItemIsEnabled);auto f=title->font();f.setBold(true);title->setFont(f);}
				const auto author=row.value(u"author"_q).toString();
				auto item=new QListWidgetItem(time.time().toString(QStringLiteral("HH:mm"))+QStringLiteral("  ·  ")
					+(author.isEmpty()?url.path().section(QChar('/'),1,1):author)+QStringLiteral("  ·  ")+url.fileName(),list);
				item->setData(Qt::UserRole,url.toString());
			}
			if(!list->count()){auto item=new QListWidgetItem(L("No clips watched yet","История пока пуста"),list);item->setFlags(Qt::NoItemFlags);}
		};fill();
		QObject::connect(list,&QListWidget::itemActivated,list,[weak,box](QListWidgetItem *row){
			if(!weak)return;
			const auto link=CanonicalPost(row->data(Qt::UserRole).toString());if(link.isEmpty())return;
			box->closeBox();if(weak)weak->showSection(MakeSection(link,0,0));
		});
		box->addLeftButton(rpl::single(L("Clear history","Очистить историю")),[weak,list,fill]{
			if(!weak)return;
			QPointer<QListWidget> guard(list);
			if(QMessageBox::question(list,L("Clear watch history?","Очистить историю просмотров?"),
				L("This only removes the list from this account. Likes and recommendations stay unchanged.",
				"Будет удалён только список для этого аккаунта. Лайки и рекомендации сохранятся."),
				QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes||!weak||!guard)return;
			auto o=Get(weak->session());o.remove(QString(key));Set(weak->session(),std::move(o));fill();
		});
		box->addButton(rpl::single(L("Close","Закрыть")),[=]{box->closeBox();});
	}));
}
} // namespace Pawlygram::Clips
