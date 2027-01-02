# Сверка настроек клипов iOS → Windows

Источник: [PawlyGramClipsSettings.swift, фиксированная ревизия fb3836dbd](https://github.com/larrymandes/PawlyGram-iOS/blob/fb3836dbd11585dd57b439fc8fe8085dc05154bf/submodules/SettingsUI/Sources/PawlyGramClipsSettings.swift#L12-L57). Все 40 флагов и пять числовых/списочных настроек сопоставлены по полю Swift, а не только по подписи в меню. Пути ниже относительно `Telegram/SourceFiles`.

[Экран настроек](../../Telegram/SourceFiles/settings/sections/settings_pawlygram_clips.cpp) меняет [типизированные параметры](../../Telegram/SourceFiles/pawlygram/clips_preferences.h); [сериализация](../../Telegram/SourceFiles/pawlygram/clips_preferences.cpp) ведётся для каждого аккаунта отдельно через [Main::SessionSettings](../../Telegram/SourceFiles/main/main_session_settings.cpp). Согласие не является флагом настроек и сброс настроек не может его выдать.

«В коде» означает, что есть **потребитель значения помимо хранения и формы**, а не что поведение уже проверено в реальном аккаунте на Windows. Адаптации (двойной щелчок, стационарные боковые панели и использование темы Telegram вместо iOS blur) описаны явно. Виброотклик iPhone оставлен за пределами desktop-интерфейса: в [закреплённой версии desktop library для Windows](https://github.com/desktop-app/lib_base/blob/4a87bfdfe9b830a2c2c19ac4a30f95fa9a947830/base/platform/win/base_haptic_win.cpp#L11-L12) функция Haptic() пуста.

| Поле iOS | По умолчанию | Поведение на Windows | Потребитель в исходниках |
|---|---|---|---|
| `popularFirst` | `true` | Сортировка ответов в подтверждённом обсуждении | В коде: [`pawlygram/clips_discussion_box.cpp`](../../Telegram/SourceFiles/pawlygram/clips_discussion_box.cpp) |
| `showRelationships` | `true` | Пометки отношений у авторов комментариев | В коде: [`pawlygram/clips_discussion_box.cpp`](../../Telegram/SourceFiles/pawlygram/clips_discussion_box.cpp) |
| `showVoiceComments` | `true` | Фильтр голосовых сообщений | В коде: [`pawlygram/clips_discussion_box.cpp`](../../Telegram/SourceFiles/pawlygram/clips_discussion_box.cpp) |
| `showStickerComments` | `true` | Фильтр стикеров | В коде: [`pawlygram/clips_discussion_box.cpp`](../../Telegram/SourceFiles/pawlygram/clips_discussion_box.cpp) |
| `ignoredCommenters` | `[:]` | Список скрытых авторов комментариев | В коде: [`pawlygram/clips_discussion_box.cpp`](../../Telegram/SourceFiles/pawlygram/clips_discussion_box.cpp) |
| `startupPreload` | `true` | Прогрев при старте только для авторизованного аккаунта с действующим разрешением | В коде: [`pawlygram/clips_cache_account.cpp`](../../Telegram/SourceFiles/pawlygram/clips_cache_account.cpp) |
| `privateClips` | `true` | Вкладка «Друзья»: личные чаты | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp), [`pawlygram/clips_session_policy.h`](../../Telegram/SourceFiles/pawlygram/clips_session_policy.h) |
| `groupClips` | `false` | Вкладка «Друзья»: группы | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp), [`pawlygram/clips_session_policy.h`](../../Telegram/SourceFiles/pawlygram/clips_session_policy.h) |
| `channelClips` | `false` | Вкладка «Друзья»: каналы | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp), [`pawlygram/clips_session_policy.h`](../../Telegram/SourceFiles/pawlygram/clips_session_policy.h) |
| `botClips` | `false` | Вкладка «Друзья»: боты | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp), [`pawlygram/clips_session_policy.h`](../../Telegram/SourceFiles/pawlygram/clips_session_policy.h) |
| `selectedOnly` | `false` | Показывать клипы только из указанных чатов | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp), [`pawlygram/clips_session_policy.h`](../../Telegram/SourceFiles/pawlygram/clips_session_policy.h) |
| `friendDays` | `7` | Период для «Друзей», дни: 0 (все), 1, 7, 30, 90 | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp) |
| `videoCacheMB` | `24` | Бюджет видео: выкл., 8, 24 или 48 МБ | В коде: [`pawlygram/clips_cache_account.cpp`](../../Telegram/SourceFiles/pawlygram/clips_cache_account.cpp), [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `selectedChats` | `[:]` | Всегда включать выбранные чаты | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp), [`pawlygram/clips_session_policy.h`](../../Telegram/SourceFiles/pawlygram/clips_session_policy.h) |
| `excludedChats` | `[:]` | Не показывать выбранные чаты/авторов | В коде: [`pawlygram/clips_session_policy.h`](../../Telegram/SourceFiles/pawlygram/clips_session_policy.h) |
| `chatSequence` | `true` | Перелистывание роликов из чата при входе по сообщению | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp) |
| `prepareReply` | `true` | Подготовить ответ при переходе из «Друзей» к исходному сообщению, не отправляя его | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp) |
| `showShareNotes` | `true` | Подпись из сообщения чата | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp), [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp) |
| `reactToShares` | `true` | Ставить реакцию у оригинального сообщения при лайке | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp) |
| `chatCovers` | `true` | Показывать обложки разрешённых публикаций в чате | В коде: [`pawlygram/clips_chat_covers.cpp`](../../Telegram/SourceFiles/pawlygram/clips_chat_covers.cpp) |
| `showFriends` | `true` | Видимость вкладки «Друзья» | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `includeSeen` | `false` | Включать просмотренное в «Друзьях» | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp) |
| `scrub` | `false` | Перемотка при паузе | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `preferHD` | `true` | Выбор источника HD или обычного разрешения | В коде: [`pawlygram/clips_cache_account.cpp`](../../Telegram/SourceFiles/pawlygram/clips_cache_account.cpp), [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `fitVideo` | `false` | Вписать видео вместо кадрирования | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `doubleTap` | `true` | Двойной щелчок для лайка | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `haptics` | `true` | iPhone: вибрация при лайке, ускорении и подтверждении. В Windows не подменяется звуком или пустой галочкой | Только iOS, на Windows не реализовано. |
| `startMuted` | `false` | Начать воспроизведение без звука | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `smallCache` | `false` | Сокращённый бюджет предварительно удерживаемых кадров | В коде: [`pawlygram/clips_cache_account.cpp`](../../Telegram/SourceFiles/pawlygram/clips_cache_account.cpp), [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `saveHistory` | `true` | Сохранение событий просмотра | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp), [`pawlygram/clips_watch_history.cpp`](../../Telegram/SourceFiles/pawlygram/clips_watch_history.cpp) |
| `recommendations` | `true` | Персонализированный подбор | В коде: [`pawlygram/clips_catalog.cpp`](../../Telegram/SourceFiles/pawlygram/clips_catalog.cpp), [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp) |
| `shuffle` | `false` | Перемешивание вместо персонализации | В коде: [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp) |
| `showLikes` | `true` | Кнопка «Нравится» и вкладка лайков | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `glassComments` | `true` | Тонировка панели обсуждения с мини-плеером | В коде: [`pawlygram/clips_discussion_box.cpp`](../../Telegram/SourceFiles/pawlygram/clips_discussion_box.cpp), [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `glassActions` | `true` | Тонировка панели действий темы Telegram | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `glassTabs` | `true` | Тонировка вкладок темы Telegram | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `liftVideo` | `false` | Панель не перекрывает нижнюю часть видео | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `showMusic` | `false` | Отображение сведений о звуке | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `clipsTab` | `true` | Пункт клипов в меню и на панели папок | В коде: [`pawlygram/clips_cache_account.cpp`](../../Telegram/SourceFiles/pawlygram/clips_cache_account.cpp), [`window/window_filters_menu.cpp`](../../Telegram/SourceFiles/window/window_filters_menu.cpp), [`window/window_main_menu.cpp`](../../Telegram/SourceFiles/window/window_main_menu.cpp) |
| `contactsTab` | `true` | Кнопка «Контакты» на панели папок | В коде: [`window/window_filters_menu.cpp`](../../Telegram/SourceFiles/window/window_filters_menu.cpp) |
| `callsTab` | `false` | Кнопка «Звонки» на панели папок | В коде: [`window/window_filters_menu.cpp`](../../Telegram/SourceFiles/window/window_filters_menu.cpp) |
| `showComments` | `true` | Доступность кнопки обсуждения в клипах | В коде: [`pawlygram/clips_discussion_box.cpp`](../../Telegram/SourceFiles/pawlygram/clips_discussion_box.cpp), [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp), [`pawlygram/clips_session.cpp`](../../Telegram/SourceFiles/pawlygram/clips_session.cpp) |
| `showCounts` | `true` | Видимость счётчиков | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `preload` | `true` | Предзагрузка соседних клипов при соблюдении ограничений | В коде: [`pawlygram/clips_cache.cpp`](../../Telegram/SourceFiles/pawlygram/clips_cache.cpp), [`pawlygram/clips_cache_account.cpp`](../../Telegram/SourceFiles/pawlygram/clips_cache_account.cpp), [`pawlygram/clips_grid.cpp`](../../Telegram/SourceFiles/pawlygram/clips_grid.cpp), [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |
| `holdToSpeed` | `true` | Удержание для временного ускорения ×2 | В коде: [`pawlygram/clips_section.cpp`](../../Telegram/SourceFiles/pawlygram/clips_section.cpp) |

### Что проверяется отдельно

- [Юнит-тест параметров](../../Telegram/Tests/pawlygram/clips_preferences_test.cpp): значения по умолчанию, переключение всех 40 флагов, отдельные карты/аккаунты, миграция старого формата и сроки локального допуска предварительного просмотра. Прохождение теста не заменяет проверку Media/Telegram API.
- Кнопки **Интересы**, **История просмотров**, **Статистика**, **Скрытые авторы**, **Скрытые темы**, **Сброс просмотренного**, **Журнал**, **Удалить мои комментарии**, **Отзыв согласия**, **Очистка медиакэша**, **Тур**, **Значок**, ссылки проекта и **Сброс настроек** — самостоятельные операции, а не дополнительные булевы настройки.
- Для финального прогона на Windows проверить смену аккаунта, пересоздание окна/перезапуск, отзыв согласия и истечение TTL во время показа, а также положительный/отрицательный вариант каждого применимого переключателя. Без интерактивного Telegram-аккаунта и доступного медиа эти сценарии нельзя объявлять пройденными.
