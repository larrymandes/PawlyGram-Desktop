// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_interests_box.h"

#include "pawlygram/clips_catalog.h"
#include "pawlygram/clips_interests.h"
#include "pawlygram/clips_session_policy.h"
#include "pawlygram/clips_journal.h"
#include "core/application.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "ui/boxes/confirm_box.h"
#include "window/window_session_controller.h"

#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QTimer>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDoubleSpinBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace Pawlygram::Clips {
namespace {
QString L(const char *ru,const char *en){
	return QString::fromUtf8(Lang::Id().startsWith(u"ru")?ru:en);
}
class Interests final : public QObject {
public:
	Interests(not_null<Ui::GenericBox*> box,not_null<Window::SessionController*> c)
	:QObject(box),_box(box),_controller(base::make_weak(c)),_session(base::make_weak(&c->session())),_catalog(&c->session()){
		box->setTitle(rpl::single(L("Интересы и рекомендации","Interests and recommendations")));
		box->setWidth(st::boxWideWidth);
		_host=box->addRow(object_ptr<Ui::RpWidget>(box));
		_host->resize(_host->width(),370);
		auto p=_host->palette();
		p.setColor(QPalette::Window,st::windowBg->c);p.setColor(QPalette::WindowText,st::windowFg->c);
		p.setColor(QPalette::Button,st::windowBg->c);p.setColor(QPalette::ButtonText,st::windowFg->c);
		p.setColor(QPalette::Base,st::windowBg->c);p.setColor(QPalette::Text,st::windowFg->c);p.setColor(QPalette::Highlight,st::activeButtonBg->c);
		_host->setPalette(p);
		auto layout=new QVBoxLayout(_host);
		layout->setContentsMargins(0,0,0,0);
		_status=new QLabel(_host);_status->setTextFormat(Qt::PlainText);_status->setWordWrap(true);
		layout->addWidget(_status);
		_weights=new QListWidget(_host);
		_weights->setAccessibleName(L("Темы и их веса","Topics and weights"));layout->addWidget(_weights,1);
		_actions=new QWidget(_host);auto commands=new QHBoxLayout(_actions);commands->setContentsMargins(0,0,0,0);
		button(commands,L("Из JSON","Import JSON"),[this]{file(false);});
		button(commands,L("В JSON","Export JSON"),[this]{file(true);});
		button(commands,L("Сбросить профиль","Reset profile"),[this]{reset();});
		layout->addWidget(_actions);
		_edit=new QWidget(_host);auto edit=new QHBoxLayout(_edit);edit->setContentsMargins(0,0,0,0);
		_topics=new QComboBox(_edit);
		_topics->setAccessibleName(L("Изменить тему","Adjust topic"));
		auto rules=CurrentTopicRules();
		for(auto id:rules.search({}))_topics->addItem(rules.names().at(id),uint(id));
		edit->addWidget(_topics,1);
		_value=new QDoubleSpinBox(_edit);_value->setRange(-12,12);_value->setDecimals(1);
		_value->setAccessibleName(L("Поправка от −12 до 12","Adjustment from −12 to 12"));edit->addWidget(_value);
		button(edit,L("Задать вес","Set adjustment"),[this]{
			if(!live()||_topics->currentIndex()<0)return;
			_catalog.adjustTopic(uint16_t(_topics->currentData().toUInt()),_value->value());overview(L("Поправка сохранена.","Adjustment saved."));
		});
		layout->addWidget(_edit);
		_reposts=new QWidget(_host);auto publicRow=new QHBoxLayout(_reposts);publicRow->setContentsMargins(0,0,0,0);
		_handle=new QLineEdit(_reposts);_handle->setPlaceholderText(L("@публичный_профиль или ссылка","@public_profile or profile link"));
		_handle->setAccessibleName(L("Публичный профиль TikTok","Public TikTok profile"));publicRow->addWidget(_handle,1);
		button(publicRow,L("Репосты TikTok…","TikTok reposts…"),[this]{prepareGuest();});layout->addWidget(_reposts);
		box->boxClosing()|rpl::on_next([this]{_closed=true;cancelGuest();},box->lifetime());
		overview();
	}
private:
	template<class Callable>
	void button(QHBoxLayout *layout,QString text,Callable cb){
		auto b=new QPushButton(text,_host);layout->addWidget(b);
		connect(b,&QPushButton::clicked,this,[this,cb]{ if(live())cb(); });
	}
	bool live() const {return !_closed&&_controller&&_session&&&_controller->session()==_session.get()&&!Core::App().passcodeLocked();}
	bool consent() const {
		if(!live())return false;
		const auto state=QJsonDocument::fromJson(_session->settings().clipsLibrary()).object();
		return state.value(u"v1Receipt"_q).toInt()>0&&Policy::Fresh(state.value(u"v1Checked"_q).toInteger(),QDateTime::currentSecsSinceEpoch());
	}
	void cancelGuest(){auto *job=_guest.data();_guest.clear();delete job;}
	void closeButton(){_box->addButton(tr::lng_close(),[this]{_box->closeBox();});}
	void actions(bool on){_actions->setVisible(on);_edit->setVisible(on);_reposts->setVisible(on);}
	void list(const InterestWeights &weights){
		const auto rules=CurrentTopicRules();_weights->clear();
		std::vector<std::pair<uint16_t,double>> sorted(weights.begin(),weights.end());
		std::stable_sort(sorted.begin(),sorted.end(),[](auto a,auto b){return std::abs(a.second)>std::abs(b.second);});
		for(const auto &[id,w]:sorted){
			const auto i=rules.names().find(id);
			if(i!=rules.names().end())_weights->addItem(QStringLiteral("%1   %2%3").arg(i->second,w>0?QStringLiteral("+"):QString()).arg(w,0,'f',1));
		}
	}
	void overview(QString note={}){
		if(!live())return;
		cancelGuest();_pending.clear();_box->clearButtons();closeButton();actions(true);
		list(_catalog.exportInterests());
		_status->setText((note.isEmpty()?QString():note+QStringLiteral("\n"))+
			L("Здесь только номера тем и их веса. Данные ваших чатов, авторов и просмотренных роликов в файл не попадают.",
				"Only topic numbers and weights go into the file. Chats, creators and watched videos are not included."));
	}
	void preview(InterestWeights weights,QString detail){
		_pending=std::move(weights);actions(false);list(_pending);
		_status->setText(detail+QStringLiteral("\n")+L("Заменит прошлый импорт. Ваши действия в Клипах продолжат учитываться.",
			"Replaces the previous import. Your activity in Clips still counts."));
		_box->clearButtons();
		_box->addButton(rpl::single(L("Применить","Apply")),[this]{
			if(!live()||_pending.empty())return;
			NoteJournal(*_session.get(),JournalEvent::InterestsImported,int(_pending.size()));
			_catalog.importInterests(std::move(_pending),false);
			overview(L("Импорт применён к этому аккаунту.","Imported interests applied to this account."));
		});
		_box->addButton(tr::lng_cancel(),[this]{overview();});
	}
	void reset(){
		_box->clearButtons();actions(false);
		_status->setText(L("Сбросить профиль рекомендаций, поправки и прежний импорт? Отрицательные отметки сохранятся.",
			"Reset recommendation learning, manual adjustments and imported topics? Negative marks will remain."));
		_box->addButton(rpl::single(L("Сбросить","Reset")),[this]{
			if(!live())return;
			_catalog.importInterests({},true);NoteJournal(*_session.get(),JournalEvent::InterestsReset);overview(L("Профиль сброшен.","Profile reset."));
		});
		_box->addButton(tr::lng_cancel(),[this]{overview();});
	}
	void file(bool save){
		if(_picker)return;
		auto weights=save?_catalog.exportInterests():InterestWeights();
		if(save&&weights.empty()){overview(L("Сначала посмотрите клипы или импортируйте интересы.","Watch some clips or import interests first."));return;}
		auto picker=new QFileDialog(_host,save?L("Экспорт интересов","Export interests"):L("Импорт интересов","Import interests"));
		_picker=picker;
		picker->setAttribute(Qt::WA_DeleteOnClose);picker->setWindowModality(Qt::WindowModal);
		picker->setNameFilter(QStringLiteral("PawlyGram (*.json)"));
		picker->setAcceptMode(save?QFileDialog::AcceptSave:QFileDialog::AcceptOpen);
		picker->setFileMode(save?QFileDialog::AnyFile:QFileDialog::ExistingFile);
		if(save){picker->setDefaultSuffix(QStringLiteral("json"));picker->selectFile(QStringLiteral("PawlyGram-interests.json"));}
		connect(picker,&QFileDialog::fileSelected,this,[this,save,weights=std::move(weights)](const QString &path){
			if(!live()||path.isEmpty())return;
			if(save){
				const auto bytes=EncodeInterests(weights);QSaveFile file(path);
				if(bytes.isEmpty()||!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit()){
					overview(L("Не удалось сохранить файл.","Could not save this file."));return;
				}
				NoteJournal(*_session.get(),JournalEvent::InterestsExported,int(weights.size()));
				overview(L("Файл интересов сохранён.","Interests file saved."));
			}else{
				const QFileInfo info(path);QFile file(path);
				if(!info.isFile()||info.size()>kInterestFileLimit||!file.open(QIODevice::ReadOnly)){
					overview(L("Выберите файл PawlyGram до 128 КБ.","Choose a PawlyGram file up to 128 KB."));return;
				}
				auto result=DecodeInterests(file.read(kInterestFileLimit+1),CurrentTopicRules());
				if(!result){overview(L("Некорректный файл интересов. Профиль не изменён.","Invalid interests file. Your profile was not changed."));return;}
				auto detail=L("Тем в файле: %1","Topics in the file: %1").arg(int(result->size()));
				preview(std::move(*result),detail);
			}
		});
		picker->open();
	}
	void prepareGuest(){
		const auto name=RepostHandle(_handle->text());
		if(name.isEmpty()){overview(L("Нужен ник или ссылка на публичный профиль TikTok.","Enter a handle or public TikTok profile link."));return;}
		if(!consent()){overview(L("Сначала подтвердите доступ к Клипам в боте. JSON работает без TikTok.",
			"Confirm Clips access in the bot first. Local JSON works without TikTok."));return;}
		actions(false);_box->clearButtons();
		_status->setText(L("Запросить у TikTok до 500 публичных репостов @%1? Вход не нужен. Темы вычисляются здесь; профиль изменится только после предпросмотра.",
			"Ask TikTok for up to 500 public reposts by @%1? No login. Topics are computed here; your profile will only change after preview.").arg(name));
		_box->addButton(rpl::single(L("Проанализировать","Analyze")),[this,name]{if(consent())guest(name);});
		_box->addButton(tr::lng_cancel(),[this]{overview();});
	}
	void guest(const QString &name){
		cancelGuest();_guest=new QObject(this);
		auto guard=new QTimer(_guest);guard->setInterval(500);
		connect(guard,&QTimer::timeout,this,[this]{if(!consent()){cancelGuest();if(live())overview();}});guard->start();
		_box->clearButtons();_box->addButton(tr::lng_cancel(),[this]{overview();});
		_weights->clear();_status->setText(L("Читаем публичные репосты…","Reading public reposts…"));
		AnalyzeReposts(name,_guest,[this](int n,int matched,int eta){
			if(live())_status->setText(L("Проверено %1 из 500, с темами: %2. Осталось около %3 с.",
				"Checked %1 of 500; %2 have topics. About %3 seconds left.").arg(n).arg(matched).arg(eta));
		},[this](RepostError e,RepostSummary summary){
			// Returning the callback must not re-enter a currently finishing reply.
			if(_guest){auto *job=_guest.data();_guest.clear();job->deleteLater();}
			if(!live())return;
			if(!consent()){overview();return;}
			if(e!=RepostError::None){
				NoteJournal(*_session.get(),JournalEvent::GuestUnavailable);
				overview(e==RepostError::Profile?L("Профиль закрыт или не найден.","Profile is private or unavailable."):
					e==RepostError::Empty?L("В публичных репостах не найдено тем.","No topics found in public reposts."):
					L("Не удалось получить все данные. Повторите позже или загрузите JSON.","Could not get all data. Retry later or import JSON."));return;
			}
			NoteJournal(*_session.get(),JournalEvent::GuestComplete,summary.count());
			preview(summary.interests(),L("Проверено репостов: %1; с темами: %2.","Reposts checked: %1; matched: %2.").arg(summary.count()).arg(summary.matched));
		});
	}
	not_null<Ui::GenericBox*> _box;
	base::weak_ptr<Window::SessionController> _controller;
	base::weak_ptr<Main::Session> _session;
	CatalogSession _catalog;
	Ui::RpWidget *_host=nullptr;
	QWidget *_actions=nullptr,*_edit=nullptr,*_reposts=nullptr;
	QLabel *_status=nullptr;
	QListWidget *_weights=nullptr;
	QLineEdit *_handle=nullptr;
	QDoubleSpinBox *_value=nullptr;
	QComboBox *_topics=nullptr;
	QPointer<QFileDialog> _picker;
	QPointer<QObject> _guest;
	InterestWeights _pending;
	bool _closed=false;
};
} // namespace
void ShowInterests(not_null<Window::SessionController*> c){
	c->show(Box([=](not_null<Ui::GenericBox*> box){new Interests(box,c);}));
}
} // namespace Pawlygram::Clips

