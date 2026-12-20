# تحقق توصيات NexusAI Research Stack

تاريخ التحقق: 2026-12-15. هذا المستند يسجل سلوك البحث والجلب الذي راجعناه واختبرناه في Nexus AI، وحدود الاختبارات التي أجريت في Sandbox.

تم الحفاظ على محرك C ووظائف البحث القائمة. أضيفت أداة `browser_open` التي تستدعي Selenium مباشرة عندما يطلب المستخدم فتح موقع، مع إبقاء مسار الاحتياط التلقائي للصفحات القصيرة اختيارياً. يستخدم المتصفح proxy يفحص وجهات DNS ويثبت عنوان الاتصال.

## ما كان موجوداً قبل التعديل

كان `AIP_SEARXNG_URL` يضيف محول SearXNG قبل المحولات المهيأة. عند الفشل أو غياب مفتاح Brave، ينتقل البحث للمحولات المفعّلة التالية. إزالة التكرار والترتيب بحسب الصلة بالاستعلام كانا موجودين أيضاً.

أضيف `AIP_RUSTXNG_URL` كخيار مفضل لمحرك RustXNG المحلي. عند وجوده يسبق `AIP_SEARXNG_URL`، ويستخدم محولاً مستقلاً باسم `rustxng` مع نفس عقد SearXNG JSON؛ عند غيابه يبقى متغير SearXNG القديم مدعوماً.

كانت أداة `fetch_url` ترفض التحويلات، لكن جلب مقتطفات نتائج البحث كان يتبعها. كما كان فحص SSRF يجري DNS قبل الاتصال دون تثبيت العنوان الذي تم التحقق منه. لم يكن هناك تصنيف منظم لصفحات التحدي أو قياس لنتائج الجلب.

## التغييرات المنفذة

| المجال | التنفيذ |
|---|---|
| حماية SSRF | أضيف `public_only` إلى طلب HTTP. تتحقق الحماية من كل عناوين DNS، وترفض العناوين الخاصة والمحلية والمحجوزة وبيانات الاعتماد المضمنة. ثم تثبت عنواناً عاماً عبر `CURLOPT_RESOLVE`، وتعطل التحويلات والـ proxy. |
| مزودو النماذج | بقيت طلبات المزودين على المسار المعتاد دون قيد `public_only`، بما في ذلك عناوين Ollama المحلية. اختبار HTTP محلي يتحقق من بقاء الاتصال المحلي، وأن تفعيل الحماية يرفض loopback. |
| جلب الصفحات | تستخدم أداة `fetch_url` ومقتطفات البحث طبقة `page_fetch` نفسها. تصنف الطبقة 3xx و403 و429 و503 وأخطاء HTTP الأخرى والمهلات والإلغاء. وتكشف مؤشرات صفحات التحدي وHTML الذي يحتوي أقل من 300 حرف مقروء. |
| Cache | الصفحات العامة النظيفة الناجحة تبقى 5 دقائق في ذاكرة محدودة: 24 صفحة كحد أقصى، و512 KiB لكل صفحة، و4 MiB إجمالاً. لا تخزن الطبقة أخطاء HTTP أو التحويلات أو صفحات التحدي أو HTML القصير. |
| القياس | أضيفت عدادات نجاح وفشل الجلب وضربات الذاكرة المؤقتة والتحديات والتحويلات وأخطاء HTTP والمهلات والصفحات القصيرة. تظهر في قسم «قياسات جلب الصفحات» داخل إعدادات المحرك. |
| التصفح المباشر | توسعت أداة `browser_open` إلى عقد متعدد الأفعال (`open/read/click/fill/select/submit/screenshot/close`). تبدأ جلسة Chromium/Selenium مؤقتة مرتبطة بالمهمة وتحافظ عليها بين الاستدعاءات، دون استدعاء `web_search`. النقر والتعبئة والاختيار والإرسال تصنف أفعالاً خارجية وتتطلب موافقة صريحة. |
| Selenium الاختياري | عند `AIP_SELENIUM_FALLBACK=1` فقط، تستدعي طبقة `page_fetch` Selenium لصفحة HTTP 200 قصيرة. تحفظ النتيجة الناجحة في الذاكرة المؤقتة وتعرض عدادات المحاولات والنجاح والفشل. |

يستند تثبيت DNS ومنع تجاوز السياسة إلى توصية OWASP باستخدام عنوان جرى التحقق منه وقت الاتصال. توثيق libcurl يحدد تنسيق `CURLOPT_RESOLVE` المستخدم لتثبيت اسم النطاق على عنوان IP. [6] [7]

## إعداد SearXNG حسب التوثيق الرسمي

يطلب المحول المسار `/search?q=...&format=json`. توثيق SearXNG يذكر أن JSON تنسيق مدعوم، بينما قائمة التنسيقات الافتراضية تتضمن HTML فقط. لذلك يجب إضافة `json` إلى `search.formats`. [1] [2]

يقبل إعداد الخادم عنوان الربط `127.0.0.1` والمنفذ `8888` ومفتاح `server.secret_key`. يمكن استخدام `use_default_settings: true` لتعديل المطلوب فقط. يتطلب limiter قاعدة Valkey؛ وتعطيله مناسب فقط لمثيل خاص مربوط على loopback. [3] [4] [5]

مثال `research-policy.example.json` يتضمن RustXNG على `localhost:29483` وSearXNG على `localhost:8888`، وكلاهما معطّل افتراضياً. شغّل RustXNG ثم مرر `AIP_RUSTXNG_URL=http://127.0.0.1:29483` إلى عملية Nexus AI؛ وجود عنوان المتغير يضيف المحول ويمكّنه تلقائياً. اختبارات النظام تستخدم محاكياً لعقد RustXNG وتتحقق من اختيار `rustxng` وتخزين المصادر، بينما اختبار الهاتف الفعلي يتم بعد تشغيل الخدمتين على Termux. عند غياب المحول أو فشله، يجرّب Nexus AI محولات البحث المفعّلة الأخرى.

HTTP 403 يعني أن الخادم رفض الطلب، لكنه لا يحدد وحده سبب الرفض. تحقّق من تفعيل `json`، وقواعد الوصول ومحدد المعدل وسجلات SearXNG. HTTP 404 يرجّح أن عنوان المتغير ليس عنوان الأساس أو أن مسار `/search` غير متاح. استجابة HTML أو JSON بلا مصفوفة `results` تشير إلى صيغة أو مسار غير متوافق. يضم سجل البحث الآن سبب كل محول فاشل بدلاً من عرض الخطأ الأخير فقط.

أكد سجل المستخدم أن RustXNG يعمل على Termux/aarch64، وأن `/healthz` و`/search?format=json` يعيدان استجابات صحيحة. كما أن DuckDuckGo أعاد HTTP 202 في بعض الاختبارات، وهو تحدٍّ للطلب الآلي وعطل منفصل عن RustXNG. اختبارات Sandbox الوهمية تغطي 403 واستجابة HTML بدلاً من JSON، وتتحقق من مسار `AIP_RUSTXNG_URL`.

لم أضف وصفة تثبيت SearXNG على Termux. دليل التثبيت الرسمي يعرض خطوات Debian/Ubuntu ولا يؤكد البناء الأصلي على Termux؛ لذلك يوثق المشروع الإعداد والربط ولا يدعي توافق التثبيت. [14]

## فتح صفحة مباشرة عبر Selenium

عندما يطلب المستخدم فتح موقع أو تصفحه ولا يريد البحث، يختار النموذج `browser_open` ويقدم URL عاماً، مثل `https://www.binance.com`. يفتح المحرك URL مباشرة عبر Chromium/Selenium ويعيد نص الصفحة بعد تنفيذ JavaScript؛ لا يرسل طلباً إلى SearXNG أو Brave أو DuckDuckGo. يحتاج هذا المسار إلى تفعيل الأدوات في المهمة وتثبيت Python Selenium وChromium وChromeDriver المتوافقين في بيئة المحرك. لا يحتاج `AIP_SELENIUM_FALLBACK=1`.

العقد الحالي يستخدم محددات CSS محدودة للأفعال التفاعلية، ويعيد HTML المصيّر بعد كل أمر (أو بيانات لقطة الشاشة). لا يخزن كلمات المرور أو ملفات الارتباط خارج عمر الجلسة، وتُغلق الجلسة بأمر `close` أو عند انتهاء العامل. لا يجوز استخدامه لتسجيل الدخول أو الدفع أو النشر العام أو تغيير سجلات الحساب دون تفويض صريح ومراجعة الموافقة. للوصول إلى URL غير معروف، استخدم `web_search` أولاً أو اطلب الرابط من المستخدم.

## Selenium الاحتياطي لصفحات JavaScript

الاحتياط التلقائي مطفأ افتراضياً. لتفعيله على Termux شغّل المحرك مع `AIP_SELENIUM_FALLBACK=1`. يحاول فقط إذا أعاد جلب HTTP الأولي حالة 200 وصفحة HTML قصيرة. لا يعمل بعد أخطاء الشبكة أو انتهاء المهلة أو التحويلات أو رموز 403 و429 و503 أو صفحات CAPTCHA والتحدي. عبارة `enable JavaScript` وحدها تصنف الصفحة قصيرة، كي تسمح بالرجوع. هذا المتغير لا يعطل أداة `browser_open` المباشرة.

يشغّل العامل Python نسخة headless مؤقتة من Chromium عبر Selenium. في جلسة `browser_open` التفاعلية، إذا أعادت الصفحة HTML فارغاً أو مؤشرات تحدي WAF/CAPTCHA، وكان `DISPLAY` متاحاً من Termux:X11، يعيد العامل تشغيل Chromium بوضع مرئي ويحافظ على الكوكيز المتاحة ثم ينتظر إكمال المستخدم للتحقق لمدة 180 ثانية افتراضياً. يمكن ضبط المهلة عبر `AIP_BROWSER_CHALLENGE_TIMEOUT` أو تعطيل المسار عبر `AIP_TERMUX_X11=0`. لا تُؤتمت CAPTCHA ولا تُرسل بيانات اعتماد. يسمح المحرك بتصيير واحد في الوقت نفسه لتقليل ضغط الذاكرة على الهاتف. يأخذ مسار المتصفح وChromeDriver من `PATH`، مع دعم `AIP_CHROMIUM_BINARY` و`AIP_CHROMEDRIVER_BINARY` للمسارات المخصصة. يفحص تطابق الإصدار الرئيسي للمتصفح والسائق قبل التشغيل. يعتمد إعداد الخيارات ووسيط التنفيذ على واجهات Selenium وChromeDriver الرسمية. [16] [17]

يمرر Chromium اتصالات الويب عبر proxy محلي. يفحص الـ proxy كل نتائج DNS ويرفض الوجهة إذا احتوت عنواناً خاصاً أو محلياً، ثم يتصل بعناوين IP التي فُحصت مباشرةً. يسمح HTTP على المنفذ 80 وHTTPS على 443 فقط، ويمنع CONNECT على المنافذ الأخرى. أزيل تجاوز Chrome الضمني لـ loopback باستخدام `--proxy-bypass-list=<-loopback>`، كما يوضح توثيق Chromium. [15]

لا يتجاوز NexusAI CAPTCHA ولا يؤتمتها. عند توفر Termux:X11 ينتقل `browser_open` إلى نافذة مرئية وينتظر تدخل المستخدم اليدوي؛ وعند غياب `DISPLAY` يعيد خطأً واضحاً يطلب تشغيل Termux:X11. يبقى مسار `fetch_url` الاحتياطي headless ولا ينتظر تدخلاً بشرياً. [8]

أكد اختبار المستخدم المستقل على Termux توفر Python 3.14.10 وSelenium 4.55.0 وChromium وChromeDriver 159.0.8154.58، وأن التنقل وتنفيذ JavaScript والتقاط لقطة نجحت. هذا يثبت عمل الأدوات المستقلة، وليس تشغيل Selenium المدمج في Nexus AI. لا يحتوي Sandbox على Chromium أو ChromeDriver؛ شُغّل عامل التصفح عليه وتوقف برسالة واضحة قبل بدء المتصفح. لم يُنفذ تدفق المتصفح المدمج على جهاز Termux.

## الاختبارات المنفذة

- اكتمل بناء المحرك. نجحت اختبارات C التسعة وفيها 164 تحققاً.
- نجحت اختبارات Selenium proxy السبعة، بما فيها منع DNS المختلط وHTTP/HTTPS إلى loopback والمنافذ غير المسموحة.
- نجحت حالات النظام العشرون بمحاكيات للمزوّدين وSearXNG. وتشمل 403 وHTML غير الصالح كـ JSON.
- نجحت خطوات Playwright الست عشرة على Chromium بمقاس 390×844، ومنها إعداد الموافقات وتنزيل JSON. حُفظت 21 لقطة نهائية، وتحقق أن أبعادها جميعاً 390×844.
- اختُبرت رسالة غياب Chromium وChromeDriver من عامل Selenium. لم يبدأ المتصفح لغياب التبعيات، ولم يُختبر تشغيل المتصفح المدمج على Termux؛ اختبار المستخدم السابق يثبت توفر التبعيات وتشغيلها منفصلة فقط.
- نجح بناء عقد الجلسة التفاعلية، واختبارات تصنيف الأفعال ومتطلبات `selector`، واختبارات Python السبعة لحماية SSRF. لم يُنفذ اختبار متصفح حي داخل Sandbox لعدم توفر Chromium وChromeDriver؛ يلزم اختبار تسلسل `open → read/click/fill/select → close` على Termux المجهز بالتبعيات.
- لم يُشغّل مثيل SearXNG حقيقي في هذه الجولة.

## المراجع

[1]: https://docs.searxng.org/dev/search_api.html "SearXNG Search API"
[2]: https://docs.searxng.org/admin/settings/settings_search.html "SearXNG search settings"
[3]: https://docs.searxng.org/admin/settings/settings_server.html "SearXNG server settings"
[4]: https://docs.searxng.org/admin/settings/settings.html "SearXNG settings file"
[5]: https://docs.searxng.org/admin/searx.limiter.html "SearXNG limiter"
[6]: https://cheatsheetseries.owasp.org/cheatsheets/Server_Side_Request_Forgery_Prevention_Cheat_Sheet.html "OWASP SSRF Prevention Cheat Sheet"
[7]: https://curl.se/libcurl/c/CURLOPT_RESOLVE.html "libcurl CURLOPT_RESOLVE"
[8]: https://www.selenium.dev/documentation/test_practices/discouraged/captchas/ "Selenium CAPTCHA practices"
[9]: https://www.selenium.dev/documentation/webdriver/waits/ "Selenium waits"
[10]: https://github.com/termux/termux-x11 "Termux X11 project"
[11]: https://developer.chrome.com/docs/chromedriver/get-started/android "ChromeDriver on Android"
[12]: https://github.com/termux/termux-app "Termux Android application"
[13]: https://support.google.com/websearch/answer/86640?hl=en "Google unusual traffic guidance"
[14]: https://docs.searxng.org/admin/installation-searxng.html "SearXNG installation guide"
[15]: https://chromium.googlesource.com/chromium/src/+/HEAD/net/docs/proxy.md "Chromium proxy settings and implicit bypass rules"
[16]: https://www.selenium.dev/documentation/webdriver/drivers/options/ "Selenium WebDriver browser options"
[17]: https://developer.chrome.com/docs/chromedriver/capabilities "ChromeDriver capabilities and ChromeOptions"
