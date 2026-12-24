# ArgonClient — Full Feature List (EN / RU)

Total menu controls: **345** across **6 tabs** (extracted directly from `menus_settings_argon.cpp`).

> **Top bar buttons / Кнопки сверху меню:**
> - **Search (`Ctrl+F`)** — filter Argon settings by name / поиск по настройкам Argon.
> - **Max Smoothness & FPS** (`argon_optimize`) — applies competitive high-FPS / low-latency preset / применяет пресет максимальной плавности и FPS.

## 1. Protection / Защита (27)

### Auto Unfreeze & Aled (Physics Protection)

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Master Auto Unfreeze** | Toggle | `m_ClArgonAutoUnfreeze` | Master toggle for Argon Client auto unfreeze automation. | Автоматический анфриз напарника лазером и молотом. |
| **Self Auto Unfreeze** | Toggle | `m_ClArgonSelfAutoUnfreeze` | Simulates exact trajectory and fires laser ricochet so it arrives the moment you cross out of freeze. | Расчёт рикошета лазера при прыжках через фриз и аледах. |
| **Auto Aled** | Toggle | `m_ClArgonAutoAled` | Automatically equips hammer and boosts partner upwards right before hitting a 1-line freeze pit. | Спасение напарника молотом за 1 пиксель до линии фриза. |
| **Avoid Freeze Protection** | Toggle | `m_ClArgonAvoidFreeze` | Brakes at freeze edges and compensates for the pull when hooking another tee. | Тормозит у края фриза и компенсирует тягу, когда держишь игрока хуком. |
| **Ignore Freeze Near Start** | Toggle | `m_ClArgonAvoidFreezeStartIgnore` | Allows entering freeze within N tiles of speedrun start line. | Разрешать шаг во фриз возле стартовой зоны спидрана. |
| **Unfreeze Prediction Ticks** | Slider (10..50 ticks) | `m_ClArgonAutoUnfreezePredTicks` | Physics simulation lookahead ticks for calculating freeze exit and ricochet angle. | Глубина тиков предсказания физики траектории. |
| **Auto Unfreeze Friends** | Toggle | `m_ClArgonAutoUnfreezeFriends` | Automatically unfreezes DDNet friends using Laser with silent aimbot. | Сайлент анфриз друзей из списка DDNet лазером. |
| **Auto Aled Key** | Keybind | `+argon_auto_aled` | Hold key to perform Auto Aled rescue. | Клавиша для принудительного спасения напарника молотом. |
| **Self Unfreeze Key** | Keybind | `+argon_self_unfreeze` | Hold key for manual Self Auto Unfreeze. | Клавиша принудительного селф-анфриза. |
| **Avoid Freeze Key** | Keybind | `+argon_avoid_freeze` | Hold key to activate Avoid Freeze protection. | Клавиша удержания защиты от фриза. |

### Dummy & Team Assists

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Dummy Unfreeze Assist** | Toggle | `m_ClArgonAutoUnfreezeDummy` | Assists with unfreezing between player and dummy. Will NEVER shoot if target is not in freeze. | Дамми помогает анфризить основу и никогда не стреляет впустую. |
| **Main Tee Assists Dummy** | Toggle | `m_ClArgonMainAssistDummy` | When disabled (default), your main player never gets hijacked to unfreeze dummy — only dummy assists you. | Основа помогает анфризить дамми при необходимости. |
| **Dummy Walk & Jump Assist** | Toggle | `m_ClArgonDummyAssistMove` | Dummy walks or jumps to get line of sight/range to unfreeze you, and immediately stops when safe. | Дамми подходит для получения угла обзора для анфриза. |
| **Dummy Hook Save** | Toggle | `m_ClArgonDummyAssistHook` | Dummy reels you out of freeze traps or deep gaps. | Дамми вытягивает основу из ям и опасных мест. |
| **Dummy Auto Reset** | Toggle | `m_ClArgonDummyAutoReset` | Resets dummy if stuck in freeze. | Авто-сброс дамми при застревании во фризе на 10+ секунд. |

### Hazard Protection & Precision Steps

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Kill on Freeze** | Toggle | `m_ClArgonKillOnFreeze` | Automatically executes character upon freezing. | Убивает персонажа, как только тот замёрз. |
| **Kill on Freeze Delay** | Slider (0..3000 ms) | `m_ClArgonKillOnFreezeDelay` | Delay before auto-kill in milliseconds. | Задержка перед автоубийством. |
| **Safe Walk** | Toggle | `m_ClArgonSafeWalk` | Prevents walking off ledge boundaries. | Не даёт сойти с края при ходьбе. |
| **Quick Stop** | Toggle | `m_ClArgonQuickStop` | Cancels horizontal velocity immediately upon key release. | Гасит инерцию сразу после отпускания клавиш. |
| **Quick Stop: Ground Only** | Toggle | `m_ClArgonQuickStopGroundOnly` | Only apply inertia cancellation when grounded. | Тормозить только на земле. |
| **Pixel Walk** | Toggle | `m_ClArgonPixelWalk` | Micro-steps movement for sub-pixel precision. | Двигает тишку крошечными шагами. |
| **Pixel Walk Speed** | Slider (1..50 /s) | `m_ClArgonPixelWalkSpeed` | Steps frequency per second. | Сколько шагов в секунду. |
| **Auto Jump Save** | Toggle | `m_ClArgonAutoJumpSave` | Jumps automatically when falling towards freeze hazard. | Прыгает сам, чтобы спасти тебя от заморозки. |

### Rocketgun Save (Blast Boost Protection)

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Auto Rocketgun Save (Self)** | Toggle | `m_ClArgonRocketSave` | Automatically shoots grenade beneath you into ground/walls to blast you up when falling or near freeze. | Авто-выстрел гранатой под себя для взрывного спасения. |
| **Auto Rocketgun Save (Dummy)** | Toggle | `m_ClArgonRocketSaveDummy` | Dummy shoots grenade right under you to blast you upwards into safety if you are falling or frozen. | Дамми стреляет гранатой под основу при опасности. |
| **Rocket Save Key** | Keybind | `+argon_rocket_save` | Hold or press to blast-jump with grenade. | Клавиша выстрела гранатой под себя. |
| **Dummy Rocket Key** | Keybind | `+argon_dummy_rocket_save` | Commands dummy to blast grenade under you. | Клавиша выстрела гранатой дамми под основу. |

## 2. Combat / Бой, аимбот и боты (88)

### Master Aimbot & Target Tracking

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Master Aimbot** | Toggle | `m_ClArgonAimbot` | Master toggle for Argon Aimbot. | Основной переключатель аимбота. |
| **Global Silent Aim** | Toggle | `m_ClArgonAimbotSilent` | Silently sends aim angles in network packets without moving your screen view. | Выстрелы летят в цель без движения курсора на экране. |
| **Wall Check (Line-of-Sight)** | Toggle | `m_ClArgonAimbotWallCheck` | Only targets players that have clear line-of-sight without solid blocks. | Стрелять только при прямой видимости без стен. |
| **Prioritize War Enemies** | Toggle | `m_ClArgonAimbotPrioritizeWar` | Always targets players from the War list first when multiple targets are in range. | Приоритетный захват врагов из Вар-листа. |
| **Ignore Friends** | Toggle | `m_ClArgonAimbotIgnoreFriends` | Prevents aimbot and blocker from targeting players marked as DDNet friends. | Не атаковать и не таргетить друзей из списка DDNet. |
| **Show Aim FOV Cone** | Toggle | `m_ClArgonShowAimFov` | Draws visual FOV angle arc or circle around player matching current weapon. | Отображать сектор обзора FOV активного оружия на карте. |
| **FOV Visualizer Color** | Color | `m_ClArgonShowAimFovColor` | Color for FOV visualizer overlay. | Цвет линий и сектора FOV в палитре цветов. |
| **Aimbot Hold Key** | Keybind | `+argon_aimbot` | Hold key to activate aimbot lock. | Клавиша удержания аимбота. |
| **Aimbot Toggle Key** | Keybind | `argon_aimbot` | Toggle aimbot on and off. | Клавиша переключения аимбота. |
| **Toggle Silent Aim Key** | Keybind | `argon_toggle_silentaim` | Toggle silent aimbot mode. | Быстрое переключение сайлент-режима. |

### Combat Movement & Hook Controls

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Ghost Move** | Toggle | `m_ClArgonGhostMove` | Erratic pulsed movement making tracking unpredictable. | Делает движение рваным и трудным для предсказания. |
| **Ghost Move Mode** | Slider (0..2) | `m_ClArgonGhostMoveMode` | Mode: 0=Random, 1=Zigzag, 2=Circle. | Режим: случайный (0), зигзаг (1) или круг (2). |
| **Ghost Move Speed** | Slider (1..50) | `m_ClArgonGhostMoveSpeed` | Ghost move speed multiplier. | Скорость пульсации движения. |
| **Ghost Move Radius** | Slider (20..500 px) | `m_ClArgonGhostMoveRadius` | Ghost move circle radius in pixels. | Радиус кругового или зигзаг движения. |
| **Ghost Move: Direction** | Toggle | `m_ClArgonGhostMoveDir` | Pulses movement directions. | Пульсирует направление движения. |
| **Ghost Move: Jump** | Toggle | `m_ClArgonGhostMoveJump` | Pulses jump action. | Пульсирует прыжок. |
| **Ghost Move: Hook** | Toggle | `m_ClArgonGhostMoveHook` | Pulses hook action. | Пульсирует хук. |
| **Hook Closest** | Toggle | `m_ClArgonHookClosest` | Locks hook towards closest reachable non-friend player. | Наводит хук на ближайшего игрока. |
| **Hook Search Radius** | Slider (100..1500 px) | `m_ClArgonHookClosestRadius` | Search radius for hook closest. | Радиус поиска цели для хука. |
| **Hook Delay** | Slider (0..1000 ms) | `m_ClArgonHookClosestDelay` | Delay before hook strike in milliseconds. | Задержка перед броском хука. |
| **Hook Ignore Friends** | Toggle | `m_ClArgonHookClosestIgnoreFriends` | Do not target friends with hook closest. | Не хукать игроков из списка друзей. |
| **Filter Unhookable** | Toggle | `m_ClArgonHookClosestFilterUnhookable` | Ignore hook-immune targets. | Игнорировать игроков с иммунитетом к хуку. |
| **Auto Rehook** | Toggle | `m_ClArgonAutoRehook` | Re-latches hook before 1.25s break timeout for infinite hook lock. | Перецепляет хук, чтобы держать игрока без разрыва. |
| **Rehook Distance** | Slider (50..800 px) | `m_ClArgonAutoRehookDist` | Target distance threshold in pixels. | Дистанция удержания при рехуке. |
| **Rehook Mode** | Slider (0..1) | `m_ClArgonAutoRehookMode` | Rehook mode: 0=Reset, 1=Continue. | Режим: сброс (0) или продолжение (1). |
| **Balance Bot** | Toggle | `m_ClArgonBalanceBot` | Maintains position relative to target player. | Сам подстраивается под ближайшего игрока. |
| **Balance Bot Range** | Slider (50..1500 px) | `m_ClArgonBalanceBotRange` | Detection radius for Balance Bot. | Радиус поиска игрока. |
| **Balance Bot Offset** | Slider (-200..200 px) | `m_ClArgonBalanceBotOffset` | Horizontal target offset in pixels. | Мёртвая зона по горизонтали. |
| **Balance Bot: Below** | Toggle | `m_ClArgonBalanceBotBelow` | Allows targets above you. | Разрешает цели выше тебя. |
| **Balance Bot: Above** | Toggle | `m_ClArgonBalanceBotAbove` | Allows targets below you. | Разрешает цели ниже тебя. |

### Weapon Aimbot Configuration

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Hammer Aimbot** | Toggle | `m_ClArgonAimbotHammer` | Enable aimbot for hammer. | Авто-наведение молотом на цели вблизи. |
| **Hammer Silent Aim** | Toggle | `m_ClArgonAimbotHammerSilent` | Silent aim for hammer. | Сайлент наведение для молота. |
| **Hammer Reach** | Slider (40..400 px) | `m_ClArgonAimbotHammerRange` | Max range for hammer aimbot. | Дистанция захвата молотом. |
| **Hammer FOV** | Slider (10..360°) | `m_ClArgonAimbotHammerFov` | FOV angle for hammer aimbot. | Угол обзора для молота. |
| **Gun / Pistol Aimbot** | Toggle | `m_ClArgonAimbotGun` | Enable aimbot for pistol/gun. | Авто-наведение пистолетом с упреждением. |
| **Gun Silent Aim** | Toggle | `m_ClArgonAimbotGunSilent` | Silent aim for gun. | Сайлент наведение для пистолета. |
| **Gun Max Range** | Slider (100..2000 px) | `m_ClArgonAimbotGunRange` | Max range for pistol/gun aimbot. | Максимальная дистанция стрельбы пистолета. |
| **Gun FOV** | Slider (10..360°) | `m_ClArgonAimbotGunFov` | FOV angle for pistol aimbot. | Угол обзора для пистолета. |
| **Shotgun Aimbot** | Toggle | `m_ClArgonAimbotShotgun` | Enable aimbot for shotgun. | Авто-наведение дробовиком. |
| **Shotgun Silent Aim** | Toggle | `m_ClArgonAimbotShotgunSilent` | Silent aim for shotgun. | Сайлент наведение для дробовика. |
| **Shotgun Max Range** | Slider (100..2000 px) | `m_ClArgonAimbotShotgunRange` | Max range for shotgun aimbot. | Максимальная дистанция стрельбы дробовика. |
| **Shotgun FOV** | Slider (10..360°) | `m_ClArgonAimbotShotgunFov` | FOV angle for shotgun aimbot. | Угол обзора для дробовика. |
| **Grenade Launcher Aimbot** | Toggle | `m_ClArgonAimbotGrenade` | Enable aimbot for grenade launcher. | Авто-наведение гранатомётом с учётом баллистики. |
| **Grenade Silent Aim** | Toggle | `m_ClArgonAimbotGrenadeSilent` | Silent aim for grenade launcher. | Сайлент наведение для гранатомёта. |
| **Grenade Max Range** | Slider (100..2500 px) | `m_ClArgonAimbotGrenadeRange` | Max range for grenade launcher aimbot. | Максимальная дистанция стрельбы гранатомёта. |
| **Grenade FOV** | Slider (10..360°) | `m_ClArgonAimbotGrenadeFov` | FOV angle for grenade launcher aimbot. | Угол обзора для гранатомёта. |
| **Laser / Rifle Aimbot** | Toggle | `m_ClArgonAimbotLaser` | Enable aimbot for laser/rifle. | Мгновенное наведение лазером / винтовкой. |
| **Laser Silent Aim** | Toggle | `m_ClArgonAimbotLaserSilent` | Silent aim for laser/rifle. | Сайлент наведение для лазера. |
| **Laser Max Reach** | Slider (100..2500 px) | `m_ClArgonAimbotLaserRange` | Max range for laser/rifle aimbot. | Максимальная дистанция лазера. |
| **Laser FOV** | Slider (10..360°) | `m_ClArgonAimbotLaserFov` | FOV angle for laser aimbot. | Угол обзора для лазера. |
| **Hook Aimbot** | Toggle | `m_ClArgonAimbotHook` | Enable aimbot for hook. | Автоматическое наведение хука на цели. |
| **Hook Silent Aim** | Toggle | `m_ClArgonAimbotHookSilent` | Silent aim for hook. | Сайлент наведение хука. |
| **Hook Max Reach** | Slider (50..1000 px) | `m_ClArgonAimbotHookRange` | Max range for hook aimbot. | Максимальная дальность хука. |
| **Hook FOV** | Slider (10..360°) | `m_ClArgonAimbotHookFov` | FOV angle for hook aimbot. | Угол обзора для хука. |

### Blocker Bot & Bodyguard Defense

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Dummy Blocker Bot** | Toggle | `m_ClArgonDummyBlocker` | Runs DDNet-AI on the dummy. Use !ai dummy where and !ai dummy stats in chat. | Дамми играет через DDNet-AI. Команды в чате — !ai dummy where и !ai dummy stats. |
| **Main Player Blocker Bot** | Toggle | `m_ClArgonBlockBot` | Runs DDNet-AI on the active tee. Use !ai help to list the local commands. | DDNet-AI управляет основой. Команда !ai help покажет список команд. |
| **3rd Bot (Direct UDP)** | Toggle | `m_ClArgonAiThirdBot` | Spawns a 3rd DDNet-AI bot on the current server (max 3 per IP). Control via !ai 3 <cmd>. | Запускает 3-го бота на текущий сервер (макс. 3 игрока с одного IP). Управление в чате: !ai 3 where / !ai 3 wb left / !ai 3 target <ник> / !ai 3 stop. |
| **3rd Bot Mode** | Slider (0..4) | `m_ClArgonAiThirdMode` | 3rd bot mode: 0=Guard, 1=Full Map Fight, 2=Left WB, 3=Right WB, 4=Auto WB. | Режим 3-го бота: 0=Guard, 1=Вся карта, 2=Левое ВБ, 3=Правое ВБ, 4=Авто ВБ (ник: cl_argon_ai_third_name). |
| **Finish Block Target** | Toggle | `m_ClArgonAiFinishBlock` | Stays committed to finishing the current target into freeze instead of switching mid-block (still defends against third-party hooks). | Дожимает заблокированную цель до полного фриза, не переключаясь на других игроков (кроме защиты от чужого хука). |
| **DDNet-AI Mode** | Slider (0..4) | `m_ClArgonAiMode` | 0=Bodyguard, 1=Full Map Fight, 2=Left WB, 3=Right WB, 4=Auto WB. | 0=Bodyguard, 1=Вся карта, 2=Левое ВБ, 3=Правое ВБ, 4=Авто ВБ (также !wb left/right/auto, !roam, !guard). |
| **DDNet-AI Strong (1v1)** | Toggle | `m_ClArgonAiStrong` | DDNet-AI Strong search with throw lines, wall swings and hook planning. | Расширенный поиск DDNet-AI с расчётом бросков, раскачки и хука. |
| **DDNet-AI Auto Respawn** | Toggle | `m_ClArgonAiAutoRespawn` | Automatically respawns (with /kill fallback) when frozen, deep-frozen, or stuck on route to WB. | Авто-респавн (+ /kill fallback) при фризе, дип-фризе или застревании на пути к ВБ (основа + дамми). |
| **Auto Respawn Delay** | Slider (1..20 s) | `m_ClArgonAiRespawnSec` | Seconds frozen before triggering auto respawn. | Через сколько секунд во фризе бот делает респавн. |
| **Hammer Helper (Aled)** | Toggle | `m_ClArgonAiHammerHelper` | Bot Hammer Helper (Aled): unfreezes or knocks partner out of freeze with hammer. | Алед молотком: бот расфриживает и выбивает напарника от края фриза при переходе на ВБ или в бою. |
| **Blocker Radius** | Slider (200..3000 px) | `m_ClArgonDummyBlockerRadius` | Detection radius for dummy blocker in game units. | Дистанция обнаружения и защиты. |
| **Target Priority** | Slider (0..2) | `m_ClArgonBlockPriority` | Target selection priority. | Приоритет: ближайший (0), минимум HP (1), прицел (2). |
| **Auto Hammer** | Toggle | `m_ClArgonBlockAutoHammer` | Auto hammer target in blocker mode. | Автоматические удары молотом по заблокированному врагу. |
| **Spin Hammer** | Toggle | `m_ClArgonBlockSpinHammer` | Spin hammer around while blocking. | Вращение молотом вокруг себя при блокировке. |
| **Fast Hammer** | Toggle | `m_ClArgonBlockFastHammer` | Fastest possible hammer strike frequency. | Максимальная скорость ударов молотом. |
| **No Unfreeze Hammer** | Toggle | `m_ClArgonBlockNoHammerUnfreeze` | Prevents accidental unfreezing of enemies. | Запрет бить молотом замороженных и падающих врагов. |
| **Cooperative Duo Teamwork** | Toggle | `m_ClArgonBlockTeamwork` | Synchronizes Main and Dummy blockers for pincer positions and double hook. | Командная работа: основа + дамми зажимают врага в клещи. |
| **Adaptive Block Learning** | Toggle | `m_ClArgonBlockLearning` | Learns successful freeze throw patterns in real time. | Самообучение: бот смотрит бои на карте и учится закидывать во фриз. |
| **Bodyguard Bot** | Toggle | `m_ClArgonBodyguard` | Bodyguard bot follows and shields main tee. | Дамми неотступно следует рядом и закрывает тебя телом. |
| **Guard Distance** | Slider (50..800 px) | `m_ClArgonBodyguardDistance` | Follow distance for bodyguard. | Дистанция следования телохранителя. |
| **Protect Mode** | Slider (0..2) | `m_ClArgonBodyguardMode` | Protection mode: 0=Passive, 1=Defensive, 2=Aggressive. | Режим: пассивный (0), защита (1), агрессивный (2). |
| **Main Blocker Key** | Keybind | `+argon_block_bot` | Hold key to activate blocker bot on main player. | Клавиша удержания бота-блокера основы. |
| **Dummy Blocker Key** | Keybind | `+argon_dummy_blocker` | Hold key to activate dummy blocker combat. | Клавиша удержания режима телохранителя. |

> **Bot Version Toggle:** `Stable` / `Experimental` — **EN:** Stable = standard DDNet-AI search; Experimental = extra combat search near freeze (shared by main & dummy). **RU:** Stable — обычный DDNet-AI; Experimental — дополнительный расчёт боя у фриза (общая для основы и дамми).

### Block PvP Assist (Copy Love Box)

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Auto Freeze Hammer** | Toggle | `m_ClArgonBlockKillHammer` | Auto-hammers an enemy the exact tick DDNet physics predicts a guaranteed freeze landing. | Сам бьёт молотком в тик, когда физика точно предсказывает улет врага во фриз. |
| **Auto Hook Throw / Combo** | Toggle | `m_ClArgonBlockAutoThrow` | Automatically releases hook or executes hook+hammer combo when enemy trajectory lands in freeze. | Отпускает хук (или бьёт молотом с хука) ровно в момент гарантированного броска во фриз. |
| **Anti-Hook Counter** | Toggle | `m_ClArgonBlockAntiHook` | Instantly counter-hammers or jumps to escape when an enemy hooks you toward freeze. | Мгновенно отбивает молотком или прыгает, когда враг захукал и тянет тебя во фриз. |
| **Edge Guard Assist** | Toggle | `m_ClArgonBlockEdgeGuard` | Brakes before stepping straight into freeze during edge fights while allowing jumps. | Мягко тормозит у края фриза в размене, не мешая перепрыгивать. |
| **No Accidental Unfreeze** | Toggle | `m_ClArgonBlockNoAccidentalUnfreeze` | Cancels accidental manual hammer swings that would unfreeze an enemy you just froze. | Блокирует случайный клик молотком, который бы разморозил уже замороженного врага. |
| **DDNet-AI Freeze Shield** | Toggle | `m_ClArgonBlockFreezeShield` | ddnet-ai 2-tick escape shield for manual movement; only intervenes when no safe escape would remain. | Щит движения Guard() из ddnet-ai: вмешивается в последнюю миллисекунду, только если без него нет выхода из фриза. |
| **Air-Strafe Freeze Dodge** | Toggle | `m_ClArgonBlockAirDodge` | Auto air-strafes away from freeze and times air-jump when knocked toward freeze. | Когда тебя подбили молотом в сторону фриза — сам выкручивает стрейф и жмёт дабл-джамп на возврат. |
| **Auto Wall Rescue Hook** | Toggle | `m_ClArgonBlockWallSave` | Physics-verified ceiling/wall hook rescue when falling into freeze without air-jump. | Когда падаешь во фриз без прыжка — ищет по физике безопасный хук за стену/потолок и вытаскивает. |
| **Lethal Hammer Dodge** | Toggle | `m_ClArgonBlockHammerDodge` | Automatically micro-dodges or jumps when an enemy has a lethal hammer angle into freeze. | Авто-уворот/прыжок, когда враг вышел на смертельный угол молота, скидывающий тебя во фриз. |
| **Auto CLB Tube Swing** | Toggle | `m_ClArgonBlockTubeCross` | Executes ddnet-ai physics tube crossing on Copy Love Box when walking toward the left or right tube. | На Copy Love Box сам перелетает фриз-трубу в ВБ (физика ddnet-ai), когда идёшь к краю трубы. |
| **Freeze-Throw Visuals** | Toggle | `m_ClArgonBlockAssistVisuals` | Draws green freeze-throw arcs on enemies and red threat rings when enemy hammer would freeze you. | Зелёная дуга гарантированного фриз-удара на враге + красное кольцо, если молот врага убьёт тебя. |

## 3. Visuals / Визуалы (99)

### Player Prediction

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Player Prediction** | Toggle | `m_ClArgonPlayerPred` | Renders predicted future trajectory path. | Показывает будущий путь тишки. |
| **Prediction Style** | Slider (0..1) | `m_ClArgonPlayerPredStyle` | Style of path display: 0 = Line, 1 = Dots. | Вид пути: линия (0) или точки (1). |
| **Prediction Ticks** | Slider (10..150 ticks) | `m_ClArgonPlayerPredTicks` | Lookahead prediction ticks depth. | Насколько далеко видно путь. |
| **Prediction Accuracy** | Slider (0..2) | `m_ClArgonPlayerPredAccuracy` | Physics simulation accuracy level. | Точность симуляции: быстрая (0), нормальная (1), суб-тик (2). |
| **Prediction Opacity** | Slider (10..100%) | `m_ClArgonPlayerPredOpacity` | Path line/dots opacity. | Прозрачность пути. |
| **Freeze Highlight Color** | Toggle | `m_ClArgonPlayerPredFreezeCol` | Colors path segment when passing through freeze tiles. | Отдельный цвет для фриза на пути. |
| **Others Freeze Color** | Toggle | `m_ClArgonPlayerPredOthersFreezeCol` | Colors other players prediction path when passing freeze. | Отдельный цвет для чужого фриза. |
| **Other Tees Prediction** | Toggle | `m_ClArgonPlayerPredOthers` | Shows trajectory predictions for opponents and teammates. | Пути остальных игроков. |
| **Render Ghost Tee** | Toggle | `m_ClArgonPlayerPredRenderTee` | Renders ghost tee marker at the predicted destination. | Тишка-призрак в конце пути. |
| **Hook Release Trail** | Toggle | `m_ClArgonPlayerPredHookTrail` | Renders ballistic trail when releasing active hook. | Путь при отпускании хука. |

### Module List & Tactical Overlays

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Module List** | Toggle | `m_ClArgonModuleList` | Renders active cheat and automation modules list. | Список включённых функций на экране. |
| **Module List Corner** | Slider (0..3) | `m_ClArgonModuleListCorner` | Screen corner: 0 = Top-Left, 1 = Top-Right, 2 = Bottom-Left, 3 = Bottom-Right. | Угол экрана (0:TL, 1:TR, 2:BL, 3:BR). |
| **Module List Anim Speed** | Slider (1..20) | `m_ClArgonModuleListAnimSpeed` | Animation speed multiplier. | Скорость анимации списка. |
| **Module List Hue** | Slider (0..360°) | `(int *)m_ClArgonModuleListColor` | Text accent hue color. | Цвет текста списка. |
| **Square Target Boxes** | Toggle | `m_ClArgonAimbotTargetBoxes` | Renders clean closed square boxes around targets. | Чёткие квадратные боксы с полупрозрачной заливкой. |
| **Trajectory & Laser Visuals** | Toggle | `m_ClArgonAutoUnfreezeVisual` | Draws predicted trajectory lines and laser bounce path on screen. | Отображение линий траектории и рикошета лазера. |
| **In-Chat Notifications** | Toggle | `m_ClArgonAimbotNotifications` | Prints notification messages in chat. | Уведомления в игровом чате о срабатывании функций. |

### Tee Glow & Cosmetic Accessories

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Tee Radial Glow Aura** | Toggle | `m_ClArgonTeeGlow` | Renders radial emissive glow aura behind Tee. | Мягкая круговая аура свечения вокруг персонажа. |
| **Glow Aura Color** | Color | `m_ClArgonTeeGlowColor` | Custom color for Tee glow aura. | Выбор цвета ауры в палитре цветов. |
| **Glow Radius** | Slider (10..80 px) | `m_ClArgonTeeGlowRadius` | Radius of emissive glow aura in pixels. | Радиус рассеивания ауры свечения. |
| **Glow on Friends** | Toggle | `m_ClArgonTeeGlowFriends` | Also render glow aura around DDNet friends. | Отображать ауру свечения у друзей из списка. |
| **Rainbow Glow Cycle** | Toggle | `m_ClArgonTeeGlowRainbow` | Cycles glow aura hue continuously through rainbow spectrum. | Плавная динамическая смена спектра радуги. |
| **Cosmetic Accessories** | Toggle | `m_ClArgonAccessories` | Master toggle for Tee cosmetic accessories. | Мастер-переключатель визуальных аксессуаров. |
| **Animated Wings (Sides)** | Toggle | `m_ClArgonAccessoriesWings` | Renders classic animated flapping angel wings on the sides of Tee. | Классические анимированные взмахивающие крылья по бокам. |
| **Wings Color** | Color | `m_ClArgonAccessoriesWingsColor` | Custom color for wings. | Цвет обычных крыльев в палитре цветов. |
| **Laser Energy Wings (Back)** | Toggle | `m_ClArgonAccessoriesLaserWings` | Renders futuristic laser energy wings attached to the spine on Tee's back. | Лазерные крылья мехи за спиной тишки. |
| **Laser Wings Color** | Color | `m_ClArgonAccessoriesLaserWingsColor` | Custom color for laser wings. | Цвет лазерных крыльев в палитре цветов. |
| **Laser Wing Beams** | Slider (2..6) | `m_ClArgonAccessoriesLaserWingsBeams` | Number of energy laser beams per wing. | Количество лазерных лучей на крыле. |
| **Cyber Katana (Back)** | Toggle | `m_ClArgonAccessoriesKatana` | Wears diagonal sheathed katana / cyber blade across the back with swaying tassel. | Неоновая катана в ножнах по диагонали за спиной. |
| **Katana Accent Color** | Color | `m_ClArgonAccessoriesKatanaColor` | Custom color for katana neon accents. | Цвет акцентов и свечения катаны. |
| **Demon / Cyber Horns** | Toggle | `m_ClArgonAccessoriesHorns` | Renders curved glowing demonic / cyber horns with gradient and rune bands. | Изогнутые светящиеся рога демона на голове. |
| **Horns Color** | Color | `m_ClArgonAccessoriesHornsColor` | Custom color for demon horns. | Цвет рогов демона в палитре цветов. |
| **Royal Golden Crown** | Toggle | `m_ClArgonAccessoriesCrown` | Wears royal golden king crown with glowing embedded gems. | Золотая королевская корона с сияющими самоцветами. |
| **Crown Gems Color** | Color | `m_ClArgonAccessoriesCrownColor` | Custom color for crown gemstones. | Цвет драгоценных камней короны. |
| **Orbiting Mystic Orbs** | Toggle | `m_ClArgonAccessoriesOrbiters` | Renders glowing runic energy orbs orbiting smoothly around Tee in 3D projection. | Вращающиеся магические сферы с шлейфом вокруг тишки. |
| **Orbiting Orbs Color** | Color | `m_ClArgonAccessoriesOrbitersColor` | Custom color for orbiting orbs. | Цвет парящих сфер в палитре цветов. |
| **Devil / Cyber Tail** | Toggle | `m_ClArgonAccessoriesTail` | Renders animated sinuous devil/cyber tail with spade tip behind Tee. | Анимированный виляющий хвост демона со стрелой. |
| **Tail Color** | Color | `m_ClArgonAccessoriesTailColor` | Custom color for devil tail. | Цвет хвоста в палитре цветов. |
| **Cyber Halo Ring** | Toggle | `m_ClArgonAccessoriesHalo` | Renders floating glowing neon halo above Tee. | Парящий неоновый нимб над головой персонажа. |
| **Halo Color** | Color | `m_ClArgonAccessoriesHaloColor` | Custom color for floating halo. | Цвет нимба в палитре цветов. |
| **China Hat (Conical)** | Toggle | `m_ClArgonAccessoriesChinaHat` | Renders asian conical straw hat on top of Tee head. | Азиатская коническая шляпа на голове тишки. |
| **China Hat Color** | Color | `m_ClArgonAccessoriesHatColor` | Custom color for conical china hat. | Цвет шляпы в палитре цветов. |
| **Accessories on Friends** | Toggle | `m_ClArgonAccessoriesFriends` | Also render accessories on DDNet friends. | Отображать аксессуары также у друзей. |
| **Tee Breasts (Cosmetic)** | Toggle | `m_ClArgonAccessoriesBreasts` | Adds stylized anime-style chest / cleavage to Tee with bra top. | Стилизованная грудь на теле тишки с топом и физикой. |
| **Bust Size** | Slider (1..4) | `m_ClArgonAccessoriesBreastsSize` | Adjust chest bust size from 1 to 4. | Размер груди (1: Small, 2: Medium, 3: Large, 4: Oppai). |
| **Bra / Top Color** | Color | `m_ClArgonAccessoriesBreastsColor` | Custom color for bikini / bra top. | Цвет топа / бюстгальтера в палитре цветов. |
| **Jiggle / Bounce Physics** | Toggle | `m_ClArgonAccessoriesBreastsPhysics` | Dynamic jiggle and bounce physics when running and jumping. | Динамическая физика покачивания груди при движении. |

### Weapon Trajectory & Projectiles

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Weapon Trajectory** | Toggle | `m_ClArgonWeaponTraj` | Renders weapon aim trajectory. | Показывает, куда уйдёт выстрел. |
| **Trajectory Ticks** | Slider (10..150 ticks) | `m_ClArgonWeaponTrajTicks` | Length of trajectory in simulation ticks. | Длина траектории. |
| **Trajectory Opacity** | Slider (10..100%) | `m_ClArgonWeaponTrajOpacity` | Opacity of predicted line. | Прозрачность траектории. |
| **Projectile Marker** | Toggle | `m_ClArgonWeaponTrajMarker` | Renders marker at predicted impact point. | Метка снаряда в конце линии. |
| **Bounce Markers** | Toggle | `m_ClArgonWeaponTrajBounces` | Renders markers on grenade ricochet points. | Метки точек отскока. |
| **Gun Trajectory** | Toggle | `m_ClArgonWeaponTrajGun` | Show pistol trajectory. | Траектория пистолета. |
| **Shotgun Trajectory** | Toggle | `m_ClArgonWeaponTrajShotgun` | Show shotgun spread trajectories. | Траектория шотгана. |
| **Grenade Trajectory** | Toggle | `m_ClArgonWeaponTrajGrenade` | Show ballistic grenade launcher arc. | Траектория гранаты. |
| **Laser Line** | Toggle | `m_ClArgonWeaponTrajLaser` | Show laser ray and ricochet bounce. | Линия лазера. |

### Bullet Lines & HUD Tracers

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Bullet Line** | Toggle | `m_ClArgonBulletLine` | Renders tracer lines for active airborne projectiles. | Линии для снарядов в воздухе. |
| **Line Fade Time** | Slider (100..3000 ms) | `m_ClArgonBulletLineFade` | Fade time in milliseconds for projectile trails. | Время угасания линий снарядов. |
| **Max Bullet Lines** | Slider (10..200) | `m_ClArgonBulletLineMax` | Maximum active projectile tracer lines. | Максимальное число линий одновременно. |
| **Line Color Mode** | Slider (0..2) | `m_ClArgonBulletLineColorMode` | Color style for projectile lines. | Режим цвета: оружие (0), радуга (1), статика (2). |
| **Bullet Line Opacity** | Slider (10..100%) | `m_ClArgonBulletLineOpacity` | Opacity of projectile bullet lines. | Прозрачность линий. |
| **Local Projectiles** | Toggle | `m_ClArgonBulletLineLocal` | Renders lines for self-fired projectiles. | Линии своих снарядов. |
| **Enemy Projectiles** | Toggle | `m_ClArgonBulletLineEnemy` | Renders lines for enemy projectiles. | Линии снарядов противников. |
| **Teammate Projectiles** | Toggle | `m_ClArgonBulletLineTeam` | Renders lines for teammate projectiles. | Линии снарядов союзников. |
| **End Marker** | Toggle | `m_ClArgonBulletLineEndMarker` | Draws marker at current projectile head. | Метка в конце полёта. |
| **HUD Snap Tracers** | Toggle | `m_ClArgonHudTracers` | Draws snap lines from center of screen to visible enemies. | Линии-трейсеры от прицела к видимым целям. |
| **Tracer Thickness** | Slider (1..10 px) | `m_ClArgonHudTracersThickness` | Line thickness for HUD snap tracers. | Толщина линий трейсеров. |
| **Show Hit Markers** | Toggle | `m_ClArgonHudTracersShowHits` | Renders hit impact markers. | Маркер попадания на конце трейсера. |

### Rainbow Tee & Chroma Visuals

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Rainbow Tee** | Toggle | `m_TcRainbowTees` | Toggles chromatic cycling colors on Tee skin. | Плавная радужная смена цветов скина персонажа. |
| **Rainbow Target** | Choice (Все/Тело/Ноги) | `m_TcRainbowTeePart` | Which part of the tee skin cycles rainbow colors. | Часть скина для радужной смены. |
| **Rainbow Speed** | Slider (10..400%) | `m_TcRainbowSpeed` | Chroma cycle speed multiplier. | Скорость анимации спектра радуги. |
| **Chroma Mode** | Slider (1..4) | `m_TcRainbowMode` | Chroma pattern: 1 = Rainbow, 2 = Pulse, 3 = Darkness, 4 = Random. | Режим: 1: Радуга, 2: Пульс, 3: Тьма, 4: Случайный. |
| **Rainbow on Others** | Toggle | `m_TcRainbowOthers` | Applies rainbow cycling skin to other visible players. | Отображать радугу на остальных игроках. |
| **Rainbow Weapon** | Toggle | `m_TcRainbowWeapon` | Applies chroma color cycle to active held weapon. | Радужный перелив цвета экипированного оружия. |
| **Rainbow Hook** | Toggle | `m_TcRainbowHook` | Applies rainbow colors to hook head and chain. | Радужная расцветка летящего крюка. |

### Minecraft & CS Cheat Visuals

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Target Circle (KillAura)** | Toggle | `m_ClArgonTargetCircle` | Renders rotating holographic neon target circle ESP around locked/nearest aimbot target. | Вращающийся голографический круг захвата цели в стиле Minecraft Rise/LiquidBounce. |
| **Target Circle Color** | Color | `m_ClArgonTargetCircleColor` | Custom color for target aura circle. | Цвет голографического круга цели. |
| **Rainbow Target Circle** | Toggle | `m_ClArgonTargetCircleRainbow` | Cycles target circle color in chroma rainbow. | Радужный режим круга захвата цели. |
| **Offscreen Indicator Arrows** | Toggle | `m_ClArgonOffscreenArrows` | Renders sleek directional offscreen arrows with distance tags. | Стрелки-указатели на врагов за границами экрана в стиле CS:GO Skeet/Neverlose. |
| **Offscreen Arrows Color** | Color | `m_ClArgonOffscreenArrowsColor` | Custom color for offscreen enemy arrows. | Цвет стрелок-указателей. |
| **Arrows Screen Radius** | Slider (100..450 px) | `m_ClArgonOffscreenArrowsRadius` | Screen radius distance for offscreen indicators. | Радиус отображения стрелок от центра экрана. |
| **Movement Ribbon Trail** | Toggle | `m_ClArgonMovementTrail` | Renders smooth glowing fading ribbon trail behind Tee motion path. | Светящаяся неоновая лента перемещения персонажа (Breadcrumbs) из Minecraft читов. |
| **Movement Trail Color** | Color | `m_ClArgonMovementTrailColor` | Custom color for movement ribbon trail. | Цвет неонового шлейфа перемещения. |
| **Rainbow Movement Trail** | Toggle | `m_ClArgonMovementTrailRainbow` | Cycles movement trail in chroma rainbow colors. | Радужный перелив ленты движения. |

### Extended Cyber Visuals & HUD

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Sound ESP Sonar Waves** | Toggle | `m_ClArgonSoundEsp` | Renders expanding sonar ripples and audio ESP tags through walls and offscreen. | Расходящиеся кольца сонара и метки звуков прыжков, выстрелов и шагов. |
| **Sound ESP Color** | Color | `m_ClArgonSoundEspColor` | Custom color for sound sonar pulses. | Цвет колец звукового сонара. |
| **Sonar Wave Radius** | Slider (50..600 px) | `m_ClArgonSoundEspRadius` | Max radius for sound ESP sonar wave. | Максимальный радиус расширения волны звука. |
| **Rainbow Sound Sonar** | Toggle | `m_ClArgonSoundEspRainbow` | Cycles sound ESP sonar waves in chroma rainbow. | Радужный перелив колец сонара звуков. |
| **Cyber Speedometer HUD** | Toggle | `m_ClArgonSpeedometer` | Renders high-tech digital speedometer and dynamic acceleration meter. | Футуристический цифровой спидометр с шкалой ускорения. |
| **Speedometer Scale** | Slider (50..200%) | `m_ClArgonSpeedometerScale` | Size scale multiplier for speedometer HUD. | Масштаб виджета спидометра. |
| **Speedometer Position** | Choice (Снизу/Сверху/Прицел) | `m_ClArgonSpeedometerPos` | Position of the speedometer on screen. | Расположение на экране. |
| **Speedometer Color** | Color | `m_ClArgonSpeedometerColor` | Custom color for cyber speedometer. | Цвет акцентов и цифр спидометра. |
| **Air-Jump Shockwave Rings** | Toggle | `m_ClArgonAirJumpRings` | Emits expanding planar shockwave rings under feet when performing air jump. | Голографические ударные кольца и всплеск энергии при дабл-джампе. |
| **Air-Jump Rings Color** | Color | `m_ClArgonAirJumpRingsColor` | Custom color for air jump shockwaves. | Цвет ударных волн прыжка в воздухе. |
| **Rainbow Air-Jump Rings** | Toggle | `m_ClArgonAirJumpRingsRainbow` | Rainbow cycling air-jump shockwave rings. | Радужный режим ударных волн прыжка. |
| **Laser Impact Shockwaves** | Toggle | `m_ClArgonLaserShockwave` | Emits expanding impact wave and sparks when laser bounces or strikes. | Неоновые ударные кольца и искры при отскоке и попадании лазера. |
| **Laser Shockwave Color** | Color | `m_ClArgonLaserShockwaveColor` | Custom color for laser impact shockwave. | Цвет волны удара лазера. |
| **Freeze Frosted Vignette** | Toggle | `m_ClArgonFreezeVignette` | Renders frosted ice vignette around screen borders with proximity warning. | Морозная ледяная виньетка по краям экрана с пульсацией опасности. |
| **Vignette Intensity** | Slider (20..100%) | `m_ClArgonFreezeVignetteIntensity` | Visual intensity of frosted freeze vignette. | Интенсивность ледяной виньетки. |

## 4. Automation / Автоматизация и дамми (48)

### Dummy Fly & Autopilot Systems

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Dummy Fly** | Toggle | `m_ClArgonDummyFly` | Automated tandem flying using hook and hammer boosts. | Дамми сами поднимают тишку хуком и хаммером. |
| **Autopilot + Free Camera** | Toggle | `m_ClArgonDummyFlyAutopilot` | Flies group towards mouse cursor target. | Полёт всей группы к точке под курсором. |
| **Dummy Fly Mode** | Slider (0..2) | `m_ClArgonDummyFlyMode` | Fly action: 0 = Hook, 1 = Hammer, 2 = Both. | Выбор действий: хук (0), хаммер (1) или оба (2). |
| **Hit if Frozen** | Toggle | `m_ClArgonDummyFlyHitFrozen` | Allow hammer hits on frozen tee. | Удары хаммером по замороженной тишке. |
| **Tripple Fly** | Toggle | `m_ClArgonDummyFlyTripple` | Synchronized triple-tee chain flying. | Цепочка из трёх тишек для трипл-флая. |
| **Tripple Mode** | Slider (0..1) | `m_ClArgonDummyFlyTrippleMode` | Tripple hook timing mode. | Когда держать хук на третьей тишке. |
| **Tripple Distance** | Slider (50..500 px) | `m_ClArgonDummyFlyTrippleDist` | Chain hook trigger distance. | Дистанция срабатывания хука в цепочке. |

### Special Movement & Autopilots

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Jet Ride** | Toggle | `m_ClArgonJetRide` | Autopilot navigation using jetpack recoil. | Автопилот полёта на джетпаке. |
| **Jet Ride Speed** | Slider (1..50) | `m_ClArgonJetRideSpeed` | Jet ride waypoint speed multiplier. | Скорость управления точкой пути. |
| **Jet Ride: Render Line** | Toggle | `m_ClArgonJetRideRenderLine` | Render destination guide line. | Показывает линию пути. |
| **Jet Ride: Render Tee** | Toggle | `m_ClArgonJetRideRenderTee` | Render preview ghost tee. | Показывает тишку в конце пути. |
| **Hook Ride** | Toggle | `m_ClArgonHookRide` | Autopilot flight using hook latching. | Автопилот полёта на хуке. |
| **Hook Ride Speed** | Slider (1..50) | `m_ClArgonHookRideSpeed` | Hook ride waypoint speed multiplier. | Скорость управления точкой пути. |
| **Hook Ride: Render Line** | Toggle | `m_ClArgonHookRideRenderLine` | Render hook ride line. | Показывает линию пути. |
| **Hook Ride: Render Tee** | Toggle | `m_ClArgonHookRideRenderTee` | Render hook preview tee. | Показывает тишку в конце пути. |
| **Moon Walk** | Toggle | `m_ClArgonMoonWalk` | Animated reversed moonwalk movement. | Ноги бегут в одну сторону, а тишка едет в другую. |

### Multi-Dummy Profiles (1-4 Dummies)

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Preset Name** | Edit | `pName` | Nickname for this dummy slot. | Имя тишки для этого слота дамми. |
| **Preset Clan** | Edit | `pClan` | Clan tag for this dummy slot. | Клан тишки для этого слота дамми. |
| **Preset Skin** | Edit | `pSkin` | Skin for this dummy slot. | Скин тишки для этого слота дамми. |

> **Slot Buttons:** `Apply Slot` (apply selected profile), `Launch App` (launch extra client instance), `Control: Main / Dummy` (switch control). / `Apply Slot` (применить слот), `Launch App` (запустить отдельный клиент), `Control: Main / Dummy` (переключить управление).

### Chat Automation & Emotes

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Auto Reply** | Toggle | `m_ClArgonAutoReply` | Auto replies to chat messages. | Автоматически отвечает в чате. |
| **Reply Cooldown** | Slider (1..60 s) | `m_ClArgonAutoReplyCooldown` | Cooldown in seconds between automated replies. | Задержка между авто-ответами. |
| **Reply to Mentions** | Toggle | `m_ClArgonAutoReplyMentions` | Reply when tagged in chat. | Отвечать на упоминания твоего ника. |
| **Mention Reply Text** | Edit | `m_ClArgonAutoReplyMentionText` | Auto reply text for mentions. | Текст ответа на упоминание. |
| **Reply to Whispers** | Toggle | `m_ClArgonAutoReplyWhispers` | Reply to incoming private messages. | Отвечать на личные сообщения. |
| **Whisper Reply Text** | Edit | `m_ClArgonAutoReplyWhisperText` | Auto reply text for whispers. | Текст ответа на личное сообщение. |
| **Auto Reply to Muted Players** | Toggle | `m_ClArgonAutoReplyMuted` | Automatically reply to players who are muted or in foes list. | Автоматический ответ игрокам, которые у вас в муте. |
| **Muted Reply Text** | Edit | `m_ClArgonAutoReplyMutedText` | Auto reply text sent to muted players. | Текст ответа замученным игрокам. |
| **Join Message** | Toggle | `m_ClArgonJoinMessage` | Sends greeting message upon server connection. | Отправляет сообщение в чат после входа на сервер. |
| **Join Message Text** | Edit | `m_ClArgonJoinMessageText` | Text sent after connecting. | Текст этого сообщения. |
| **Kill Say** | Toggle | `m_ClArgonKillSay` | Sends chat phrase on scoring a kill. | Пишет фразу в чат после твоего убийства. |
| **On Kill Phrase** | Edit | `m_ClArgonKillSayText` | Kill say chat message. | Фраза на убийство. |
| **Death Say** | Toggle | `m_ClArgonDeathSay` | Sends chat phrase when you die. | Пишет фразу в чат после твоей смерти. |
| **On Death Phrase** | Edit | `m_ClArgonDeathSayText` | Death say chat message. | Фраза на смерть. |
| **Emote Spam** | Toggle | `m_ClArgonEmoteSpam` | Periodically displays emoticons. | Спамит эмоции над тишкой. |
| **Random Emote** | Toggle | `m_ClArgonEmoteSpamRandom` | Picks random emoticon each trigger. | Каждый раз берёт случайную эмоцию. |
| **Emote Interval** | Slider (50..3000 ms) | `m_ClArgonEmoteSpamInterval` | Interval between emotions. | Пауза между эмоциями. |
| **Emoticon ID** | Slider (0..15) | `m_ClArgonEmoteSpamEmoticon` | Emoticon index (0 to 15). | Какую эмоцию спамить. |

### Anti-AFK & Voting Automation

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Anti AFK** | Toggle | `m_ClArgonAntiAfk` | Simulates activity to prevent idle kick. | Имитирует активность, чтобы не кикнуло за простой. |
| **Anti AFK Interval** | Slider (500..60000 ms) | `m_ClArgonAntiAfkInterval` | Anti AFK pulse interval in milliseconds. | Пауза между имитациями активности. |
| **Auto Team** | Toggle | `m_ClArgonAutoTeam` | Automatically joins configured team upon connection. | Заходит в выбранную команду после входа. |
| **Target Team Number** | Slider (0..64) | `m_ClArgonAutoTeamNum` | Team number to join automatically. | Номер команды. |
| **Auto Vote (F3/F4)** | Toggle | `m_ClArgonAutoVote` | Automatically casts vote when poll begins. | Голосует автоматически в любом голосовании. |
| **Vote Delay** | Slider (0..10000 ms) | `m_ClArgonAutoVoteDelay` | Delay in ms before casting vote. | Задержка перед голосованием. |
| **Vote No (F4)** | Toggle | `m_ClArgonAutoVoteNo` | Vote No instead of Yes. | Голосовать против вместо «за». |
| **Auto Kick Polls** | Toggle | `m_ClArgonAutoKick` | Periodically initiates callvote kick. | Сам запускает голосование за кик. |
| **Specific Target ID** | Toggle | `m_ClArgonAutoKickSpecific` | Kick specific player ID instead of random. | Кикать конкретного игрока вместо случайного. |
| **Kick Target ID** | Slider (0..64) | `m_ClArgonAutoKickTargetId` | Player Client ID for kick vote. | Номер этого игрока. |
| **Kick Reason** | Edit | `m_ClArgonAutoKickReason` | Callvote kick reason text. | Причина кика. |

## 5. TAS / Запись и проигрывание (argon_tas) (77)

### Recording & Playback

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **&s_BtnRecord** | Button | `btn:Record / Stop` | argon_tas_record | pRecLabel |
| **&s_BtnPause** | Button | `btn:Pause / Unpause` | argon_tas_pause | pPauseLabel |
| **&s_BtnPlay** | Button | `btn:Play / Stop` | argon_tas_play | pPlayLabel |
| **&s_BtnClear** | Button | `btn:Clear` | argon_tas_clear | Clear Memory |
| **&s_BtnReset** | Button | `btn:Reset` | argon_tas_reset | Kill & Reset |
| **TPS** | Slider (1..200 tps) | `m_ClArgonTasTps` | Ticks per second / simulation speed. | Скорость хода времени при записи. |
| **Auto Showall (send /showall)** | Toggle | `m_ClArgonTasAutoShowall` | Sends /showall to server on record start. | Отправляет /showall при старте записи. |

### Part System

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Enabled** | Toggle | `m_ClArgonTasPartSystem` | Record run in parts (one player per pass). | Запись по частям — по одной тишке за проход. |
| **Pairs / Each tee** | Toggle | `m_ClArgonTasPartMode` | Record in pairs or each tee individually. | Писать парами тишек (вкл) или каждую отдельно (выкл). |
| **Pairs Grouping** | Choice (1+2 \| 3+4/1+3 \| 2+4/1+4 \| 2+3) | `m_ClArgonTasPairGroup` | How tees are grouped into pairs. | Как тишки разбиваются на пары. |
| **&s_BtnSwapPart** | Button | `btn:Swap pair / Next tee` | argon_tas_swap_part | aSwapLabel |

### Manual Step & Timing

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Rewind ticks** | Slider (1..200 ticks) | `m_ClArgonTasRewindTicks` | Step size for manual rewinding. | Размер шага отката назад. |
| **Forward ticks** | Slider (1..200 ticks) | `m_ClArgonTasForwardTicks` | Step size for fast forwarding. | Размер шага прокрутки вперёд. |
| **Reset delay** | Slider (0..1000 ms) | `m_ClArgonTasResetDelay` | Delay between kill commands in ms. | Задержка между убийствами, как на сервере. |

### Auto Rewind, Forward & Pause

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Auto Rewind Enabled** | Toggle | `m_ClArgonTasAutoRewind` | Auto rewind on mistake. | Автоматически откатывает запись при ошибке. |
| **Rewind Ticks** | Slider (5..200 ticks) | `m_ClArgonTasAutoRewindTicks` | Ticks to rollback on trigger. | На сколько откатывать при срабатывании. |
| **Rewind on Freeze** | Toggle | `m_ClArgonTasAutoRewindFreeze` | Rewind on hitting freeze. | Откат при попадании во фриз. |
| **Rewind on Death** | Toggle | `m_ClArgonTasAutoRewindDeath` | Rewind on death. | Откат при смерти. |
| **Rewind on Tele** | Toggle | `m_ClArgonTasAutoRewindTele` | Rewind on teleport. | Откат при телепорте. |
| **Auto Forward Enabled** | Toggle | `m_ClArgonTasAutoForward` | Fast-forward through freeze. | Автоматически проматывает фриз вперёд. |
| **Look Ahead Ticks** | Slider (5..200 ticks) | `m_ClArgonTasAutoForwardTicks` | Look ahead ticks for auto forward. | На сколько тиков смотреть вперёд. |
| **Auto Pause Enabled** | Toggle | `m_ClArgonTasAutoPause` | Pause recording on event. | Автоматически ставит запись на паузу. |
| **Pause on Freeze** | Toggle | `m_ClArgonTasAutoPauseFreeze` | Pause on freeze. | Пауза при попадании во фриз. |
| **Pause on Death** | Toggle | `m_ClArgonTasAutoPauseDeath` | Pause on death. | Пауза при смерти. |
| **Pause on Tele** | Toggle | `m_ClArgonTasAutoPauseTele` | Pause on teleport. | Пауза при телепорте. |

### Path & HUD Visuals

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Draw Path** | Toggle | `m_ClArgonTasDrawPath` | Renders trajectory path line. | Рисует линию пути записи. |
| **Path Color** | Color | `(unsigned int *)m_ClArgonTasPathColor` | Color of path trajectory. | Цвет линии пути. |
| **Show Frames** | Slider (0..1000 frames) | `m_ClArgonTasPathFrames` | Number of path frames rendered around current tick. | Сколько кадров пути показывать (0 = all). |
| **Start Tees** | Toggle | `m_ClArgonTasStartTees` | Render markers at starting positions of all recorded tees. | Показывает стартовые позиции тишек. |
| **Record Info HUD** | Toggle | `m_ClArgonTasRecordInfo` | Render on-screen TAS status and input overlay. | Панель с данными записи на экране. |

### Hotkeys

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Record Key** | Keybind | `argon_tas_record` | Toggle recording. | Клавиша включения записи. |
| **Play Key** | Keybind | `argon_tas_play` | Toggle playback. | Клавиша воспроизведения. |
| **Pause Key** | Keybind | `argon_tas_pause` | Toggle pause. | Клавиша паузы. |
| **Clear Key** | Keybind | `argon_tas_clear` | Clear recording. | Клавиша удаления записи. |
| **Reset Key** | Keybind | `argon_tas_reset` | Kill tee and restart section. | Клавиша убийства тишки. |
| **Swap Part Key** | Keybind | `argon_tas_swap_part` | Switch active part or pair. | Клавиша переключения части. |
| **Rewind Key** | Keybind | `argon_tas_rewind` | Rewind ticks. | Клавиша отката записи назад. |
| **Forward Key** | Keybind | `argon_tas_forward` | Fast forward ticks. | Клавиша прокрутки записи вперёд. |

### Records Manager

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **&s_BtnLoadRec** | Button | `btn:Load` | argon_tas_load | Load Record |
| **&s_BtnDeleteRec** | Button | `btn:Delete` | argon_tas_delete | Delete Record |
| **Name...** | Edit | `m_ClArgonTasRecordName` | Filename to save current recording. | Имя записи при сохранении. |
| **&s_BtnUpdateRec** | Button | `btn:Update / Shared` | argon_tas_save | Update / Shared |
| **&s_BtnNewRec** | Button | `btn:New` | argon_tas_save | Save as New |
| **&s_BtnRefreshRec** | Button | `btn:Refresh / Refreshing...` | argon_tas_refresh | Refresh Records |

> **Record Selector:** `<` / `[record name]` / `>` — select a recording from the list / выбор записи из списка.

### Optimize & Fake Aim

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **&s_BtnCleanInputs** | Button | `btn:Clean Inputs` | argon_tas_clean_inputs | Clean Inputs |
| **Angles** | Choice (None/Direct/Spin) | `m_ClArgonTasFakeAimAngles` | How aim angles are replaced inside the recording. | Чем заменять углы прицела в записи. |
| **Spin speed** | Slider (-50..50) | `m_ClArgonTasFakeAimSpinSpeed` | Aim spin speed multiplier. | Скорость вращения прицела. |
| **&s_BtnFakeAim** | Button | `btn:Apply Fake Aim` | argon_tas_fake_aim | Apply Fake Aim |

### God Mode

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Enabled** | Toggle | `m_ClArgonTasGodEnabled` | Master switch for TAS god mode abilities. | Включает выдачу способностей в записи. |
| **Never freeze** | Toggle | `m_ClArgonTasGodNeverFreeze` | Godmode: never freeze. | Тишка не мёрзнет. |
| **Refill air jumps** | Toggle | `m_ClArgonTasGodRefillJumps` | Refills air jumps on command. | Возвращает воздушные прыжки. |
| **Jumps (0 = map)** | Slider (0..50 jumps) | `m_ClArgonTasGodJumps` | Custom jumps amount (0 = map default). | Число прыжков у тишки. |
| **Unlimited ammo** | Toggle | `m_ClArgonTasGodUnlimitedAmmo` | Infinite weapon ammunition. | Бесконечные патроны. |
| **Hammer** | Toggle | `m_ClArgonTasGodHammer` | Give hammer weapon. | Выдать или отобрать молоток. |
| **Gun** | Toggle | `m_ClArgonTasGodGun` | Give pistol weapon. | Выдать или отобрать пистолет. |
| **Shotgun** | Toggle | `m_ClArgonTasGodShotgun` | Give shotgun weapon. | Выдать или отобрать шотган. |
| **Grenade** | Toggle | `m_ClArgonTasGodGrenade` | Give grenade weapon. | Выдать или отобрать гранатомёт. |
| **Laser** | Toggle | `m_ClArgonTasGodLaser` | Give laser weapon. | Выдать или отобрать лазер. |
| **Ninja** | Toggle | `m_ClArgonTasGodNinja` | Give ninja weapon. | Выдать или отобрать ниндзя. |
| **Super** | Toggle | `m_ClArgonTasGodSuper` | Super flight ability. | Полёт сквозь блоки. |
| **Invincible** | Toggle | `m_ClArgonTasGodInvincible` | Complete invulnerability. | Неуязвимость. |
| **Jetpack** | Toggle | `m_ClArgonTasGodJetpack` | Jetpack gun flight. | Джетпак: выстрел даёт тягу. |
| **Endless hook** | Toggle | `m_ClArgonTasGodEndlessHook` | Endless hook reach/duration. | Бесконечный хук. |
| **Endless jump** | Toggle | `m_ClArgonTasGodEndlessJump` | Endless air jumps. | Бесконечные прыжки. |
| **Solo** | Toggle | `m_ClArgonTasGodSolo` | Solo mode. | Соло: без взаимодействия с другими. |
| **No collision** | Toggle | `m_ClArgonTasGodNoCollision` | Disable tee-to-tee collision. | Без столкновений между тишками. |
| **No hook hit** | Toggle | `m_ClArgonTasGodNoHookHit` | Hook doesn't grab other players. | Хук не цепляет других. |
| **No hammer hit** | Toggle | `m_ClArgonTasGodNoHammerHit` | Hammer hits ignore players. | Молоток не бьёт других. |
| **No grenade hit** | Toggle | `m_ClArgonTasGodNoGrenadeHit` | Grenade explosion doesn't push others. | Граната не толкает других. |
| **No laser hit** | Toggle | `m_ClArgonTasGodNoLaserHit` | Laser hits ignore players. | Лазер не задевает других. |
| **No shotgun hit** | Toggle | `m_ClArgonTasGodNoShotgunHit` | Shotgun pull ignores players. | Шотган не притягивает других. |
| **Telegun gun** | Toggle | `m_ClArgonTasGodTelegunGun` | Teleport to gun shot point. | Телепорт в точку выстрела пистолета. |
| **Telegun grenade** | Toggle | `m_ClArgonTasGodTelegunGrenade` | Teleport to grenade explosion point. | Телепорт в точку взрыва гранаты. |
| **Telegun laser** | Toggle | `m_ClArgonTasGodTelegunLaser` | Teleport to laser hit point. | Телепорт в точку попадания лазера. |
| **Deep freeze** | Toggle | `m_ClArgonTasGodDeepFreeze` | Deep freeze state. | Глубокая заморозка. |
| **Live freeze** | Toggle | `m_ClArgonTasGodLiveFreeze` | Live freeze state. | Лайв-фриз: движение заблокировано. |
| **&s_BtnApplyGod** | Button | `btn:Apply God Mode` | argon_tas_god | Apply Cheats |

## 6. Info / Инфо, Discord RPC и списки (6)

### Discord Rich Presence (RPC)

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **Discord Application ID** | Edit | `m_BcDiscordAppId` | Discord Developer Portal Application Client ID. | ID приложения Discord для отображения статуса. |
| **Discord Asset Image Key** | Edit | `m_BcDiscordImage` | Asset key name of the large image in Discord Rich Presence. | Ключ картинки логотипа в Discord RPC. |

### Unified War & Teams System

| Feature | Type / Range | Key / Cvar | English | Русский |
|---|---|---|---|---|
| **&s_BtnShowWarList** | Button | `btn:War Enemies List` | war_list | Show War List |
| **&s_BtnClearWarList** | Button | `btn:Clear All Enemies` | unwar all | Clear War List |
| **&s_BtnShowTeamList** | Button | `btn:Teammates List` | teamlist | Show Team List |
| **&s_BtnClearTeamList** | Button | `btn:Clear All Teammates` | unteam all | Clear Team List |

## Chat Commands / Команды в чате

Prefix with `!`, `/`, or `.` / Префикс: `!`, `/` или `.`:

| Command | English | Русский |
|---|---|---|
| `!wb left` / `!lwb` | Set DDNet-AI mode to **Left WB** (`2`) | Режим бота: **левое ВБ** (`2`) |
| `!wb right` / `!rwb` | Set DDNet-AI mode to **Right WB** (`3`) | Режим бота: **правое ВБ** (`3`) |
| `!wb auto` | Set DDNet-AI mode to **Auto WB** (`4`) | Режим бота: **авто ВБ** (`4`) |
| `!wb off` / `!wb map` / `!wb all` / `!roam` / `!fullmap` | Set DDNet-AI mode to **Full Map Fight** (`1`) | Режим бота: **бой по всей карте** (`1`) |
| `!guard` / `!bodyguard` | Set DDNet-AI mode to **Bodyguard** (`0`) | Режим бота: **телохранитель** (`0`) |
| `!ai [main\|dummy\|3\|bot3] <cmd>` | Send a command to active `ddnet-ai` slot(s) (`where`, `stats`, `mode`, `target`, `goto`, `stop`, `wb`, `war`, `friend`, `ignore`, `clanWar`, `clanFriend`, `help`) | Отправить команду активным ботам `ddnet-ai` (по умолчанию `where`) |

## Extra F1 Console Commands / Доп. команды консоли F1

| Command | English | Русский |
|---|---|---|
| `argon_optimize` | Apply competitive high-FPS preset | Применить пресет макс. FPS и плавности |
| `war <name>` | Add/manage player in War list | Добавить игрока в War лист |
| `argon_dummy_slot [1-4]` / `argon_cycle_dummy` | Switch / cycle dummy profile slot | Переключить / прокрутить слот профиля дамми (1–4) |
| `argon_launch_dummy [slot]` | Launch extra dummy client connecting to current server | Запустить дополнительный клиент дамми на текущий сервер |
| `argon_opponents` / `argon_clear_opponents` | List / clear profiled opponent stats | Показать / очистить профили соперников |
| `argon_block_learning_info` / `argon_clear_block_learning` | Show / clear learned block throw patterns | Показать / очистить изученные броски блока |
| `argon_danger_info` / `argon_clear_danger_zones` | Show / clear learned danger zones | Показать / очистить опасные зоны |
| `argon_prune_garbage` | Prune low-efficiency learned maneuvers | Удалить неэффективные изученные манёвры |
