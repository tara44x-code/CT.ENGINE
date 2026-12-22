<p align="center"><img src="docs/logo.png" width="220" alt="CT.ENGINE logo"></p>

<h1 align="center">CT.ENGINE</h1>

<p align="center"><b>المطور: مهند سات لنك</b><br>
<a href="https://github.com/tara44x-code/CT.ENGINE">github.com/tara44x-code/CT.ENGINE</a></p>

<div dir="rtl">

برنامج تفعيلات لألعاب الحاسبة **الأوفلاين**، يشتغل على ويندوز وداخل **Winlator** و**GameHub** على الأندرويد.
تستدعي ملف **CT** (جدول Cheat Engine)، وتشغّل التفعيلات وتطفيها من نافذة صغيرة بحجم موبايل، أو من **دائرة عائمة** فوق اللعبة.

## يشتغل على Winlator

<p align="center"><img src="docs/winlator-dmc-infinite-health.jpg" width="720" alt="DmC Devil May Cry على Winlator ويه الدم اللانهائي"></p>
<p align="center"><b>DmC: Devil May Cry</b> على موبايل أندرويد بـ <b>Winlator</b>، والدم اللانهائي مفعّل من CT.ENGINE عن طريق تراينر FLiNG.</p>

## الشاشات

صور حقيقية من ويندوز، تتحدث تلقائياً ويه كل تحديث:

<p align="center">
<img src="https://raw.githubusercontent.com/tara44x-code/CT.ENGINE/screenshots/1-cheats.png" width="240" alt="التفعيلات">
<img src="https://raw.githubusercontent.com/tara44x-code/CT.ENGINE/screenshots/4-scanner.png" width="240" alt="بحث الذاكرة">
<img src="https://raw.githubusercontent.com/tara44x-code/CT.ENGINE/screenshots/5-settings.png" width="240" alt="الإعدادات">
<img src="https://raw.githubusercontent.com/tara44x-code/CT.ENGINE/screenshots/7-bubble.png" width="60" alt="الدائرة العائمة">
</p>

## التحميل

**[⬇ تحميل CT.ENGINE.exe](https://github.com/tara44x-code/CT.ENGINE/releases/latest/download/CT.ENGINE.exe)**: ملف واحد، ما يحتاج تنصيب ولا فك ضغط. هذا الرابط ينزّل دائماً آخر إصدار.

وإذا تريد تجرب البرنامج قبل الألعاب الحقيقية، بصفحة [Releases](https://github.com/tara44x-code/CT.ENGINE/releases/latest) اكو ملف `CT.ENGINE-with-TestGame.zip`. بداخله:

| الملف | شنو هو |
|---|---|
| `CT.ENGINE.exe` | البرنامج |
| `TestGame.exe` | لعبة تجريبية صغيرة |
| `TestGame.CT` | جدول التفعيلات الخاص باللعبة التجريبية |

## طريقة الاستخدام

1. شغّل اللعبة أولاً، بعدها شغّل `CT.ENGINE.exe`.
2. اضغط **اختيار** واختار ملف اللعبة (exe). إذا الـ CT فيه اسم اللعبة، يتصل البرنامج بيها تلقائياً.
3. اضغط **استدعاء CT** واختار ملف الجدول.
4. فعّل أو طفّي أي تفعيل من الزر جنبه. اضغط على اسم التفعيل حتى تغيّر قيمته.
5. اضغط زر **—** فوق: النافذة تتصغر لدائرة عائمة فوق اللعبة، والأيقونة تبقى جنب الساعة. اضغط الدائرة ترجع اللوحة، واسحبها تحركها.

### الاختصارات (تختارها إنت)

- **زر فتح وإغلاق اللوحة:** من الإعدادات، اضغط على الزر واضغط أي زر تريده: حرف، أو رقم، أو F، ويه Ctrl أو Alt أو Shift إذا تريد. الافتراضي `Insert`.
- **زر لكل تفعيل:** اضغط على المربع الصغير جنب التفعيل، وبعدها اضغط الزر اللي تريده. `Backspace` يحذف الاختصار و`Esc` يلغي.
- البرنامج يحفظ اختصاراتك لكل ملف CT.
- الافتراضي لأول 12 تفعيل `Ctrl+F1` إلى `Ctrl+F12`، وتكدر تغيّرهن كلهن.

### داخل Winlator أو GameHub

1. انسخ ملفات البرنامج لأي مجلد داخل الحاوية (مثل `D:`).
2. شغّل اللعبة، وبعدها شغّل `CT.ENGINE.exe` من نفس الحاوية.
3. بقائمة **اختيار** اختار ملف اللعبة، مو `wine` ولا `explorer.exe`.
4. اختار زر فتح اللوحة وأزرار التفعيلات من الحروف والأرقام، واربطها بأزرار التحكم اللي على الشاشة بـ Winlator.

داخل Winlator البرنامج يرسم بـ **OpenGL** تلقائياً، ويطفّي أيقونة الساعة لأن الأندرويد ما بيه شريط ساعة.

**إذا ما انفتح:** افتح ملف `CT.ENGINE.log` اللي جنب البرنامج وأرسله. بيه كل خطوة صارت وقت التشغيل ووين وقف.

جرّب أول شي `TestGame.exe` ويه `TestGame.CT`: إذا الصحة تثبت على 100 والفلوس تصير 999999، فالبرنامج يشتغل على جهازك.

## أجهزة الألعاب المحمولة: Steam Deck وROG Ally

ترينرات FLiNG وأغلب الترينرات تحتاج أزرار **Numpad**، وهالأجهزة ما بيها كيبورد. CT.ENGINE يضغط أزرار الترينر بدالك، **بدون كيبورد خارجي**:

- زر **«ضغط»** لكل تفعيل، باللوحة أو باللوحة الصغيرة اللي تطلع من **الدائرة العائمة** فوق اللعبة، وتشتغل باللمس.
- **التفعيل التلقائي**: تختار التفعيلات مرة وحدة، والبرنامج يفعّلها لحاله بعد ما تبدي اللعبة.
- يشغّل الترينر ويه اللعبة، ويحفظ قائمة الأزرار وأسماءها لكل لعبة.
- يعرف شنو شغال وشنو مطفي، ويكتب كل شي بملف `CT error.txt` لحاله.

**ROG Ally (ويندوز):** شغّل `CT.ENGINE.exe` مباشرة ويه اللعبة.

**Steam Deck (Proton):** لازم البرنامج يشتغل **بنفس Proton prefix مال اللعبة** حتى يشوفها. السكربت `ct-engine.sh` يسويها بأمر واحد (شوف قسم لينكس تحت).

> البرنامج مجرّب لحد هسه على ويندوز وWinlator وGameNative. على Steam Deck وROG Ally بعده ما تجرّب. إذا جربته دز ملف `CT error.txt`.

## لينكس (Steam/Proton، Steam Deck، Lutris، Heroic)

الألعاب والترينرات بلينكس برامج ويندوز تشتغل عن طريق Wine/Proton. فـ CT.ENGINE لازم يشتغل **بنفس بيئة اللعبة (prefix)** حتى يشوفها ويضغط أزرار الترينر، مثل Winlator بالأندرويد بالضبط. السكربت `ct-engine.sh` (ينزل ويه كل إصدار) يسويها:

```bash
bash ct-engine.sh --list                 # ألعاب ستيم اللي إلها Proton prefix، ويه أرقامها
bash ct-engine.sh 570940                 # يشغّل CT.ENGINE داخل prefix لعبة ستيم بهذا الرقم
bash ct-engine.sh --prefix ~/Games/foo   # أي prefix ثاني (Lutris، Heroic، Bottles، Wine)
```

- حط `CT.ENGINE.exe` جنب السكربت، أو استخدم `--exe المسار`.
- إذا `protontricks` منصّب يستخدمه، وإلا يلگه Proton اللعبة بنفسه.
- على لينكس الحاسوب ما يحتاج «إنعاش كود اللعبة» ولا «التراينر بدون صوت» (هذني لـ Box64 بالأندرويد)، فيكونن مطفيات افتراضياً.

> السكربت مجرّب على تركيبة ستيم وهمية. CT.ENGINE نفسه مجرّب تحت Wine على الأندرويد (Winlator وGameNative)، وبعده ما تجرّب على لينكس حاسوب ولا Steam Deck. إذا جربته دز ملف `CT error.txt`.

## الميزات

- استدعاء ملفات CT: العناوين الثابتة، و`game.exe+offset`، والمؤشرات المتسلسلة (Pointers)، والمجموعات.
- تثبيت القيم وتعديلها: 1 و2 و4 و8 بايت، وFloat، وDouble.
- **بحث الذاكرة**: بحث جديد، وبعده بحث تالي (نفس القيمة، زادت، نقصت، تغيّرت، ما تغيّرت)، وزر + يضيف النتيجة لقائمة التفعيلات.
- دائرة عائمة فوق الألعاب ما تسحب التركيز من اللعبة، ويطلع عليها عدد التفعيلات الشغالة.
- أيقونة جنب الساعة بيها قائمة (ويندوز)، وتكدر تطفيها من الإعدادات. الضغط المطول أو الزر اليمين على الدائرة يفتح نفس القائمة.
- **استرجاع:** يطفّي كل التفعيلات ويرجّع القيم الأصلية بضغطة وحدة.
- **تصدير:** يحفظ تفعيلاتك وقيمها والعناوين اللي لكيتها بالبحث كملف CT تشاركه.
- طريقة الرسم: تلقائي، أو DirectX 11، أو OpenGL.
- 4 ثيمات نيون، وحجم وشفافية الدائرة، وعربي وإنجليزي، والتشغيل مع ويندوز، والإشعارات.
- التحديث: يفحص آخر إصدار هنا على GitHub.
- يتذكر آخر لعبة وآخر ملف CT لكل لعبة ويحملهم تلقائياً.

## حدود الإصدار الحالي

- **سكربتات Auto Assembler** الموجودة ببعض ملفات CT تطلع بالقائمة بس ما تشتغل بعد. الجداول اللي بيها عناوين ومؤشرات تشتغل كاملة.
- البرنامج للألعاب **الأوفلاين** فقط. ألعاب الأونلاين بيها حماية ضد الغش وتحظر الحساب.

## البناء من المصدر

يحتاج Visual Studio 2022 وCMake:

```
cmake -S . -B build -A x64
cmake --build build --config Release
```

كل تحديث يُرفع هنا يُبنى ويُفحص تلقائياً على ويندوز (GitHub Actions): اختبارات الوحدات، وبعدها اختبار كامل على `TestGame.exe` (الاتصال، والقراءة، والكتابة، والتثبيت، والمؤشرات، وبحث الذاكرة)، وصور لكل شاشة.

</div>

---

### English

**CT.ENGINE** loads Cheat Engine tables (`.CT`) and lets you toggle them from a phone-sized panel or a floating bubble over **offline** PC games, on Windows and inside Winlator / GameHub on Android. Developer: **مهند سات لنك** · Project: https://github.com/tara44x-code/CT.ENGINE

Supported now: static and `module+offset` addresses, pointer chains, groups, value types Byte/2/4/8 bytes/Float/Double, freezing and editing, a memory scanner, hotkeys (`Insert`, `Ctrl+F1..F12`), tray icon, themes, Arabic/English UI and update checks. Auto Assembler scripts are listed but not executed yet.

**Handheld PCs (Steam Deck, ROG Ally):** most trainers (FLiNG and others) expect **Numpad** keys, and these devices have no keyboard. CT.ENGINE presses the trainer's keys for you, with **no external keyboard**: a touch **Press** button for each option (in the panel or the mini panel from the floating bubble), **auto presses** after the game starts, the trainer started with the game, and your key list saved per game. ROG Ally (Windows): run `CT.ENGINE.exe` next to the game. Steam Deck (Proton): run it **inside the game's Proton prefix** so it can see the game, with `ct-engine.sh` (below).

**Linux (Steam/Proton, Steam Deck, Lutris, Heroic):** games and trainers are Windows programs under Wine/Proton, so CT.ENGINE has to run in the game's own prefix. `ct-engine.sh` (shipped with every release) does it: `bash ct-engine.sh --list`, `bash ct-engine.sh <Steam App ID>`, or `bash ct-engine.sh --prefix <path>`. It uses protontricks when installed, otherwise finds the game's Proton itself. The code refresh and trainer mute (needed for Box64 on Android) default to off on a Linux PC. The script is tested against a mock Steam layout; CT.ENGINE itself is tested under Wine on Android, not yet on a Linux PC or Steam Deck. Tested so far on Windows, Winlator and GameNative; not yet on Steam Deck or ROG Ally.

Third-party: [Dear ImGui](https://github.com/ocornut/imgui) (MIT, `third_party/imgui/LICENSE.txt`), DejaVu Sans fonts (`res/DejaVu-LICENSE.txt`).
