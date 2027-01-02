# PawlyGram: карта исходного поведения iOS для переноса в Windows

Эталон: [сравнение с базовым Telegram-iOS](https://github.com/larrymandes/PawlyGram-iOS/compare/4334a025cfdfcbf10ed5d98d5f07914797e7c19f...fb3836dbd11585dd57b439fc8fe8085dc05154bf). Начало изменений: e9b623bd92. В этом диапазоне 121 коммит и 173 конечных изменения файлов. Это перечень требований, **а не заявление, что порт уже работает**. Тесты контракта, успешная сборка и проверка на реальной учётной записи Windows — разные проверки. Использовать текущую реализацию, а не восстанавливать исторические прототипы прямого входа/QR TikTok. Нужен вход в Telegram, не в TikTok.

## Матрица приёмки

Имена без пути относятся к `submodules/TelegramUI/Sources/PawlyGramClips*.swift` исходника iOS.

| Область | Что должно быть одинаковым для пользователя Windows | Источник / ключевой отрицательный тест |
|---|---|---|
| Согласие и доступность | Обычный Telegram доступен независимо от Clips. Бот показывает правила, пользователь сам принимает. Проверка подлинного ответа в личном диалоге; кэш ≤24 ч только для этой учётной записи и версии. Тайм-аут, отзыв, ротация аккаунта, блокировка ленты/обязательное обновление из проверенного манифеста выключают доступ; после блокировки — никакого TikTok-превью или предзагрузки. | Session, Index, Status. Другая учётка, пересылка, неверный peer или текст и часы, ушедшие назад, не дают согласия. |
| Каталог | Настоящие каналы индексов и публикаций, закреплённые за двумя разными ID. Схемы манифеста 3/4; сегментированные снапшоты PGC2, обновления, исключение отозванных публикаций, окно по дням. Перед показом повторная сверка TikTok ID с живым постом канала. Не подменять пропавший пост соседним. | Rank, Index, Documents, Rules. Ошибка хэша/имени/размера, прерывание, устаревшая ревизия, очистка истории источника. |
| Для вас | Локальные долгие и краткие интересы, соседние темы, новое/исследование, разнообразие авторов и музыки; просмотр/пропуск, повтор, реакции, объяснение выдачи. Персонализация/перемешивание, ограничения по языку/дате. Только этот поток обучает модель. Повторный клик по активной вкладке обновляет. Сброс просмотренного не возвращает лайки и скрытые клипы. | Rank, Index, Feed, Controller. Просмотр частных ссылок не меняет For You. |
| Друзья и «Понравилось» | Личные чаты по умолчанию, 7 дней, только непросмотренное; включение групп, каналов, ботов, отдельных чатов и исключений. В обе стороны отправки. Локальные лайки плюс собственные сердечки на настоящих постах. Не смешивать аккаунты; новые лайки на расшаренные ссылки можно не публиковать. | Session, Feed. Две пересылки одной ссылки — два сообщения, но один клип в «Понравилось». Отдельный сброс Friends seen. |
| Из чата | Кликабельная карточка/ссылка откроет исходное сообщение и соседние клипы того же чата в обе стороны; длинная подпись разворачивается, имя вернёт к исходному сообщению с необязательным ответом. «Друзья» явно выходит из чата. Дискуссия каталога не равна частному ответу в чат. | Session, Feed; ChatMessageText/WebpageBubbleContentNode, ChatControllerNavigateToMessage, OpenUrl. Свежее сообщение ещё не найдено поиском; задержка, удалённая страница, листание назад не переключают чат. |
| Обложки в диалогах | Сначала память и Telegram, потом при разрешении прямой запрос публичной обложки. Видимые выше ожидающих, не терять очередь, кэш в открытом чате; не более двух ссылок в шести сообщениях перед экраном. Никаких прямых запросов для спойлеров, секретных чатов, до согласия или после выключения соответствующей настройки. | Display/PawlyGramClipCovers, ChatControllerInteraction/PawlyGramChatCovers, PawlyGramCoverQueue, Preview. Не передавать ID чата/текст TikTok. |
| Проигрыватель | Видео, фотогалереи и поддерживаемые движущиеся фото; музыка/запасные дорожки, свайп или перетягивание точек, одиночный pause, double tap, зажатие края 2×, масштаб/скрытие панели, разрешение действий через меню. HD/SD с альтернативами, fit/fill близких к 9:16 без недопустимой обрезки; повтор зависших загрузок, переходы, сохранение файла/текущего фото/всего альбома. | Player, Gallery, ClipResource, Feed. Проверить паузу/переключение звука, голосовые, не сбрасывать активное медиа при обновлении каталога. |
| Мини-плеер | Команда «Смотреть в чатах»: переместить, открыть ленту из него, закрыть; один активный звук. Настройки предзагрузки, экономии, clear cache и квоты фрагментов 0/8/24/48 МБ, по умолчанию 24. | Controller, Player, ClipResource; проверить фон, смену аккаунта, cache eviction и отсутствие скрытого плеера после выхода. |
| Обсуждения | Только проверенный связанный пост; публичность отдельна от ответов в исходный чат. Обновления в реальном времени, сортировка, ответы по веткам, упоминания, Unicode emoji/стикеры, голосовая запись с отменой и предпрослушиванием, регулировки скорости, slow mode. Друг / Знакомый и причины, отображаемые статус/подарок/премиум, видимые истории и профиль. В настройках можно скрыть метки/голосовые/стикеры/людей. | Comments, Composer, SupportSheet. Проверить права на отправку/удаление, отчёт, привязанные к аккаунту уведомления Group Help, подтверждение администратором изменений. |
| Удаление своих комментариев | Доступно из настроек и заблокированного экрана даже после отказа от правил. Поиск только собственных доступных комментариев в подтверждённых дискуссиях, отдельно показать количество и подтвердить. Перед удалением проверить автора/ветку вновь; отмена прекращает новые операции. Только подтверждённое Telegram удаление считать успешным. | TelegramEngine/Messages/SearchMessages и TelegramEngineMessages, SettingsUI/PawlyGramClipsSettings. Чужое сообщение, сообщение от имени канала, неподтверждённая ветка и отказ сервера не считаются удалёнными. |
| Настройка интересов | Статистика, поиск, история/причины рекомендаций; ручные веса −12…+12, экспорт/импорт JSON без чатов и истории; до 500 доступных публичных репостов с предварительным просмотром и явным применением; скрытие или возврат нескольких тем/авторов. | Import, Statistics, Hidden, Documents, Rules. Недоступный аккаунт/неполные репосты, файл другой версии; настройки отдельно на аккаунт. |
| Темы/музыка | Фильтры динамического каталога, связанные темы и звуки; сетки с обложками, правильный курсор и догрузка в конце, открытие выбранного ролика. Поиск и объединение синонимов без потери пользовательских интересов. | Index, Rank, Rules, Controller. Пустая/короткая страница не должна скрывать оставшиеся записи. |
| Модерация и поддержка | Безопасное открытие отчёта боту о конкретном ролике; подтверждение пользователем. Импорт интересов из собственных публичных репостов отличается от предложения партии боту. Отдельная сессия просмотра реально присланных заявок с редактированием тем, одобрением, пропуском и отклонением, только для авторизованных модераторов и проверенных служебных сообщений. | Review, ReviewControls, Rules, PRIVACY. Отчёт не пересылает материал и не должен автоматически отправлять жалобу. |
| Профили и оформление | Собаки сторонников берутся из публичных ID каталога, а не из полей произвольного сообщения. Метки в чатах/заголовках/профилях/клипах и поддержке; объяснение по нажатию, доступные истории/награды; тур (пять собак) и выбор иконки. Светлое/тёмное оформление; локализация русская и английская. | Display/SettingsUI PawlyGramSupportBadge, SupportSheet, RMIntro, ThemeSettings, AuthorizationUI. Не имитировать системный значок статуса или подтверждение. |
| Настройки и сброс | Полный перечень сериализуемых параметров в SettingsUI/PawlyGramClipsSettings.swift (в том числе отдельные настройки вкладок Клипы/Контакты/Звонки, видимость блока музыки, стеклянные панели, подъём видео, доступ к proxy). Размещение и ввод нативные для рабочего стола; различные сбросы не взаимозаменяемы. | Сброс параметров чистит выбранные/исключённые чаты и игнорируемых комментаторов, оставляет лайки, историю, интересы, скрытых авторов и темы. Менять настройки одного аккаунта без изменения другого. |
| Сборка | Сохранить GPL и атрибуцию, отдельную идентичность клиента; учётные данные не публикуются и не берутся из другого клиента. Windows-сборка из зафиксированного коммита, проверка SHA-256 и запуск именно клиента, а не тестового демо. | iOS build.yml/IPA/Bazel — источники намерения; signing, Apple-only расширения, SDK, WASM/VoIP build repairs не портируются как возможности Windows. |

## Полная проверяемая история диапазона

| № | SHA | Заголовок коммита |
|---:|---|---|
| 1 | [`e9b623bd92`](https://github.com/larrymandes/PawlyGram-iOS/commit/e9b623bd925d7cca61dc0c53e2f2b143f1c8dcb2) | Add foreground Clips tab with public TikTok embeds and unsigned iPhone build |
| 2 | [`883305cdb9`](https://github.com/larrymandes/PawlyGram-iOS/commit/883305cdb9c295436442ee3f7b3063c168ce4807) | Use public post playback after embed server errors and keep chat overlay in sync |
| 3 | [`819afb5270`](https://github.com/larrymandes/PawlyGram-iOS/commit/819afb527031eb4074032274e0cb6f8d8d68e8c6) | Accept unsigned build flags and forward them to Telegram Bazel targets |
| 4 | [`3466b9ab3a`](https://github.com/larrymandes/PawlyGram-iOS/commit/3466b9ab3a94efc7985860ad721ff8639562c2a7) | Retry iPhone build on macos-latest |
| 5 | [`f36262480f`](https://github.com/larrymandes/PawlyGram-iOS/commit/f36262480f9078c259770fe1fc9ecf7b7d6aa90e) | Try separate macOS 15 Intel pool with verified x86_64 Bazel for arm64 IPA |
| 6 | [`5c3f37efa5`](https://github.com/larrymandes/PawlyGram-iOS/commit/5c3f37efa50f4d74545e33c9830893cfda58118c) | Skip archive signing for unsigned device builds on Intel |
| 7 | [`ff71f5fab5`](https://github.com/larrymandes/PawlyGram-iOS/commit/ff71f5fab58baaff533058595296b7350378b02c) | Skip archive signing for unsigned device builds [skip ci] |
| 8 | [`7fba434491`](https://github.com/larrymandes/PawlyGram-iOS/commit/7fba4344915751ef84623d1b0ee8d9fbb1aacdd3) | Run SwiftTL on macOS 26 Intel and validate schema generation before building Telegram |
| 9 | [`a631f76267`](https://github.com/larrymandes/PawlyGram-iOS/commit/a631f76267e68e3d8ba42ebdaecf11bbb9794bab) | Use verified Intel Lean 4.34.1 on x64 runners and run lean_version early |
| 10 | [`82c70a38ec`](https://github.com/larrymandes/PawlyGram-iOS/commit/82c70a38ecb4220277813ce5780c328cc05229fd) | Use Intel WASI SDK and build the VoIP WASM core before Telegram |
| 11 | [`250ef652d0`](https://github.com/larrymandes/PawlyGram-iOS/commit/250ef652d094a0791ada5607234f949c95409bdc) | Exclude iOS 27 SIM debug diagnostics on older iPhone SDKs |
| 12 | [`f4b0b1a5a0`](https://github.com/larrymandes/PawlyGram-iOS/commit/f4b0b1a5a0f4bb01ad413d205e6f2f2a27ac6c00) | Work around Swift 6.3.3 CopyPropagation crash in ShareScreen.init |
| 13 | [`f2b0543020`](https://github.com/larrymandes/PawlyGram-iOS/commit/f2b05430206e543f3f630c337f1a49128d83b9d5) | Skip ScreenCaptureKit weak linking when absent from the iPhoneOS SDK |
| 14 | [`5a583c6af3`](https://github.com/larrymandes/PawlyGram-iOS/commit/5a583c6af370e43ddc5383bfc101f371906990a7) | Disable optional CloudKit bootstrap for sideloaded iPhone builds |
| 15 | [`3c984ec24b`](https://github.com/larrymandes/PawlyGram-iOS/commit/3c984ec24be7450a6ec8a8cdbc6aaa716e2e3e63) | Disable Siri integration and gate authorization in sideload builds |
| 16 | [`c60f957d58`](https://github.com/larrymandes/PawlyGram-iOS/commit/c60f957d5873404df05cf363ba9370fd29bc7bca) | Brand iOS build as DoggyGram with dog icon and separate bundle ID; queue behind active build |
| 17 | [`77f92dc4c2`](https://github.com/larrymandes/PawlyGram-iOS/commit/77f92dc4c23e06ad03543c07d84f347d795521e4) | Restore original Telegram URL schemes and tg link generation |
| 18 | [`28bfdd8513`](https://github.com/larrymandes/PawlyGram-iOS/commit/28bfdd85138c612466288594baafcc18f4e5117c) | Use account-based TikTok feed links, native AVPlayer streaming and Telegram chat sharing |
| 19 | [`06f08ea582`](https://github.com/larrymandes/PawlyGram-iOS/commit/06f08ea582279ff0da2ca2fbc3361ae26893aede) | Include bounded MP4 range loader in iOS compilation |
| 20 | [`eb6a0e3cad`](https://github.com/larrymandes/PawlyGram-iOS/commit/eb6a0e3cad2994e570aa5c4a5edd4e9049e331ef) | Keep TikTok QR handoff in-session and separate empty feed retries from login |
| 21 | [`c727f855ae`](https://github.com/larrymandes/PawlyGram-iOS/commit/c727f855ae0c18adaaf5db0239cf24e8a4705c20) | Read dynamic For You post paths and avoid reparenting a dismissed controller root |
| 22 | [`0e374305ca`](https://github.com/larrymandes/PawlyGram-iOS/commit/0e374305caaea62d41e9951d4e0fe2ef2de3bd41) | Loop clips, prebuffer swipes, integrate Telegram audio and links, and add TikTok interactions |
| 23 | [`b32fb9f552`](https://github.com/larrymandes/PawlyGram-iOS/commit/b32fb9f55289211a46a3c6bdc1e5c8bcbb74bdaf) | Limit For You to authenticated TikTok recommendation responses |
| 24 | [`fcf75ee0b7`](https://github.com/larrymandes/PawlyGram-iOS/commit/fcf75ee0b74ce7c53ea46f4ad995352c4d02546a) | Show the player spinner while Clips loads its first video |
| 25 | [`05188532f2`](https://github.com/larrymandes/PawlyGram-iOS/commit/05188532f2915e815f14bd8bcfad2188f31087c2) | Publish attested DoggyGram IPAs from Actions and document Clips |
| 26 | [`0874ec560f`](https://github.com/larrymandes/PawlyGram-iOS/commit/0874ec560f657eaac2a84323e9b6cb430d078188) | Document DoggyGram releases and point to the active clips-intel branch |
| 27 | [`04a77b28a6`](https://github.com/larrymandes/PawlyGram-iOS/commit/04a77b28a65104bc034fda45b41b71d12133a0ed) | Rename the iOS app to PawlyGram and publish main builds as PawlyGram.ipa |
| 28 | [`937e1d2caf`](https://github.com/larrymandes/PawlyGram-iOS/commit/937e1d2cafd03cd0280253f2d4b93bfa52f2ad61) | Use the higher-resolution 512px dog artwork for PawlyGram |
| 29 | [`5246a08437`](https://github.com/larrymandes/PawlyGram-iOS/commit/5246a08437ab9a4071ba83c5b2cbcf3baef2890c) | Refresh the PawlyGram README icon [skip ci] |
| 30 | [`b6016d2101`](https://github.com/larrymandes/PawlyGram-iOS/commit/b6016d2101a12c5d77af619e1a54c9faf9176b9e) | Fix Clips video handoff, floating player touch routing and TikTok actions |
| 31 | [`ddd3b9fff8`](https://github.com/larrymandes/PawlyGram-iOS/commit/ddd3b9fff8e29926c7b8a0ecd56a40b8e6a063d5) | Drive Clips from PawlyGram Videos with Telegram reactions, discussions and photo galleries |
| 32 | [`93efbbde97`](https://github.com/larrymandes/PawlyGram-iOS/commit/93efbbde97a86faf689c5fac000a92719d2b186b) | Read and send silent Telegram comments in a sheet over Clips |
| 33 | [`f77980575a`](https://github.com/larrymandes/PawlyGram-iOS/commit/f77980575a104f6d8df708791e1022b64f79685c) | Route Clips comments, message IDs and preview resources through TelegramEngine |
| 34 | [`243f70ffa7`](https://github.com/larrymandes/PawlyGram-iOS/commit/243f70ffa7e2e28785fb9bc999c0919ff887d323) | Document channel Clips, guest playback and IPA download options [skip ci] |
| 35 | [`a488114cce`](https://github.com/larrymandes/PawlyGram-iOS/commit/a488114cced563e74f4d116ca643d955e66d01a9) | Polish Clips navigation, carousel gestures and media cards, link Telegram replies and hearts |
| 36 | [`1fd1868a4b`](https://github.com/larrymandes/PawlyGram-iOS/commit/1fd1868a4b6b21741ff7b4214289715ed39d7f83) | Publish and attest successful Intel dispatches with the actual source ref [skip ci] |
| 37 | [`232cb97b95`](https://github.com/larrymandes/PawlyGram-iOS/commit/232cb97b950998aacaa8f73bec42874f2c278ca1) | Display TikTok sound credits and duration on photo posts [skip ci] |
| 38 | [`8e706679de`](https://github.com/larrymandes/PawlyGram-iOS/commit/8e706679de866c7e16ac6ed6855a94c4162c1718) | Remove photo sound credits and keep Intel release publishing [skip ci] |
| 39 | [`399f18ad3d`](https://github.com/larrymandes/PawlyGram-iOS/commit/399f18ad3df3a1841619c08812da74a0bb69f971) | Add per-account Clips settings, shuffled feed and PawlyGram help links [skip ci] |
| 40 | [`41523f968c`](https://github.com/larrymandes/PawlyGram-iOS/commit/41523f968c529598d4039747131f60c7f4df2a0b) | Play TikTok sound on photo posts and carousels |
| 41 | [`585751714d`](https://github.com/larrymandes/PawlyGram-iOS/commit/585751714d1ce2c68aaa9c68dcfb591ce18f2c1f) | Update Clips discussion threads, emoji input, chat cards and player gestures [skip ci] |
| 42 | [`7f39c460aa`](https://github.com/larrymandes/PawlyGram-iOS/commit/7f39c460aacdb3eefaea108f8c015a2b271c1cd2) | Document PawlyGram installation, privacy, development and upstream GPL licensing [skip ci] |
| 43 | [`50c6048230`](https://github.com/larrymandes/PawlyGram-iOS/commit/50c60482308756899dbffe98a3e7896a5433a4a0) | Fix unbound let in pending Clips comment row [skip ci] |
| 44 | [`f2480f9edf`](https://github.com/larrymandes/PawlyGram-iOS/commit/f2480f9edf6707cb2a515bdccb9650e9ab2e1c8b) | Polish Clips playback and comments, add Friends, local history and quality controls [skip ci] |
| 45 | [`d62676759b`](https://github.com/larrymandes/PawlyGram-iOS/commit/d62676759b9250a9c6cd8a16726d9d941062456a) | Rework Clips discussions, voice notes, friend replies and playback controls [skip ci] |
| 46 | [`a8ea89f7d9`](https://github.com/larrymandes/PawlyGram-iOS/commit/a8ea89f7d9c29c971695edd726ce9b5881d96afa) | Fix duplicate Swift variable in the Live Photo CI fixture [skip ci] |
| 47 | [`f908011915`](https://github.com/larrymandes/PawlyGram-iOS/commit/f908011915623aadeb0b1d8e9e79ff4df0565eb6) | Open shared clips at the original message and refine Telegram comments and voice recording [skip ci] |
| 48 | [`afea6304eb`](https://github.com/larrymandes/PawlyGram-iOS/commit/afea6304eb30194f9182f6b88e15c2002210d5e1) | Improve Clips comments, voice recording and cards, add Friends filters and a bounded video cache [skip ci] |
| 49 | [`64a3710804`](https://github.com/larrymandes/PawlyGram-iOS/commit/64a3710804e0987d9b2d58c86b211246a61cddcb) | Reuse a bounded Bazel cache per Xcode build and dependency set [skip ci] |
| 50 | [`4891b2b46e`](https://github.com/larrymandes/PawlyGram-iOS/commit/4891b2b46e8308dcd7aec8c32a30c57b2f7f5b1a) | Reserve build deadline for rolling bounded Bazel cache snapshots [skip ci] |
| 51 | [`a5c217d210`](https://github.com/larrymandes/PawlyGram-iOS/commit/a5c217d2104758f73d99298c3ef0a68e899763e2) | Reserve build deadline for rolling bounded Bazel cache snapshots [skip ci] |
| 52 | [`52074bc93c`](https://github.com/larrymandes/PawlyGram-iOS/commit/52074bc93ca06756b57350c05e727970efe76546) | Trigger PawlyGram Intel build on main |
| 53 | [`bfeeabc8e6`](https://github.com/larrymandes/PawlyGram-iOS/commit/bfeeabc8e659057018db763cff35e9ea9ca32312) | Update release repository name and opt-in Intel branch builds [skip ci] |
| 54 | [`b11bdfb7d4`](https://github.com/larrymandes/PawlyGram-iOS/commit/b11bdfb7d4475c9bd6deafe3941119d686696ca6) | Update release repository name and start Intel build [build clips] |
| 55 | [`eabd0b148e`](https://github.com/larrymandes/PawlyGram-iOS/commit/eabd0b148e6d45fb057a8f152fef4e06d89dd126) | Provision and smoke-test the selected Xcode Metal toolchain [skip ci] |
| 56 | [`76ee7d4404`](https://github.com/larrymandes/PawlyGram-iOS/commit/76ee7d440413e68ecb9ec315864eb0c699006009) | Provision and smoke-test the selected Xcode Metal toolchain [build clips] |
| 57 | [`eea129236c`](https://github.com/larrymandes/PawlyGram-iOS/commit/eea129236c10508320b0393e7d2810a03a4d8d5a) | Trigger main Intel build with restored Bazel cache |
| 58 | [`525ab0ffd3`](https://github.com/larrymandes/PawlyGram-iOS/commit/525ab0ffd3d0aa21527ba3804c4fdf6e0df8a2d4) | Fix Clips voice gestures and reply rendering, respect slow mode, add pinch zoom and organize settings |
| 59 | [`279baefe9d`](https://github.com/larrymandes/PawlyGram-iOS/commit/279baefe9df2af9df0908c98b093d6ce5957ab0d) | Sync Clips fixes, slow mode, zoom and settings from main [skip ci] |
| 60 | [`3f4498a247`](https://github.com/larrymandes/PawlyGram-iOS/commit/3f4498a247d79ccad40b4513a9b6f5103bba75c6) | Personalize Clips on device with verified Telegram catalogs and portable TikTok interests |
| 61 | [`73b07e0f89`](https://github.com/larrymandes/PawlyGram-iOS/commit/73b07e0f894b8f07e9b9d6c52f62f4d4a44cc6bb) | Sync on-device Clips recommendations with main [skip ci] |
| 62 | [`7407195e69`](https://github.com/larrymandes/PawlyGram-iOS/commit/7407195e691f4eca89a0ee336fb454f4e00487be) | Verify indexed Clips against fresh Telegram posts after channel history resets |
| 63 | [`16d4b1aa60`](https://github.com/larrymandes/PawlyGram-iOS/commit/16d4b1aa605a7d36ea3f80bdd38b62dbe54bc10f) | Sync on-device Clips recommendations with main [skip ci] |
| 64 | [`9c01b77a4b`](https://github.com/larrymandes/PawlyGram-iOS/commit/9c01b77a4b3288b87aa00d68a02402c9b5689d97) | Add editable Clips interests, segmented Telegram catalogs, full-frame playback and HD failover |
| 65 | [`b85445a87f`](https://github.com/larrymandes/PawlyGram-iOS/commit/b85445a87fad8b120551b2b1a5d33ce8347d202c) | Sync on-device Clips recommendations with main [skip ci] |
| 66 | [`fd8f367a33`](https://github.com/larrymandes/PawlyGram-iOS/commit/fd8f367a33864ef15104ac589b38292aaa1b841d) | Fix public Clips delivery and add dynamic topics, chat browsing and review |
| 67 | [`2148c68671`](https://github.com/larrymandes/PawlyGram-iOS/commit/2148c686716d444ed0a351adba64b47d38dee2d8) | Sync Clips with main [skip ci] |
| 68 | [`c49ee6a02d`](https://github.com/larrymandes/PawlyGram-iOS/commit/c49ee6a02d4a6eec616199e1edd987b5247c1d0d) | Import CoreGraphics for standalone layout checks and bind reviews to the exact clip |
| 69 | [`1b37ac6fd9`](https://github.com/larrymandes/PawlyGram-iOS/commit/1b37ac6fd900971229e528f1c1b46740220547e5) | Sync Clips with main [skip ci] |
| 70 | [`39e20d8931`](https://github.com/larrymandes/PawlyGram-iOS/commit/39e20d89312319b768e4d0ebed68ae9808fb1624) | Fix Clips interest tabs and run contract checks before restoring the IPA cache |
| 71 | [`588d19ae9d`](https://github.com/larrymandes/PawlyGram-iOS/commit/588d19ae9d4ce49c50c9c57340fcb49bea76e59e) | Sync Clips with main [skip ci] |
| 72 | [`a75ecaeb78`](https://github.com/larrymandes/PawlyGram-iOS/commit/a75ecaeb78812dee9f6862a7859fb954c8b8dec9) | Fix Clips privacy peer titles and make settings list signal type explicit |
| 73 | [`ba18036a25`](https://github.com/larrymandes/PawlyGram-iOS/commit/ba18036a25f092bb22a3d44e7b48d3dce2ede266) | Fix the review skip action, type-check its controls early and restore the latest IPA cache |
| 74 | [`b76405b1dd`](https://github.com/larrymandes/PawlyGram-iOS/commit/b76405b1ddfe2e24008eecf84aa1d059c28ee35a) | Sync Clips with main [skip ci] |
| 75 | [`50d5b62bc5`](https://github.com/larrymandes/PawlyGram-iOS/commit/50d5b62bc5b1d291ae20cfbc9d070aa1cff4de02) | Refresh PawlyGram guides, downloads and artwork in Russian and English [skip ci] |
| 76 | [`b283f9c138`](https://github.com/larrymandes/PawlyGram-iOS/commit/b283f9c138e7bbd4dfd1f9c070da3cac03c4daef) | Sync PawlyGram documentation [skip ci] |
| 77 | [`0c6f6767f7`](https://github.com/larrymandes/PawlyGram-iOS/commit/0c6f6767f7f90fd099cc041e57cb9aadc28d28ce) | Keep Clips playing through catalog refreshes and recover stalled video |
| 78 | [`59894841fe`](https://github.com/larrymandes/PawlyGram-iOS/commit/59894841fee949d34ef556e2f5b8c2406a18a78d) | Sync Clips playback, catalog reliability and replay settings [skip ci] |
| 79 | [`b91d432c87`](https://github.com/larrymandes/PawlyGram-iOS/commit/b91d432c876abc2fa33d603430339bad54c50ee5) | Adapt Clips framing, improve playback fallback and keep chat shares and discussions in sync |
| 80 | [`6fd55fcd6b`](https://github.com/larrymandes/PawlyGram-iOS/commit/6fd55fcd6b929e7c57072162b376e82144222042) | Sync Clips player, friends, discussions and settings with main [skip ci] |
| 81 | [`77d65daa93`](https://github.com/larrymandes/PawlyGram-iOS/commit/77d65daa938249874860a49496c9da0500ba7708) | Restore the default Clips stream when HD is off and dimensions are missing |
| 82 | [`3e406de870`](https://github.com/larrymandes/PawlyGram-iOS/commit/3e406de870b81d8538e9dffa845f71cc10462bfc) | Sync Clips quality fallback with main [skip ci] |
| 83 | [`d8c4b4dadf`](https://github.com/larrymandes/PawlyGram-iOS/commit/d8c4b4dadf24ded6f4609e6da80269fea910014f) | Keep Clips albums and likes stable, refine recommendations and add supporter badges and confirmed moderation |
| 84 | [`93f97f113b`](https://github.com/larrymandes/PawlyGram-iOS/commit/93f97f113b902f3c5b5bde910a2bbc0b63e5f066) | Sync Clips playback, likes, moderation and supporters with main [skip ci] |
| 85 | [`364c41295f`](https://github.com/larrymandes/PawlyGram-iOS/commit/364c41295f19688e41118c0764e908379c9b7214) | Keep explicit watched-item ranking checks compatible with the macOS fixtures |
| 86 | [`2165d500a3`](https://github.com/larrymandes/PawlyGram-iOS/commit/2165d500a36afb49f0af5cbc0ef463ac88f6cc8c) | Sync ranking test compatibility with main [skip ci] |
| 87 | [`25a4c77996`](https://github.com/larrymandes/PawlyGram-iOS/commit/25a4c779969a916c07945846f46608c331d0fb57) | Keep Proxy visible, simplify Clips exceptions and render supporter badges on demand |
| 88 | [`5f7d6ee0f5`](https://github.com/larrymandes/PawlyGram-iOS/commit/5f7d6ee0f5bc4743ccee708bcbb861a12a2f6d78) | Sync Clips settings and lightweight chat badges from main [skip ci] |
| 89 | [`c16683cfab`](https://github.com/larrymandes/PawlyGram-iOS/commit/c16683cfab989f9218fa3bda174fbf628c943144) | Isolate Clips account fixtures from chat pagination checks |
| 90 | [`49df4aa353`](https://github.com/larrymandes/PawlyGram-iOS/commit/49df4aa353ce077641fed9f8a9009f295f38843c) | Sync isolated Clips CI fixtures from main [skip ci] |
| 91 | [`836dec3f3a`](https://github.com/larrymandes/PawlyGram-iOS/commit/836dec3f3a6ee34422480e58bd24eeb0094652ea) | Disambiguate sender header and message widths in Clips layout |
| 92 | [`683f1a3f5a`](https://github.com/larrymandes/PawlyGram-iOS/commit/683f1a3f5a66a9b9f49b9916171dc1527f95947a) | Sync Clips sender layout fix from main [skip ci] |
| 93 | [`8470ffce12`](https://github.com/larrymandes/PawlyGram-iOS/commit/8470ffce125b5bea920014ac4dcd546882f1ef3c) | Improve Clips recommendations, chat likes, discussion controls and supporter details |
| 94 | [`27f335788b`](https://github.com/larrymandes/PawlyGram-iOS/commit/27f335788ba4fc3a5b816f1d32ad9d79828511f8) | Sync Clips recommendations and discussion controls from main [skip ci] |
| 95 | [`a5acb056ca`](https://github.com/larrymandes/PawlyGram-iOS/commit/a5acb056caf76091bcfcf15a121ea88e26641e67) | Confirm Clips reactions with Telegram and refine supporter sheets |
| 96 | [`8c4bd3c0de`](https://github.com/larrymandes/PawlyGram-iOS/commit/8c4bd3c0de09543de49cc6318d90077955899c28) | Sync Clips reactions and supporter sheets from main [skip ci] |
| 97 | [`e254b3e409`](https://github.com/larrymandes/PawlyGram-iOS/commit/e254b3e409f38f408baab1ab404d52b198ea39bd) | Keep the supporter dog visible, stabilize the sheet and add Clips privacy and feedback controls |
| 98 | [`8157cf7072`](https://github.com/larrymandes/PawlyGram-iOS/commit/8157cf70723f3914cc12094c8717b1945fb15b97) | Sync supporter sheet and Clips privacy settings from main [skip ci] |
| 99 | [`f32896f2aa`](https://github.com/larrymandes/PawlyGram-iOS/commit/f32896f2aa8b6f216088118d79c67f2a90f53000) | Refresh PawlyGram branding, make Clips and comments follow light mode, and smooth supporter animation |
| 100 | [`9a61d63a19`](https://github.com/larrymandes/PawlyGram-iOS/commit/9a61d63a19011f0ee99d846e0c715cd5686b443c) | Sync the PawlyGram beta artwork, support sheet, Clips and feedback from main [skip ci] |
| 101 | [`edf5ad4353`](https://github.com/larrymandes/PawlyGram-iOS/commit/edf5ad4353905928762f26c628608371e90d77a7) | Unify hashtag tests for attached tags and preserve the Unicode metadata cases |
| 102 | [`87033833b3`](https://github.com/larrymandes/PawlyGram-iOS/commit/87033833b38aacd65a5f76a58a6bb9a50c600e2a) | Sync the attached hashtag regression suite with main [skip ci] |
| 103 | [`c3433b771e`](https://github.com/larrymandes/PawlyGram-iOS/commit/c3433b771e288a98e2433cf2694410656bc1411e) | Document PawlyGram data handling, public comments, feedback retention and privacy requests [skip ci] |
| 104 | [`74fec97d7e`](https://github.com/larrymandes/PawlyGram-iOS/commit/74fec97d7e627d7b5a658067b8c19abcb205dd7a) | Sync privacy documentation in both languages [skip ci] |
| 105 | [`2c3815795f`](https://github.com/larrymandes/PawlyGram-iOS/commit/2c3815795fe7ee12d63d10f3fbca35a659f0463f) | Keep clip thumbnails in the open chat and prioritize visible messages without dropping queued previews |
| 106 | [`c65ae200bc`](https://github.com/larrymandes/PawlyGram-iOS/commit/c65ae200bc4de9e28be6e971143da9b5f27d67c6) | Sync chat preview loading, retention and tests from main [skip ci] |
| 107 | [`df895d07d3`](https://github.com/larrymandes/PawlyGram-iOS/commit/df895d07d3c963144f17dd47a8c545795341b804) | Load missing chat covers before playback and restore dark Clips controls and tab bar |
| 108 | [`c203b78bfe`](https://github.com/larrymandes/PawlyGram-iOS/commit/c203b78bfef1aec1f406a8ce93cf3b0c64d6bd1b) | Sync preview fallback and dark Clips UI from main [skip ci] |
| 109 | [`57b7715503`](https://github.com/larrymandes/PawlyGram-iOS/commit/57b7715503ef78438c91d6c51eeac2abcc08496d) | Embed the PawlyGram Clips demo in both READMEs [skip ci] |
| 110 | [`abadeab31d`](https://github.com/larrymandes/PawlyGram-iOS/commit/abadeab31d5a0c5764b11a068498f7be681db6a5) | Preserve the complete clips-intel history on main [skip ci] |
| 111 | [`9302f4962d`](https://github.com/larrymandes/PawlyGram-iOS/commit/9302f4962d9ee784b96a42489086645bd8b858c9) | Retain the original clips signing fix and the historical DoggyGram README in main |
| 112 | [`1063664057`](https://github.com/larrymandes/PawlyGram-iOS/commit/1063664057c321b5d9bfe71262e7706c2f6e684a) | Improve Clips readability, supporter stories and chat cover loading |
| 113 | [`14df2a5d5b`](https://github.com/larrymandes/PawlyGram-iOS/commit/14df2a5d5b470b0539b9514ac3d5ffc4a2223618) | Add consent for Clips, live discussions, topic and sound browsing and configurable tabs |
| 114 | [`3c80eaed43`](https://github.com/larrymandes/PawlyGram-iOS/commit/3c80eaed43e2ef28096277305ba6c0840828e860) | Isolate Telegram API credentials from builds and diagnostic logs [skip ci] |
| 115 | [`47499c59ba`](https://github.com/larrymandes/PawlyGram-iOS/commit/47499c59baf688898d340efdb34096d202fd8aa4) | Brand the welcome tour and app icon chooser with the five PawlyGram dogs |
| 116 | [`f98fa3f362`](https://github.com/larrymandes/PawlyGram-iOS/commit/f98fa3f362f210b5e61c8770c9edd987c04fc4e1) | Verify and publish the archived IPA for build 3807 without relying on masked job outputs [skip ci] |
| 117 | [`e517e223b7`](https://github.com/larrymandes/PawlyGram-iOS/commit/e517e223b7df3a827baf6f4d3acd2c20f86ccbd6) | Remove one-time recovery and fail closed on missing template metadata [skip ci] |
| 118 | [`8ef684d8d2`](https://github.com/larrymandes/PawlyGram-iOS/commit/8ef684d8d20bbee7a730e75e6b229b4f6ee7b56f) | Restore glass comments, fit clips above the sheet and paginate topic and sound grids reliably |
| 119 | [`1ab6b6f73a`](https://github.com/larrymandes/PawlyGram-iOS/commit/1ab6b6f73a14ca469d6f8a944d613fbd94914776) | Review submitted repost batches, consolidate Clips topics and report recommendations |
| 120 | [`c660a7710a`](https://github.com/larrymandes/PawlyGram-iOS/commit/c660a7710af6a50c7f479ed273387b90bc1cd9fe) | Recognize film and game subjects alongside edit tags and verify the merged catalog |
| 121 | [`fb3836dbd1`](https://github.com/larrymandes/PawlyGram-iOS/commit/fb3836dbd11585dd57b439fc8fe8085dc05154bf) | Find and remove the current account's own clip comments separately from Clips consent |

## Все конечные различия по файлам

| Изменение | +/− строк | Путь относительно основы iOS |
|---|---:|---|
| added | +0/−0 | `.github/pawlygram-en.jpg` |
| added | +0/−0 | `.github/pawlygram.jpg` |
| modified | +700/−75 | `.github/workflows/build.yml` |
| modified | +1/−1 | `.gitmodules` |
| added | +338/−0 | `LICENSE` |
| modified | +6/−6 | `MODULE.bazel` |
| added | +83/−0 | `PRIVACY.en.md` |
| added | +83/−0 | `PRIVACY.md` |
| added | +180/−0 | `README.en.md` |
| modified | +168/−83 | `README.md` |
| added | +116/−0 | `README.upstream.md` |
| modified | +23/−24 | `Telegram/BUILD` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmber@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmber@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberIpad.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberIpad@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberLargeIpad@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberNotification.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberNotification@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberNotification@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberSmall.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberSmall@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberSmall@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberSpotlight.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberSpotlight@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyAmber.alticon/PawlyAmberSpotlight@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoral@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoral@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralIpad.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralIpad@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralLargeIpad@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralNotification.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralNotification@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralNotification@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralSmall.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralSmall@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralSmall@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralSpotlight.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralSpotlight@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyCoral.alticon/PawlyCoralSpotlight@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilac@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilac@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacIpad.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacIpad@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacLargeIpad@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacNotification.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacNotification@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacNotification@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacSmall.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacSmall@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacSmall@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacSpotlight.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacSpotlight@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyLilac.alticon/PawlyLilacSpotlight@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMint@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMint@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintIpad.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintIpad@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintLargeIpad@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintNotification.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintNotification@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintNotification@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintSmall.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintSmall@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintSmall@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintSpotlight.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintSpotlight@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/PawlyMint.alticon/PawlyMintSpotlight@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/Resources/Pawly/BlueIcon@2x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/Resources/Pawly/BlueIcon@3x.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/Resources/intro/PawlyWelcome.png` |
| added | +0/−0 | `Telegram/Telegram-iOS/Telegram.icon/Assets/Pawly.png` |
| modified | +19/−85 | `Telegram/Telegram-iOS/Telegram.icon/icon.json` |
| modified | +1/−1 | `Telegram/Telegram-iOS/ar.lproj/InfoPlist.strings` |
| modified | +12/−12 | `Telegram/Telegram-iOS/en.lproj/Localizable.strings` |
| modified | +1/−1 | `Telegram/Telegram-iOS/ko.lproj/InfoPlist.strings` |
| added | +637/−0 | `build-system/Make/CheckPawlyGramClips.sh` |
| modified | +12/−0 | `build-system/Make/Make.py` |
| added | +53/−0 | `build-system/Make/PawlyGramBadge/render.py` |
| added | +60/−0 | `build-system/Make/PawlyGramBazelCache.py` |
| added | +112/−0 | `build-system/Make/PawlyGramIPA.py` |
| added | +56/−0 | `build-system/Make/tests/test_pawlygram_bazel_cache.py` |
| added | +195/−0 | `build-system/Make/tests/test_pawlygram_ipa.py` |
| modified | +5/−5 | `build-system/appstore-configuration.json` |
| modified | +25/−9 | `submodules/AttachmentTextInputPanelNode/Sources/AttachmentTextInputPanelNode.swift` |
| modified | +5/−4 | `submodules/AuthorizationUI/Sources/AuthorizationSequenceSplashController.swift` |
| modified | +1/−0 | `submodules/BuildConfig/BUILD` |
| modified | +17/−0 | `submodules/BuildConfig/Sources/BuildConfig.m` |
| added | +29/−0 | `submodules/BuildConfig/Sources/PGClientConfig.h` |
| modified | +42/−0 | `submodules/ChatListUI/Sources/Node/ChatListItem.swift` |
| added | +34/−0 | `submodules/Display/Source/PawlyGramClipCovers.swift` |
| added | +265/−0 | `submodules/Display/Source/PawlyGramSupportBadge.swift` |
| modified | +4/−0 | `submodules/MediaPlayer/Sources/MediaPlayer.swift` |
| modified | +0/−3 | `submodules/MtProtoKit/Sources/MTRequestMessageService.m` |
| modified | +2/−1 | `submodules/PremiumUI/Sources/PremiumIntroScreen.swift` |
| modified | +8/−2 | `submodules/RMIntro/PublicHeaders/RMIntro/RMIntroViewController.h` |
| modified | +14/−106 | `submodules/RMIntro/Sources/core/animations.c` |
| modified | +1/−1 | `submodules/RMIntro/Sources/core/animations.h` |
| modified | +36/−37 | `submodules/RMIntro/Sources/platform/ios/RMIntroViewController.m` |
| modified | +1/−1 | `submodules/RMIntro/Sources/platform/ios/texture_helper.m` |
| added | +1008/−0 | `submodules/SettingsUI/Sources/PawlyGramClipsSettings.swift` |
| added | +9/−0 | `submodules/SettingsUI/Sources/PawlyGramSupportBadge.swift` |
| modified | +2/−2 | `submodules/SettingsUI/Sources/Privacy and Security/SelectivePrivacySettingsPeersController.swift` |
| modified | +1/−0 | `submodules/SettingsUI/Sources/Search/SettingsSearchableItems.swift` |
| modified | +29/−57 | `submodules/SettingsUI/Sources/Themes/ThemeSettingsAppIconItem.swift` |
| modified | +14/−10 | `submodules/SettingsUI/Sources/Themes/ThemeSettingsController.swift` |
| modified | +15/−1 | `submodules/TabBarUI/Sources/TabBarContollerNode.swift` |
| modified | +5/−20 | `submodules/TabBarUI/Sources/TabBarController.swift` |
| modified | +11/−2 | `submodules/TelegramCore/Sources/PendingMessages/StandaloneSendMessage.swift` |
| modified | +8/−4 | `submodules/TelegramCore/Sources/State/Serialization.swift` |
| modified | +50/−8 | `submodules/TelegramCore/Sources/TelegramEngine/Messages/LoadMessagesIfNecessary.swift` |
| modified | +253/−5 | `submodules/TelegramCore/Sources/TelegramEngine/Messages/SearchMessages.swift` |
| modified | +200/−0 | `submodules/TelegramCore/Sources/TelegramEngine/Messages/TelegramEngineMessages.swift` |
| modified | +27/−0 | `submodules/TelegramCore/Tests/StateSync/HiddenGapTests.swift` |
| modified | +69/−1 | `submodules/TelegramUI/Components/Chat/ChatMessageBubbleItemNode/Sources/ChatMessageBubbleItemNode.swift` |
| modified | +27/−1 | `submodules/TelegramUI/Components/Chat/ChatMessageForwardInfoNode/Sources/ChatMessageForwardInfoNode.swift` |
| modified | +35/−0 | `submodules/TelegramUI/Components/Chat/ChatMessageItemCommon/Sources/ChatMessageMergeFingerprint.swift` |
| modified | +1/−0 | `submodules/TelegramUI/Components/Chat/ChatMessageTextBubbleContentNode/BUILD` |
| modified | +193/−16 | `submodules/TelegramUI/Components/Chat/ChatMessageTextBubbleContentNode/Sources/ChatMessageTextBubbleContentNode.swift` |
| modified | +19/−0 | `submodules/TelegramUI/Components/Chat/ChatMessageWebpageBubbleContentNode/Sources/ChatMessageWebpageBubbleContentNode.swift` |
| modified | +112/−10 | `submodules/TelegramUI/Components/Chat/ChatTextInputPanelNode/Sources/ChatTextInputPanelComponent.swift` |
| modified | +41/−10 | `submodules/TelegramUI/Components/Chat/ChatTextInputPanelNode/Sources/ChatTextInputPanelNode.swift` |
| modified | +3/−0 | `submodules/TelegramUI/Components/ChatControllerInteraction/Sources/ChatControllerInteraction.swift` |
| added | +445/−0 | `submodules/TelegramUI/Components/ChatControllerInteraction/Sources/PawlyGramChatCovers.swift` |
| added | +44/−0 | `submodules/TelegramUI/Components/ChatControllerInteraction/Sources/PawlyGramCoverQueue.swift` |
| modified | +30/−2 | `submodules/TelegramUI/Components/ChatTitleView/Sources/ChatTitleComponent.swift` |
| modified | +33/−3 | `submodules/TelegramUI/Components/ChatTitleView/Sources/ChatTitleView.swift` |
| modified | +25/−0 | `submodules/TelegramUI/Components/PeerInfo/PeerInfoScreen/Sources/PeerInfoHeaderNode.swift` |
| modified | +2/−0 | `submodules/TelegramUI/Components/PeerInfo/PeerInfoScreen/Sources/PeerInfoScreen.swift` |
| modified | +4/−0 | `submodules/TelegramUI/Components/PeerInfo/PeerInfoScreen/Sources/PeerInfoScreenSettingsActions.swift` |
| modified | +29/−20 | `submodules/TelegramUI/Components/PeerInfo/PeerInfoScreen/Sources/PeerInfoSettingsItems.swift` |
| modified | +17/−3 | `submodules/TelegramUI/Components/PeerInfo/ProfileScreen/Sources/ProfileHeaderView.swift` |
| modified | +5/−0 | `submodules/TelegramUI/Components/PeerInfo/ProfileScreen/Sources/ProfileScreenComponent.swift` |
| modified | +6/−0 | `submodules/TelegramUI/Components/PeerInfo/ProfileScreen/Sources/Settings/SettingsActions.swift` |
| modified | +17/−12 | `submodules/TelegramUI/Components/PeerInfo/ProfileScreen/Sources/Settings/SettingsRowViews.swift` |
| modified | +6/−1 | `submodules/TelegramUI/Components/PeerInfo/ProfileScreen/Sources/Settings/SettingsScreenComponent.swift` |
| modified | +2/−2 | `submodules/TelegramUI/Components/Settings/SettingsModel/Sources/SettingsRows.swift` |
| modified | +2/−0 | `submodules/TelegramUI/Components/ShareScreen/Sources/ShareScreen.swift` |
| modified | +37/−1 | `submodules/TelegramUI/Components/StorageUsageScreen/Sources/PieChartComponent.swift` |
| added | +0/−0 | `submodules/TelegramUI/Resources/Animations/PawlyGramSupportHero.png` |
| added | +0/−0 | `submodules/TelegramUI/Resources/Animations/PawlyGramSupportHeroFrames.png` |
| added | +0/−0 | `submodules/TelegramUI/Resources/Animations/PawlyGramSupporter.png` |
| added | +0/−0 | `submodules/TelegramUI/Resources/Animations/PawlyGramSupporter.tgs` |
| added | +0/−0 | `submodules/TelegramUI/Resources/Animations/PawlyGramSupporterFrames.png` |
| modified | +9/−22 | `submodules/TelegramUI/Sources/AppDelegate.swift` |
| modified | +5/−1 | `submodules/TelegramUI/Sources/ApplicationShortcutItem.swift` |
| modified | +1/−1 | `submodules/TelegramUI/Sources/Chat/ChatControllerNavigateToMessage.swift` |
| modified | +26/−0 | `submodules/TelegramUI/Sources/ChatHistoryListNode.swift` |
| modified | +20/−0 | `submodules/TelegramUI/Sources/ChatInterfaceStateContextMenus.swift` |
| modified | +24/−0 | `submodules/TelegramUI/Sources/OpenUrl.swift` |
| added | +211/−0 | `submodules/TelegramUI/Sources/PawlyGramClipResource.swift` |
| added | +2288/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsComments.swift` |
| added | +449/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsComposer.swift` |
| added | +3391/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsController.swift` |
| added | +276/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsDocuments.swift` |
| added | +101/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsDust.swift` |
| added | +596/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsFeed.swift` |
| added | +111/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsGallery.swift` |
| added | +224/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsHidden.swift` |
| added | +465/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsImport.swift` |
| added | +895/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsIndex.swift` |
| added | +1122/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsPlayer.swift` |
| added | +160/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsPreview.swift` |
| added | +733/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsRank.swift` |
| added | +245/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsReview.swift` |
| added | +126/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsReviewControls.swift` |
| added | +218/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsRules.swift` |
| added | +1677/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsSession.swift` |
| added | +371/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsStatistics.swift` |
| added | +128/−0 | `submodules/TelegramUI/Sources/PawlyGramClipsStatus.swift` |
| added | +338/−0 | `submodules/TelegramUI/Sources/PawlyGramSupportSheet.swift` |
| modified | +113/−17 | `submodules/TelegramUI/Sources/TelegramRootController.swift` |
| modified | +1/−1 | `versions.json` |
