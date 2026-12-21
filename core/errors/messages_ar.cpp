// The Arabic text of every error code (see catalogue.h for the rules). One row per code: code, support number, title, hint.
// Text starts from the old app's friendlyError (src/renderer/lib/errors.js), minus every hint that described old behaviour (".bak"
// files, "defaults restored"): the new storage keeps a last-good copy and never deletes a damaged file.
// Contract of the wording: no digits, no file names or developer words, short sentences an elderly operator can follow, and the last
// resort is always "contact support with the support number".
#include <algorithm>

#include "errors/catalogue.h"

namespace mithnah::errors::detail {

std::vector<Entry> buildEntries() {
    std::vector<Entry> t;
    auto add = [&t](const char* code, int number, const QString& title, const QString& hint) {
        t.push_back(Entry{code, number, title, hint, false});
    };
    // An entry that asks nothing of the person (Entry::needsNoAction, rulings 753, 761-762). The list is deliberate: a tenth is added here on
    // purpose, and the catalogue test names exactly these nine. Their hints tell nobody to call (ruling 779).
    auto addNoAction = [&t](const char* code, int number, const QString& title, const QString& hint) {
        t.push_back(Entry{code, number, title, hint, true});
    };

    // Shared hints.
    // Ruling 838: a hint drawn in the full form does not say «contact the support» itself: the support code and the contact line follow on the same panel.
    const QString contactSupport = QStringLiteral("أعد تشغيل التطبيق.");
    // UX-D11, ruling 812: only a damaged or missing file of the APP (its shipped data: time zones, calendar table, regions, events, content pack) takes this hint; the
    // surface adds the support code and the contact line. The installer leaves %APPDATA%\Mithnah alone (tools/ci/installer_lifecycle.ps1: "user data untouched").
    const QString reinstall = QStringLiteral("ملف من ملفات التطبيق تالف. أعد تثبيت التطبيق بأحدث ملف تثبيت. إعداداتك لا تُمحى.");
    // Ruling 858 point 2 (closes ruling 812's second condition): the four *.read_failed entries (zone 2012, regions 4107, events 5002, autocontent 5011) and
    // legacy_import.city_table are raised when the shipped file could not be OPENED, which is a missing or damaged file only sometimes: a locked file (antivirus, a
    // sharing violation) is the likelier cause. The files are read at a start, so the person has nothing to try again with: restart first, reinstall if it repeats.
    const QString fileBusy = QStringLiteral("قد يكون الملف مشغولاً. أعد تشغيل التطبيق، وإن تكرّر ذلك فأعد تثبيته بأحدث ملف تثبيت. إعداداتك لا تُمحى.");

    // ---- 1xxx storage (core/storage) ----
    add("storage.not_found", 1001, QStringLiteral("تعذّر العثور على ملف أو مجلد بيانات التطبيق"), contactSupport);
    add("storage.transient", 1002, QStringLiteral("الملف مشغول مؤقتاً"),
        QStringLiteral("غالباً برنامج الحماية يفحصه. انتظر دقيقة ثم حاول مرة أخرى."));
    add("storage.no_space", 1003, QStringLiteral("مساحة القرص ممتلئة"),
        QStringLiteral("احذف ملفات قديمة من الجهاز ثم حاول مرة أخرى. إعداداتك المحفوظة لم تتغيّر."));
    add("storage.io", 1004, QStringLiteral("تعذّر قراءة الملف أو كتابته"),
        QStringLiteral("أعد تشغيل الجهاز. لو تكرّرت المشكلة، قد يكون القرص به عطل."));
    add("storage.corrupt", 1005, QStringLiteral("ملف محفوظ تالف ولا توجد نسخة سليمة منه"),
        QStringLiteral("الملف التالف لم يُحذف، ونسخته محفوظة في نفس المجلد."));
    add("storage.read_only", 1006, QStringLiteral("هذا الملف كتبه إصدار أحدث من التطبيق"),
        QStringLiteral("لن يُعدَّل الملف حتى لا تضيع بياناتك. ثبّت أحدث إصدار من التطبيق."));
    add("storage.invalid_payload", 1007, QStringLiteral("تعذّر الحفظ لأن البيانات غير صالحة"),
        QStringLiteral("إعداداتك كما هي. حاول مرة أخرى."));
    add("storage.last_good_stale", 1009, QStringLiteral("النسخة الاحتياطية الثانية من الإعدادات قديمة"),
        QStringLiteral("إعداداتك الحالية محفوظة. أعد تشغيل الجهاز."));
    add("store.write_failed", 1008, QStringLiteral("تعذّر حفظ التعديل"),
        QStringLiteral("حاول مرة أخرى. لو تكرّر، أعد تشغيل التطبيق."));

    // ---- 2xxx time, zones (core/time) ----
    add("time.no_pending_proposal", 2001, QStringLiteral("لا يوجد تصحيح للوقت بانتظار التأكيد"),
        QStringLiteral("اقترح تصحيح الوقت من الجوال مرة أخرى."));
    add("time.proposal_mismatch", 2002, QStringLiteral("حلّ اقتراح أحدث محلّ هذا التصحيح"),
        QStringLiteral("اقترح تصحيح الوقت من الجوال مرة أخرى."));
    add("time.proposal_expired", 2003, QStringLiteral("انتهت صلاحية اقتراح تصحيح الوقت"),
        QStringLiteral("اقترح تصحيح الوقت من الجوال مرة أخرى."));
    add("time.clock_before_build", 2004, QStringLiteral("تاريخ الجهاز أقدم من إصدار التطبيق فلا يمكن تأكيده"),
        QStringLiteral("اضبط الوقت من الجوال أو من ويندوز."));

    const QString zoneTitle = QStringLiteral("بيانات المنطقة الزمنية غير صالحة");
    add("zone.bad_name", 2010, QStringLiteral("اسم المنطقة الزمنية غير صالح"), QStringLiteral("اختر مدينتك من القائمة في الإعدادات."));
    add("zone.not_found", 2011, QStringLiteral("المنطقة الزمنية غير معروفة"), QStringLiteral("اختر مدينتك من القائمة في الإعدادات."));
    add("zone.read_failed", 2012, QStringLiteral("تعذّر قراءة بيانات المنطقة الزمنية"), fileBusy);
    add("zone.no_footer", 2013, zoneTitle, reinstall);
    add("zone.invalid_fields", 2014, QStringLiteral("الوقت المُدخل غير صالح"), QStringLiteral("تأكّد من التاريخ والوقت وحاول مرة أخرى."));
    add("zone.wall_unmappable", 2015, QStringLiteral("تعذّر تحديد الوقت المحلي"), contactSupport);

    struct Row {
        const char* code;
        int number;
    };
    const Row tzif[] = {{"tzif.too_large", 2100},        {"tzif.truncated", 2101},       {"tzif.bad_magic", 2102},
                        {"tzif.v1_unsupported", 2103},   {"tzif.bad_version", 2104},     {"tzif.bad_counts", 2105},
                        {"tzif.leap_unsupported", 2106}, {"tzif.time_out_of_range", 2107}, {"tzif.not_ascending", 2108},
                        {"tzif.bad_type_index", 2109},   {"tzif.bad_type", 2110},        {"tzif.bad_abbreviation", 2111},
                        {"tzif.bad_indicator", 2112},    {"tzif.bad_footer", 2113},      {"tzif.trailing_data", 2114}};
    for (const Row& r : tzif) add(r.code, r.number, zoneTitle, reinstall);

    const Row posix[] = {{"posixtz.empty", 2200},        {"posixtz.too_long", 2201}, {"posixtz.bad_name", 2202},
                         {"posixtz.bad_offset", 2203},   {"posixtz.missing_rule", 2204}, {"posixtz.bad_rule", 2205},
                         {"posixtz.trailing_text", 2206}};
    for (const Row& r : posix) add(r.code, r.number, QStringLiteral("قاعدة المنطقة الزمنية غير صالحة"), reinstall);

    // ---- 3xxx Hijri calendar (core/hijri) ----
    add("hijri.invalid_date", 3001, QStringLiteral("التاريخ غير صالح"), QStringLiteral("تأكّد من التاريخ وحاول مرة أخرى."));
    add("hijri.out_of_range", 3002, QStringLiteral("التاريخ خارج المدى الذي يدعمه التقويم الهجري"),
        QStringLiteral("تأكّد من تاريخ الجهاز، وأنه ليس قديماً أو بعيداً جداً."));
    add("hijri.no_such_day", 3003, QStringLiteral("هذا اليوم غير موجود في هذا الشهر الهجري"),
        QStringLiteral("اختر يوماً آخر، فالشهر تسعة وعشرون يوماً."));
    add("hijri.correction_invalid", 3004, QStringLiteral("تصحيح الشهر الهجري الحالي غير صالح"),
        QStringLiteral("اختر «بدون تصحيح» أو «اليوم الهجري أقل بيوم» أو «اليوم الهجري أكثر بيوم»."));
    add("hijri.correction_out_of_range", 3005, QStringLiteral("شهر التصحيح خارج المدى المدعوم"),
        QStringLiteral("اختر شهراً قريباً من التاريخ الحالي."));
    add("hijri.correction_conflict", 3006, QStringLiteral("لا يمكن تطبيق هذا التصحيح على الشهر الهجري الحالي"),
        QStringLiteral("ألغِ التصحيح وحاول مرة أخرى."));
    add("hijri.table_corrupt", 3010, QStringLiteral("جدول التقويم الهجري تالف"), reinstall);
    add("hijri.shipped_out_of_range", 3011, QStringLiteral("بيانات تصحيح التقويم المرفقة مع التطبيق غير صالحة"), reinstall);
    add("hijri.shipped_duplicate", 3012, QStringLiteral("بيانات تصحيح التقويم المرفقة مع التطبيق غير صالحة"), reinstall);
    add("hijri.shipped_implausible", 3013, QStringLiteral("بيانات تصحيح التقويم المرفقة مع التطبيق غير صالحة"), reinstall);
    add("hijri.shipped_conflict", 3014, QStringLiteral("بيانات تصحيح التقويم المرفقة مع التطبيق غير صالحة"), reinstall);

    // ---- 4xxx prayer times, regions (core/prayer) ----
    add("prayer.bad_location", 4001, QStringLiteral("إحداثيات الموقع غير صالحة"),
        QStringLiteral("تأكّد من خط العرض وخط الطول، أو اختر مدينتك من القائمة."));
    add("prayer.bad_method", 4002, QStringLiteral("طريقة حساب أوقات الصلاة غير معروفة"),
        QStringLiteral("اختر طريقة الحساب من قائمة الإعدادات."));
    add("prayer.bad_date", 4003, QStringLiteral("التاريخ خارج المدى الذي تُحسب له أوقات الصلاة"),
        QStringLiteral("تأكّد من تاريخ الجهاز وصحته."));
    add("prayer.polar_latitude", 4004, QStringLiteral("أوقات الصلاة غير متاحة عند هذا الموقع بالطريقة المختارة"),
        QStringLiteral("اختر طريقة حساب مناسبة للمناطق الشمالية من الإعدادات."));
    add("prayer.invalid_result", 4005, QStringLiteral("تعذّر حساب أوقات الصلاة لهذا اليوم"),
        QStringLiteral("قد يكون الموقع في منطقة تغيب فيها علامات الفجر أو العشاء. اختر طريقة حساب مناسبة من الإعدادات."));
    add("prayer.out_of_order", 4006, QStringLiteral("أوقات الصلاة غير متاحة لهذا اليوم في هذا الموقع"),
        QStringLiteral("اختر طريقة حساب مناسبة لموقعك من الإعدادات."));
    // ---- 42xx a pasted position (core/geo, phase 7 ruling 192): said plainly so the helper knows what to copy instead ----
    add("geo.empty", 4201, QStringLiteral("لم يُلصق شيء"),
        QStringLiteral("في تطبيق الخرائط بالجوال اضغط مطوّلاً على موقع المسجد، وانسخ الإحداثيات، ثم ألصقها هنا."));
    add("geo.short_link", 4202, QStringLiteral("هذا رابط مختصر لا يُفتح بدون إنترنت"),
        QStringLiteral("في تطبيق الخرائط اضغط مطوّلاً على موقع المسجد، وانسخ الإحداثيات نفسها بدل الرابط."));
    add("geo.short_plus_code", 4203, QStringLiteral("هذا رمز موقع مختصر ينقصه أوله"),
        QStringLiteral("انسخ الرمز كاملاً: ثمانية أحرف قبل علامة الزائد، أو انسخ الإحداثيات بدلاً منه."));
    add("geo.no_coordinates", 4204, QStringLiteral("لا توجد إحداثيات فيما أُلصق"),
        QStringLiteral("انسخ الإحداثيات أو رابط الموقع من تطبيق الخرائط، أو اختر القرية من القائمة."));
    add("geo.too_long", 4206, QStringLiteral("النص الملصق طويل جداً"),
        QStringLiteral("انسخ الإحداثيات أو رابط الموقع وحده، بلا كلام قبله أو بعده."));
    add("geo.out_of_range", 4205, QStringLiteral("الإحداثيات خارج حدود الأرض"),
        QStringLiteral("قد يكون النسخ ناقصاً أو فيه رقم زائد. انسخ الإحداثيات من جديد."));
    const QString regionsTitle = QStringLiteral("ملف المناطق وطرق الحساب تالف");
    const Row regions[] = {{"regions.json", 4100},   {"regions.schema", 4101},   {"regions.regions", 4102}, {"regions.method", 4103},
                           {"regions.box", 4104},    {"regions.priority", 4105}, {"regions.fallback", 4106}};
    for (const Row& r : regions) add(r.code, r.number, regionsTitle, reinstall);
    // ruling 820: the wall's own startup check names this code when the shipped file cannot be opened (app/wall/wall_data.cpp); 4107 is free in every table of codes
    add("regions.read_failed", 4107, QStringLiteral("تعذّر فتح ملف المناطق وطرق الحساب"), fileBusy);

    // ---- 5xxx events and auto-content (core/events) ----
    const QString eventsTitle = QStringLiteral("ملف المناسبات تالف");
    add("events.json_invalid", 5001, eventsTitle, reinstall);
    add("events.read_failed", 5002, QStringLiteral("تعذّر فتح ملف المناسبات"), fileBusy);
    add("events.field_invalid", 5003, eventsTitle, reinstall);
    add("events.duplicate_id", 5004, eventsTitle, reinstall);
    const QString autoTitle = QStringLiteral("ملف الأدعية التلقائية للمناسبات تالف");
    add("autocontent.json_invalid", 5010, autoTitle, reinstall);
    add("autocontent.read_failed", 5011, QStringLiteral("تعذّر فتح ملف الأدعية التلقائية للمناسبات"), fileBusy);
    add("autocontent.field_invalid", 5012, autoTitle, reinstall);

    // ---- 6xxx config (core/config, work order 3A) ----
    add("config.invalid_value", 6001, QStringLiteral("قيمة غير صالحة في الإعدادات"),
        QStringLiteral("لم يُحفظ التغيير. تأكّد من القيمة وحاول مرة أخرى."));
    add("config.read_only", 6002, QStringLiteral("ملف الإعدادات كتبه إصدار أحدث من التطبيق"),
        QStringLiteral("لن تُحفظ تغييرات حتى لا تضيع بياناتك. ثبّت أحدث إصدار من التطبيق."));
    add("config.unavailable", 6003, QStringLiteral("تعذّرت قراءة ملف الإعدادات"),
        QStringLiteral("لن تُحفظ تغييرات الآن حتى لا تضيع إعداداتك. أعد تشغيل التطبيق."));
    add("config.not_loaded", 6004, QStringLiteral("الإعدادات لم تُحمَّل بعد"), contactSupport);
    add("config.wrong_thread", 6005, QStringLiteral("تعذّر تغيير الإعدادات"), contactSupport);
    add("config.nothing_to_undo", 6006, QStringLiteral("لا يوجد تغيير للتراجع عنه"),
        QStringLiteral("يمكنك التراجع عن آخر التغييرات التي أجريتها فقط."));
    add("config.save_failed", 6007, QStringLiteral("تعذّر حفظ الإعدادات"),
        QStringLiteral("إعداداتك كما هي. تأكّد من وجود مساحة على القرص وحاول مرة أخرى."));
    add("config.migration_failed", 6008, QStringLiteral("تعذّر تحديث ملف الإعدادات إلى الصيغة الجديدة"),
        QStringLiteral("ملفك القديم محفوظ ولم يُحذف."));

    // ---- 7xxx security (core/security, core/session, work order 3B) ----
    add("security.pin_format", 7001, QStringLiteral("الرقم السري غير صالح"),
        QStringLiteral("اكتب أرقاماً فقط، من أربعة إلى ثمانية أرقام."));
    add("security.pin_wrong", 7002, QStringLiteral("الرقم السري غير صحيح"),
        QStringLiteral("تأكّد من الرقم السري وحاول مرة أخرى."));
    add("security.pin_locked", 7003, QStringLiteral("تم تجاوز عدد محاولات إدخال الرقم السري"),
        QStringLiteral("انتظر بضع دقائق ثم حاول مرة أخرى."));
    add("security.pin_not_set", 7004, QStringLiteral("لا يوجد رقم سري لإزالته"), QStringLiteral("لم يُضبط رقم سري أصلاً."));
    add("security.unavailable", 7005, QStringLiteral("تعذّر التحقق من الرقم السري"),
        QStringLiteral("لحماية الإعدادات رُفض الطلب. حاول مرة أخرى، وإن تكرّر ذلك فأعد تشغيل التطبيق."));
    add("security.read_only", 7006, QStringLiteral("ملف الأمان كتبه إصدار أحدث من التطبيق"),
        QStringLiteral("لن يُعدَّل الملف حتى لا تضيع بياناتك. ثبّت أحدث إصدار من التطبيق."));
    add("security.storage", 7007, QStringLiteral("تعذّر حفظ التغيير"),
        QStringLiteral("إعداداتك كما هي. تأكّد من وجود مساحة على القرص وحاول مرة أخرى."));
    add("security.internal", 7008, QStringLiteral("حدث خطأ غير متوقّع في الحماية"), contactSupport);
    add("security.device_limit", 7010, QStringLiteral("وصل عدد الجوالات المقترنة إلى الحد الأقصى"),
        QStringLiteral("ألغِ إقران جوال قديم من «الإعدادات» ثم «متقدّم»، ثم أقرن الجوال من جديد."));
    add("security.device_name", 7011, QStringLiteral("اسم الجوال غير صالح"),
        QStringLiteral("اكتب اسماً قصيراً بحروف عادية."));
    add("security.device_unknown", 7012, QStringLiteral("هذا الجوال غير موجود في القائمة"),
        QStringLiteral("حدّث القائمة وحاول مرة أخرى."));
    add("security.auth_failed", 7013, QStringLiteral("الجوال غير مقترن أو انتهى إقرانه"),
        QStringLiteral("افتح «القائمة» ثم «إقران الجوال»، وأقرن الجوال من جديد."));
    add("security.pin_check_stale", 7014, QStringLiteral("لم يكتمل التحقق. أدخل الرقم السري مرة أخرى"),
        QStringLiteral("تغيّرت حالة الرقم السري أثناء التحقق منه، ولم تُحسب هذه المحاولة."));
    addNoAction("security.pin_check_busy", 7015, QStringLiteral("جارٍ التحقق من الرقم السري. انتظر لحظة"),
        QStringLiteral("يوجد تحقق آخر لم ينتهِ بعد. حاول مرة أخرى بعد ثوانٍ."));

    add("session.invalid", 7020, QStringLiteral("تعذّر حفظ موضع العرض الحالي"),
        QStringLiteral("لن يُستأنف العرض من هذا الموضع بعد إعادة التشغيل. ابدأ العرض من جديد."));

    // ---- 8xxx legacy import and custom content (core/legacy_import, core/content, work order 3C) ----
    const QString legacyHint = QStringLiteral("لم تُستورد الإعدادات القديمة، ولم يُغيَّر الملف القديم. اضبط الإعدادات من جديد.");
    add("legacy_import.too_large", 8001, QStringLiteral("ملف إعدادات التطبيق القديم كبير جداً"), legacyHint);
    add("legacy_import.corrupt", 8002, QStringLiteral("ملف إعدادات التطبيق القديم تالف"), legacyHint);
    add("legacy_import.future_schema", 8003, QStringLiteral("ملف إعدادات التطبيق القديم من إصدار أحدث"), legacyHint);
    add("legacy_import.transient", 8004, QStringLiteral("ملف إعدادات التطبيق القديم مشغول مؤقتاً"),
        QStringLiteral("أعد تشغيل التطبيق بعد دقيقة ليحاول الاستيراد مرة أخرى."));
    add("legacy_import.io", 8005, QStringLiteral("تعذّرت قراءة ملف إعدادات التطبيق القديم"), legacyHint);
    add("legacy_import.city_table", 8006, QStringLiteral("ملف المدن تالف"), fileBusy);
    // Notices: the import worked, but something did not come over unchanged (the wall tells the operator once).
    add("legacy_import.pin_dropped", 8010, QStringLiteral("لم يُنقل الرقم السري القديم"),
        QStringLiteral("اضبط رقماً سرياً جديداً من الإعدادات."));
    add("legacy_import.kiosk_lock_off", 8011, QStringLiteral("أُوقف قفل الشاشة لأن الرقم السري لم يُنقل"),
        QStringLiteral("اضبط رقماً سرياً جديداً من الإعدادات."));
    add("legacy_import.hijri_offset_dropped", 8012, QStringLiteral("لم يُنقل تعديل التقويم الهجري القديم"),
        QStringLiteral("إن كان تاريخ الشهر الحالي غير صحيح فصحّحه من إعدادات التقويم."));
    add("legacy_import.calendar_remapped", 8013, QStringLiteral("استُبدل نوع التقويم الهجري بما يعادله"),
        QStringLiteral("اليوم المعروض كما هو."));
    add("legacy_import.calendar_day_shift", 8014, QStringLiteral("تغيّر حساب التقويم الهجري وقد يظهر اليوم أقل بيوم واحد"),
        QStringLiteral("راجع التاريخ الهجري، وصحّحه من الإعدادات إن لزم."));
    add("legacy_import.location_invalid", 8015, QStringLiteral("موقع المسجد في إعدادات التطبيق القديم غير صالح"),
        QStringLiteral("اختر مدينتك من جديد."));
    add("legacy_import.location_name_replaced", 8016, QStringLiteral("استُبدل اسم الموقع باسم أقرب مدينة"),
        QStringLiteral("يمكنك تغيير الاسم من الإعدادات."));
    add("legacy_import.zone_from_nearest_city", 8017, QStringLiteral("حُدّدت المنطقة الزمنية من أقرب مدينة"),
        QStringLiteral("تأكّد من صحتها في الإعدادات."));
    add("legacy_import.adjustment_reset", 8018, QStringLiteral("أُعيد تعديل وقت صلاة إلى الصفر لأنه خارج الحد المسموح"),
        QStringLiteral("اضبط التعديل من جديد داخل الحد المسموح."));
    add("legacy_import.text_cleaned", 8019, QStringLiteral("أُزيلت رموز غير قابلة للعرض من بعض النصوص"),
        QStringLiteral("راجع نصوصك في الإعدادات."));
    add("legacy_import.text_dropped", 8020, QStringLiteral("لم يبقَ في بعض النصوص ما يمكن عرضه"),
        QStringLiteral("أعد كتابتها من الإعدادات."));
    add("legacy_import.marja_unknown", 8021, QStringLiteral("المرجعية المحفوظة غير معروفة في هذا الإصدار"),
        QStringLiteral("اختر المرجعية من الإعدادات."));
    add("legacy_import.gps_provenance_dropped", 8022, QStringLiteral("لم تُنقل بيانات دقة الموقع القديمة"),
        QStringLiteral("تأكّد من الموقع في الإعدادات."));

    add("content.id_invalid", 8101, QStringLiteral("معرّف المحتوى غير صالح"), contactSupport);
    add("content.title_empty", 8102, QStringLiteral("العنوان فارغ"), QStringLiteral("اكتب عنواناً ثم احفظ."));
    add("content.title_too_long", 8103, QStringLiteral("العنوان طويل جداً"),
        QStringLiteral("اختصر العنوان وحاول مرة أخرى. لم يُقتطع شيء من نصك."));
    add("content.source_too_long", 8104, QStringLiteral("المصدر طويل جداً"),
        QStringLiteral("اختصر المصدر وحاول مرة أخرى. لم يُقتطع شيء من نصك."));
    add("content.body_empty", 8105, QStringLiteral("النص فارغ"), QStringLiteral("اكتب النص ثم احفظ."));
    add("content.body_too_long", 8106, QStringLiteral("النص طويل جداً"),
        QStringLiteral("اختصر النص أو قسّمه إلى أكثر من عنصر. لم يُقتطع شيء من نصك."));
    add("content.tab_full", 8107, QStringLiteral("امتلأت هذه القائمة"),
        QStringLiteral("احذف بعض العناصر القديمة ثم أضف من جديد."));
    add("content.id_exists", 8108, QStringLiteral("يوجد عنصر بنفس المعرّف"), contactSupport);
    add("content.not_found", 8109, QStringLiteral("العنصر غير موجود"), QStringLiteral("ربما حُذف. حدّث القائمة وحاول مرة أخرى."));
    add("content.not_loaded", 8110, QStringLiteral("لم تُحمَّل الأدعية المضافة بعد"),
        QStringLiteral("لم يُحفظ شيء حتى لا تضيع بياناتك. أعد تشغيل التطبيق وحاول مرة أخرى."));
    add("content.import_too_large", 8111, QStringLiteral("ملف الاستيراد كبير جداً"),
        QStringLiteral("اختر ملفاً أصغر، أو قسّم الملف إلى أكثر من ملف."));
    add("content.import_invalid", 8112, QStringLiteral("الملف ليس ملف أدعية صالحاً"),
        QStringLiteral("اختر الملف الذي صدّره التطبيق نفسه."));
    add("content.import_version", 8113, QStringLiteral("هذا الملف من إصدار لا يعرفه التطبيق"),
        QStringLiteral("ثبّت أحدث إصدار من التطبيق ثم حاول مرة أخرى."));
    add("content.item_invalid", 8114, QStringLiteral("في الملف عنصر ناقص أو غير صالح"),
        QStringLiteral("تأكّد أن الملف سليم ولم يُعدَّل باليد."));

    // ---- 82xx shipped library (core/content), 83xx slideshow and rakah tracker ----
    add("content.pack_io", 8201, QStringLiteral("تعذّر فتح مكتبة الأدعية المرفقة"),
        contactSupport);
    add("content.pack_bad_header", 8202, QStringLiteral("مكتبة الأدعية المرفقة تالفة"),
        reinstall);
    add("content.pack_bad_flags", 8203, QStringLiteral("مكتبة الأدعية من إصدار أحدث من التطبيق"),
        QStringLiteral("ثبّت أحدث إصدار من التطبيق ثم حاول مرة أخرى."));
    add("content.pack_bad_index", 8204, QStringLiteral("مكتبة الأدعية المرفقة تالفة"),
        reinstall);
    add("content.pack_bad_record", 8205, QStringLiteral("مكتبة الأدعية المرفقة تالفة"),
        reinstall);
    add("content.pack_not_found", 8206, QStringLiteral("هذا الدعاء غير موجود في المكتبة"),
        QStringLiteral("اختر دعاءً آخر من المكتبة."));
    add("content.pack_bad_deck", 8207, QStringLiteral("نص هذا الدعاء تالف"),
        QStringLiteral("اختر دعاءً آخر الآن. لإصلاحه أعد تثبيت التطبيق بأحدث ملف تثبيت."));
    add("content.deck_bad_json", 8208, QStringLiteral("نص هذا الدعاء تالف"),
        QStringLiteral("اختر دعاءً آخر الآن. لإصلاحه أعد تثبيت التطبيق بأحدث ملف تثبيت."));
    add("content.deck_bad_shape", 8209, QStringLiteral("نص هذا الدعاء ناقص"),
        QStringLiteral("اختر دعاءً آخر الآن. لإصلاحه أعد تثبيت التطبيق بأحدث ملف تثبيت."));
    add("content.library_not_found", 8210, QStringLiteral("هذا العنصر غير موجود في المكتبة"),
        QStringLiteral("ربما حُذف. حدّث القائمة وحاول مرة أخرى."));
    add("content.library_bad_data", 8211, QStringLiteral("بيانات ترتيب المكتبة تالفة"),
        reinstall);
    add("content.tasbih_bad", 8212, QStringLiteral("نص تسبيح الزهراء المرفق تالف"),
        reinstall);
    add("slideshow.bad_deck", 8301, QStringLiteral("تعذّر عرض هذا الدعاء"),
        QStringLiteral("اختر دعاءً آخر من المكتبة."));
    add("slideshow.empty_deck", 8302, QStringLiteral("لا يوجد في هذا الدعاء ما يُعرض"),
        QStringLiteral("اختر دعاءً آخر من المكتبة."));
    add("slideshow.too_many_pages", 8303, QStringLiteral("الدعاء طويل جداً للعرض"),
        QStringLiteral("صغّر حجم الخط، أو قسّم الدعاء إلى أكثر من عنصر."));
    add("tracker.bad_rakahs", 8311, QStringLiteral("عدد الركعات غير صالح"),
        QStringLiteral("اختر الصلاة من القائمة وحاول مرة أخرى."));

    // ---- 9xxx logging and diagnostics ----
    add("log.open_failed", 9001, QStringLiteral("تعذّر حفظ سجل التطبيق"),
        QStringLiteral("التطبيق يعمل بشكل طبيعي، لكن لن تُحفظ سجلات للدعم. تأكّد من وجود مساحة على القرص."));
    add("diagnostics.destination_unavailable", 9010, QStringLiteral("تعذّر الوصول إلى مكان الحفظ"),
        QStringLiteral("تأكّد أن الفلاش موصول بالجهاز وفيه مساحة، ثم حاول مرة أخرى."));
    add("diagnostics.write_failed", 9011, QStringLiteral("تعذّر حفظ ملفات التشخيص"),
        QStringLiteral("تأكّد أن الفلاش فيه مساحة وليس محمياً من الكتابة، ثم حاول مرة أخرى."));

    // ---- 91xx updates (core/update) ----
    add("update.open_failed", 9101, QStringLiteral("تعذّر فتح ملف التحديث"),
        QStringLiteral("أخرج الفلاش ثم ركّبه بعد خمس ثوانٍ."));
    add("update.not_a_package", 9102, QStringLiteral("ملف التحديث تالف أو ناقص"),
        QStringLiteral("اطلب من الدعم ملف تحديث جديداً على الفلاش. التطبيق يعمل كما هو."));
    add("update.too_large", 9103, QStringLiteral("ملف التحديث تالف أو ناقص"),
        QStringLiteral("اطلب من الدعم ملف تحديث جديداً على الفلاش. التطبيق يعمل كما هو."));
    add("update.unsigned", 9104, QStringLiteral("تعذّر التأكّد من مصدر ملف التحديث"),
        QStringLiteral("لم يُثبَّت شيء. خذ ملف التحديث من الدعم فقط. التطبيق يعمل كما هو."));
    add("update.no_trusted_key", 9105, QStringLiteral("هذا التطبيق لا يقبل التحديث"),
        QStringLiteral("ثبّت التطبيق من ملف التثبيت الرسمي."));
    add("update.bad_signature", 9106, QStringLiteral("تعذّر التأكّد من مصدر ملف التحديث"),
        QStringLiteral("لم يُثبَّت شيء. خذ ملف التحديث من الدعم فقط. التطبيق يعمل كما هو."));
    add("update.bad_manifest", 9107, QStringLiteral("ملف التحديث تالف أو ناقص"),
        QStringLiteral("اطلب من الدعم ملف تحديث جديداً على الفلاش. التطبيق يعمل كما هو."));
    add("update.bad_path", 9108, QStringLiteral("ملف التحديث تالف أو ناقص"),
        QStringLiteral("اطلب من الدعم ملف تحديث جديداً على الفلاش. التطبيق يعمل كما هو."));
    add("update.wrong_product", 9109, QStringLiteral("تعذّر التأكّد من مصدر ملف التحديث"),
        QStringLiteral("لم يُثبَّت شيء. خذ ملف التحديث من الدعم فقط. التطبيق يعمل كما هو."));
    addNoAction("update.not_newer", 9110, QStringLiteral("التطبيق محدّث"),
        QStringLiteral("الإصدار الحالي مثل الذي على الفلاش أو أحدث منه. أخرج الفلاش."));
    addNoAction("update.bad_version", 9111, QStringLiteral("هذا التحديث لم ينجح على هذا الجهاز"),
        QStringLiteral("لم يُثبَّت شيء. التطبيق يعمل كما هو. انتظر التحديث القادم."));
    add("update.wrong_base", 9112, QStringLiteral("هذا التحديث لا يناسب الإصدار الحالي"),
        QStringLiteral("اطلب من الدعم ملف التحديث الكامل. التطبيق يعمل كما هو."));
    add("update.package_mismatch", 9113, QStringLiteral("ملف التحديث تالف أو ناقص"),
        QStringLiteral("اطلب من الدعم ملف تحديث جديداً على الفلاش. التطبيق يعمل كما هو."));
    add("update.hash_mismatch", 9114, QStringLiteral("ملف التحديث تالف أو ناقص"),
        QStringLiteral("اطلب من الدعم ملف تحديث جديداً على الفلاش. التطبيق يعمل كما هو."));
    add("update.io", 9115, QStringLiteral("تعذّر تجهيز التحديث"),
        QStringLiteral("تأكّد من وجود مساحة على القرص. التطبيق الحالي يعمل كما هو."));
    addNoAction("update.cancelled", 9116, QStringLiteral("أُلغي التحديث"),
        QStringLiteral("التطبيق الحالي يعمل كما هو. يمكنك التحديث في وقت آخر."));
    add("update.not_confirmed", 9117, QStringLiteral("تغيّر ملف التحديث على الفلاش"),
        QStringLiteral("لم يُثبَّت شيء. أخرج الفلاش ثم ركّبه بعد خمس ثوانٍ."));
    addNoAction("update.bad_feed", 9121, QStringLiteral("تعذّر قراءة معلومات التحديث"),
        QStringLiteral("لا تحتاج إلى فعل شيء. سيحاول التطبيق مرة أخرى لاحقاً من نفسه."));
    addNoAction("update.no_package", 9122, QStringLiteral("لا يوجد تحديث جديد"),
        QStringLiteral("لا تحتاج إلى فعل شيء."));
    addNoAction("update.url_refused", 9123, QStringLiteral("عنوان التحديث غير آمن"),
        QStringLiteral("لا تحتاج إلى فعل شيء. سيحاول التطبيق مرة أخرى لاحقاً من نفسه."));
    addNoAction("update.http_status", 9124, QStringLiteral("خدمة التحديث غير متاحة الآن"),
        QStringLiteral("لا تحتاج إلى فعل شيء. سيحاول التطبيق مرة أخرى لاحقاً من نفسه."));
    add("update.transport", 9125, QStringLiteral("انقطع الاتصال أثناء التحديث"),
        QStringLiteral("تأكّد من اتصال الإنترنت. التطبيق يعمل بدونه، وسيحاول التحديث لاحقاً من نفسه."));
    addNoAction("update.download_mismatch", 9126, QStringLiteral("لم يكتمل تنزيل التحديث بشكل سليم"),
        QStringLiteral("لا تحتاج إلى فعل شيء. سيحاول التطبيق مرة أخرى لاحقاً من نفسه."));
    // 7-INT commit 3 (rulings 65, 89, 133): the same version failed three times in a row; the app stopped trying by itself
    add("update.needs_attention", 9127, QStringLiteral("التحديث يحتاج إلى متابعة"),
        QStringLiteral("فشل تثبيت التحديث ثلاث مرات متتالية فتوقّف التطبيق عن المحاولة. اضغط «افحص الآن» لإعادة المحاولة، أو ثبّت التحديث من فلاش. التطبيق الحالي يعمل كما هو."));

    // 7-INT (ruling 142): the phone's command arrived while an update is armed or the app is exiting
    add("update.restarting", 9128, QStringLiteral("الشاشة تُعيد التشغيل الآن، حاول بعد دقيقة."),
        QStringLiteral("يعود التحكم من الجوال بعد أن تعمل الشاشة من جديد."));

    // The message for a code nobody wrote an entry for. Looked up by the reserved code "unknown".
    add("unknown", 9000, QStringLiteral("حدث خطأ غير متوقّع"),
        QStringLiteral("حاول مرة أخرى. لو تكرّر، أعد تشغيل التطبيق."));

    std::sort(t.begin(), t.end(), [](const Entry& a, const Entry& b) { return a.supportNumber < b.supportNumber; });
    return t;
}

}  // namespace mithnah::errors::detail
