#include "settings/strings_ar.h"

#include <algorithm>

#include "common/count_text.h"
#include "prayer/prayer_names.h"
#include "text/arabic_digits.h"
#include "wall/wall_strings.h"

namespace mithnah::settings {

namespace {

struct Entry {
    Str id;
    const char* utf8;
};

// Order is the enumerator order (the unit test checks every index). Wording follows the old app where the spec quotes it
// (spec-renderer-2.md: labels of the settings table, «كل التغييرات تُحفظ فوراً»); new texts are plain and short for elderly operators.
const Entry kTable[] = {
    {Str::Title, "الإعدادات"},
    {Str::Subtitle, "كل التغييرات تُحفظ فوراً"},
    {Str::TabBasics, "الأساسية"},
    {Str::TabPrayer, "الصلاة"},
    {Str::TabLocation, "الموقع"},
    {Str::TabTime, "الوقت"},
    {Str::TabAdvanced, "متقدّم"},
    {Str::Close, "إغلاق"},
    {Str::Cancel, "إلغاء"},
    {Str::Save, "حفظ"},
    {Str::Back, "رجوع"},
    {Str::Next, "التالي"},
    {Str::Yes, "نعم"},
    {Str::ChooseHere, "اختيار هذا المجلد"},

    {Str::GateTitle, "الإعدادات مُقفلة"},
    {Str::GateText, "أدخل الرقم السري لفتح الإعدادات"},
    {Str::GateHint, "٤ إلى ٨ أرقام"},
    {Str::GateOpen, "فتح"},
    {Str::GateUnavailable, "تعذّر التحقق من الرقم السري الآن"},

    {Str::PinHelpStep1, "١. على جهاز آخر، ركّب فلاشاً وأنشئ فيه مجلداً جديداً، واكتب اسمه بالإنجليزية كما هنا:"},
    {Str::PinHelpStep2, "٢. ركّب الفلاش في هذا الجهاز، وانتظر سؤال «إزالة الرقم السري»، ثم اختر «نعم»."},
    {Str::PinHelpKept, "تبقى الإعدادات والجوالات المقترنة كما هي."},
    {Str::PinHelpNoWait, "لا يلزم أن تنتظر انتهاء المهلة."},
    {Str::PinHelpUnreadable, "تعذّرت قراءة ملف الأمان. ارجع وحاول مرة أخرى أولاً. فإن لم ينفع، فهذه الخطوات تزيل الرقم السري وإقران كل الجوالات."},
    {Str::PinHelpNewer, "ملف الأمان كتبه إصدار أحدث من التطبيق. ثبّت أحدث إصدار أولاً. هذه الخطوات تزيل الرقم السري وإقران كل الجوالات."},
    {Str::PinHelpNoStick, "لم يظهر السؤال بعد دقيقة؟ أخرج الفلاش وركّبه بعد خمس ثوانٍ، أو جرّب فلاشاً آخر."},
    {Str::PinHelpNoName, "ليس في الفلاش مجلد بهذا الاسم. تأكّد من الاسم، وأن المجلد ليس داخل مجلد آخر، ثم أخرجه وركّبه بعد خمس ثوانٍ."},
    {Str::PinHelpFound, "الفلاش جاهز. أخرجه وركّبه بعد خمس ثوانٍ ليظهر السؤال."},

    {Str::MosqueName, "اسم المسجد"},
    {Str::Logo, "شعار المسجد"},
    {Str::LogoChoose, "اختيار شعار (صورة)"},
    {Str::LogoRemove, "إزالة الشعار"},
    {Str::LogoSet, "مضبوط"},
    {Str::LogoNotSet, "غير مضبوط"},
    {Str::Imam, "اسم الإمام"},
    {Str::ImamList, "قائمة الأئمة"},
    {Str::ImamAdd, "إضافة إمام"},
    {Str::ImamNone, "بدون"},
    {Str::ImamRemoveTitle, "حذف إمام"},
    {Str::ImamRemoveText, "هل تريد حذف «%1» من القائمة؟"},
    {Str::ImamRemoveYes, "نعم، حذف"},
    {Str::ImamListEmpty, "القائمة فارغة"},
    {Str::ImamListFooter, "اضغط على اسم لحذفه من القائمة"},
    {Str::ImamListFull, "القائمة ممتلئة. احذف اسماً ثم أضف الاسم الجديد."},
    {Str::Clock, "نظام عرض الساعة"},
    {Str::Clock12, "١٢ ساعة (ص / م)"},
    {Str::Clock24, "٢٤ ساعة"},
    {Str::TextSize, "حجم الخط"},
    {Str::TextNormal, "عادي"},
    {Str::TextLarge, "كبير"},
    {Str::TextXLarge, "كبير جداً"},
    {Str::Occasion, "وضع المناسبة"},
    {Str::OccAuto, "تلقائي"},
    {Str::OccNormal, "عادي"},
    {Str::OccShahadah, "شهادة"},
    {Str::OccWiladah, "ولادة"},
    {Str::OccEid, "عيد"},
    {Str::Banner, "شريط الإعلان"},
    {Str::BannerText, "نص الإعلان"},
    {Str::BannerNotShown, "لا يظهر على الشاشة الآن"},   // in the row, in place of the text, while a stored text is switched off
    {Str::BannerHide, "إخفاء الإعلان تلقائياً"},
    {Str::BannerHideNever, "لا يُخفى"},
    {Str::BannerHide30s, "بعد ٣٠ ثانية"},
    {Str::BannerHide1m, "بعد دقيقة"},
    {Str::BannerHide2m, "بعد دقيقتين"},
    {Str::BannerHide5m, "بعد ٥ دقائق"},
    {Str::BannerHide10m, "بعد ١٠ دقائق"},
    {Str::BannerHide30m, "بعد ٣٠ دقيقة"},
    {Str::BannerHide1h, "بعد ساعة"},
    {Str::TextNone, "لا شيء"},

    {Str::Method, "طريقة الحساب"},
    {Str::Calendar, "التقويم الهجري"},
    {Str::CalJafari, "الجعفري"},
    {Str::CalUmmAlQura, "أم القرى"},
    {Str::CalCivil, "المدني (الحسابي)"},
    {Str::HijriCorrection, "تصحيح الشهر الهجري الحالي"},
    {Str::HijriNone, "بدون تصحيح"},
    {Str::HijriEarlier, "اليوم الهجري أقل بيوم"},
    {Str::HijriLater, "اليوم الهجري أكثر بيوم"},
    {Str::HijriHint, "يُستعمل عند اختلاف رؤية الهلال عن التقويم"},
    {Str::Adjust, "تعديل أوقات الصلاة (بالدقائق)"},
    {Str::AdjustHint, "اليسار يزيد الدقائق واليمين ينقصها"},
    {Str::Fajr, prayer::names::kFajr.ar},
    {Str::Sunrise, prayer::names::kSunrise.ar},
    {Str::Dhuhr, prayer::names::kDhuhr.ar},
    {Str::Asr, prayer::names::kAsr.ar},
    {Str::Maghrib, prayer::names::kMaghrib.ar},
    {Str::Isha, prayer::names::kIsha.ar},
    {Str::MaghribPivot, "احتساب المناسبات من المغرب إلى المغرب"},
    {Str::Minutes, "دقيقة"},

    {Str::LocName, "اسم الموقع"},
    {Str::LocCoords, "الإحداثيات"},
    {Str::LocZone, "المنطقة الزمنية"},
    {Str::LocPick, "اختيار مدينة أو إدخال إحداثيات"},
    {Str::LocDefaultWarning, "الموقع الحالي افتراضي — اختر موقع مسجدك"},
    {Str::LocHint, "تحدد المدينة أوقات الصلاة والمنطقة الزمنية"},
    {Str::LocDone, "تم حفظ الموقع"},

    {Str::Features, "الميزات"},
    {Str::AutoContent, "إظهار بطاقة دعاء اليوم في المكتبة"},
    {Str::ConfigBackup, "النسخ الاحتياطي للإعدادات"},
    {Str::PinHeader, "الرقم السري"},
    {Str::PinStatus, "الحالة"},
    {Str::PinOn, "مفعّل"},
    {Str::PinOff, "غير مفعّل"},
    {Str::PinUnavailable, "غير متاح الآن"},
    {Str::PinSetAction, "تعيين الرقم السري"},
    {Str::PinChangeAction, "تغيير الرقم السري"},
    {Str::PinClearAction, "إزالة الرقم السري"},
    {Str::PinHint, "الرقم السري يمنع فتح الإعدادات وإيقاف التطبيق وإقران الجوالات"},
    {Str::SupportContact, "الدعم (رقم أو اسم)"},
    {Str::DevicesHeader, "الجوالات المقترنة"},
    {Str::DevicesNone, "لا توجد جوالات مقترنة"},
    {Str::DeviceConnected, "متصل الآن"},
    {Str::DeviceLastSeen, "آخر اتصال: %1"},
    {Str::RevokeTitle, "إلغاء الإقران"},
    {Str::RevokeText, "هل تريد إلغاء إقران «%1»؟ لن يستطيع التحكم حتى تقرنه من جديد."},
    {Str::RevokeYes, "نعم، إلغاء الإقران"},
    {Str::RevokeDone, "أُلغي إقران الجوال «%1»"},
    {Str::UndoHeader, "آخر التغييرات"},
    {Str::UndoNone, "لا توجد تغييرات للتراجع عنها"},
    {Str::UndoLast, "تراجع عن آخر تغيير"},
    {Str::UndoToast, "تم الحفظ"},
    {Str::UndoToastAction, "تراجع"},
    {Str::UndoToastHint, "أو اختر «%1» في قسم «%2»."},
    {Str::UndoDone, "تم التراجع عن التغيير"},
    {Str::BackupHeader, "النسخ الاحتياطي"},
    {Str::BackupOffNote, "النسخ الاحتياطي للإعدادات معطّل. فعّله أعلاه ليعمل الزران التاليان."},   // UX-D24: the one reason for the two greyed buttons
    {Str::Export, "حفظ الإعدادات والأدعية المضافة في ملف"},
    {Str::Import, "استعادة الإعدادات والأدعية من ملف"},
    {Str::ImportTitle, "استعادة الإعدادات"},
    {Str::ImportText, "ستحلّ محتويات الملف محلّ الإعدادات الحالية، والأدعية المضافة، والمفضّلة. هل تريد المتابعة؟"},
    {Str::ImportYes, "نعم، استعادة"},
    {Str::ExportDone, "تم حفظ الإعدادات والأدعية المضافة في الملف %1"},
    {Str::ImportDone, "تمت استعادة الإعدادات"},
    {Str::ImportInvalid, "الملف ليس نسخة احتياطية صالحة"},
    {Str::ImportCutShort, "النسخة الاحتياطية ناقصة"},   // M5, ruling 824(c): a backup of the app's own that was cut short
    {Str::ImportNewer, "الملف من إصدار أحدث من التطبيق"},
    {Str::ImportOld, "الملف من إصدار أقدم ولا يمكن استعادته"},
    {Str::ImportTooBig, "حجم الملف كبير جداً"},
    {Str::ImportNoTables, "تعذّر قراءة ملف التطبيق القديم، فجداول المدن غير موجودة في هذا التثبيت"},
    {Str::ImportDoneNotes, "تمت الاستعادة، وبعض القيم لم تنتقل كما هي، فراجع الإعدادات"},
    {Str::ImportWriteFirst, "تعذّر تسجيل بدء الاستعادة، فلم تتغيّر البيانات"},
    {Str::RestoreIncomplete, "الاستعادة لم تكتمل. أعدها من الإعدادات (F3) وسيزول التنبيه بنجاحها"},
    {Str::DiagHeader, "التشخيص"},
    {Str::DiagExport, "حفظ ملفات التشخيص على الفلاش"},
    {Str::DiagText, "ملفات تساعد الدعم ولا تحتوي الرقم السري"},
    {Str::DiagDone, "تم حفظ ملفات التشخيص في %1"},
    {Str::UpdHeader, "تحديث التطبيق"},
    {Str::UpdAuto, "تحديث التطبيق تلقائياً"},
    {Str::UpdVersion, "الإصدار الحالي: %1"},
    {Str::UpdDisabled, "التحديث غير مُعدّ على هذا الجهاز"},
    {Str::UpdIdle, "لم يُفحص بعد"},
    {Str::UpdChecking, "جاري الفحص"},
    {Str::UpdUpToDate, "التطبيق محدّث"},
    {Str::UpdFailedHere, "لم ينجح الإصدار %1 على هذا الجهاز. التطبيق يعمل كما هو. انتظر التحديث القادم."},
    {Str::UpdDownloading, "جاري تحميل التحديث %1٪"},
    {Str::UpdReady, "التحديث %1 جاهز، ويُثبَّت في وقت هادئ"},
    {Str::UpdReadyAsked, "التحديث %1 جاهز"},   // the line below says when (ruling 757)
    {Str::UpdReadyHeld, "التحديث %1 جاهز، لكنه لا يُثبَّت وحده"},
    {Str::UpdHeldUnset, "وقت الجهاز غير مضبوط. اضبطه من «الوقت»، أو اضغط الزر أدناه في غير وقت الصلاة."},
    {Str::UpdHeldLost, "الوقت المعروض الآن لا يبقى بعد إعادة التشغيل. صحّح التاريخ والوقت في ويندوز، أو اضغط الزر أدناه ثم اضبط الوقت من جديد."},
    {Str::UpdHeldAutoOff, "«%1» %2. اضغط الزر أدناه لتثبيته."},   // the switch's own label and the word it shows
    {Str::UpdFailed, "تعذّر فحص التحديث"},
    {Str::UpdOffline, "لا يوجد اتصال بالإنترنت الآن. التطبيق يعمل كما هو، وسيفحص التحديث مرة أخرى من نفسه."},
    {Str::UpdCheckNow, "افحص الآن"},
    {Str::UpdInstallNow, "تثبيت التحديث الآن"},
    {Str::UpdWaitSettings, "أغلق الإعدادات ليبدأ التثبيت خلال دقيقة. تتوقف الشاشة نحو دقيقة."},
    {Str::UpdWaitPrayer, "يُثبَّت التحديث بعد الصلاة. أغلق الإعدادات."},
    {Str::On, "مفعّل"},
    {Str::Off, "معطّل"},
    {Str::SettingsKeysHint, "اضغط %1 لعرض الأزرار المتاحة في هذه الشاشة"},

    {Str::FlowCurrentTitle, "الرقم السري الحالي"},
    {Str::FlowCurrentText, "أدخل الرقم السري الحالي"},
    {Str::FlowNewTitle, "رقم سري جديد"},
    {Str::FlowNewText, "أدخل رقماً سرياً جديداً من ٤ إلى ٨ أرقام"},
    {Str::FlowConfirmTitle, "تأكيد الرقم السري"},
    {Str::FlowConfirmText, "أعد إدخال الرقم السري الجديد"},
    {Str::FlowMismatch, "الرقمان غير متطابقين، حاول مرة أخرى"},
    {Str::FlowSetDone, "تم حفظ الرقم السري"},
    {Str::FlowChangedDone, "تم تغيير الرقم السري"},
    {Str::FlowClearedDone, "تمت إزالة الرقم السري"},
    {Str::FlowClearTitle, "إزالة الرقم السري"},
    {Str::FlowClearText, "أدخل الرقم السري الحالي لإزالته"},
    {Str::FlowSetTitle, "تعيين الرقم السري"},

    {Str::FcTitleImport, "اختر ملف الإعدادات"},
    {Str::FcTitleLogo, "اختر صورة الشعار"},
    {Str::FcTitleFolderExport, "اختر مجلداً لحفظ الإعدادات"},
    {Str::FcTitleFolderDiag, "اختر فلاشاً أو مجلداً"},
    {Str::FcUseFolder, "حفظ في هذا المجلد"},
    {Str::FcParent, "المجلد الأعلى"},
    {Str::FcRoots, "أجهزة التخزين"},
    {Str::FcEmpty, "لا توجد ملفات مناسبة هنا"},
    {Str::FcFolder, "مجلد"},
    {Str::FcNoRoots, "لم يُعثر على فلاش أو قرص"},
    {Str::LogoNotPng, "الملف ليس صورة شعار صالحة"},
    {Str::LogoTooBig, "حجم الصورة يتجاوز ٢ ميجا — اختر صورة أصغر"},
    {Str::LogoSaved, "تم حفظ الشعار"},
    {Str::LogoRemoved, "تمت إزالة الشعار"},

    {Str::TimeTitle, "ضبط الوقت من الجوال"},
    {Str::TimeText, "الجوال «%1» يقترح تصحيح الوقت"},
    {Str::TimeNow, "الوقت الحالي"},
    {Str::TimeProposed, "الوقت المقترح"},
    {Str::TimeApply, "نعم، اضبط الوقت"},
    {Str::TimeDecline, "لا، اترك الوقت"},
    {Str::TimeApplied, "تم ضبط الوقت"},
    {Str::TimeDiffBehind, "وقت الشاشة متأخر عن الجوال بمقدار %1"},
    {Str::TimeDiffAhead, "وقت الشاشة متقدم عن الجوال بمقدار %1"},
    {Str::TimeLeft, "تنتهي المهلة بعد %1"},
    {Str::TimeLeftNow, "تنتهي المهلة الآن"},
    {Str::TimeAckTitle, "تأكيد وقت الشاشة"},
    {Str::TimeAckText, "صاحب الجوال «%1» يقول إن وقت الشاشة صحيح. أتوافق؟"},
    {Str::TimeAckApply, "نعم، الوقت صحيح"},
    {Str::TimeAckApplied, "تم تأكيد الوقت"},
    {Str::TimeAckExpired, "تغيّر الوقت أو انتهت المهلة قبل أن توافق. أرسل الوقت من الجوال مرة أخرى بعد %1."},
    {Str::TimeProposalLapsed, "انتهت مهلة اقتراح الجوال قبل أن تجيب، فلم يُطبَّق. أرسل الاقتراح من الجوال مرة أخرى بعد %1."},
    {Str::TimeProposalGone, "لم يعد اقتراح الجوال قائماً، فلم يُطبَّق."},

    {Str::TimeTabHeader, "تاريخ هذا الجهاز ووقته"},
    {Str::TimeQuestion, "هل التاريخ والوقت المعروضان أعلاه صحيحان؟ إن لم يكونا صحيحين فاضغط السهم للأسفل لتقرأ طريقة تصحيحهما."},
    {Str::TimeYes, "نعم، صحيحان"},
    {Str::TimeConfirmedToast, "تم تأكيد التاريخ والوقت"},
    {Str::TimeFixHeader, "إن كانا خاطئين"},
    {Str::TimeWarnOld, "التاريخ المعروض قديم أو غير صحيح. أوقات الصلاة تظهر بعد ضبط وقت الجهاز."},
    {Str::TimeWarnZone, "المنطقة الزمنية في ويندوز تختلف عن منطقة المسجد، وقد يظهر الوقت بفارق ساعات"},
    {Str::TimeNoSource, "ساعة التطبيق غير متاحة الآن"},
    {Str::TimeAm, "ص"},
    {Str::TimePm, "م"},
    {Str::TimeNo, "لا، غير صحيحين"},
    {Str::TimeQuestionSuspect, "هل التاريخ والوقت أعلاه صحيحان؟ قارنهما بوقت جوال."},
    {Str::TimeStillOld, "هذا التاريخ أقدم من إصدار التطبيق فلا يمكن أن يكون صحيحاً. صحّحه أولاً"},
    {Str::TimeStillZone, "المنطقة الزمنية في ويندوز ما زالت تختلف عن منطقة المسجد"},
    {Str::TimeStillWarn, "ما زال هناك تنبيه عن الوقت. اقرأ السطر أعلاه"},
    {Str::TimeWarnDoubt, "الوقت غير مؤكد، وأوقات الصلاة قد تكون خاطئة"},
    {Str::TimeZoneChanged, "أصبحت المنطقة الزمنية في ويندوز كمنطقة المسجد، فتغيّر الوقت."},
    {Str::TimeBeforeChange, "كان الوقت قبل التغيير %1 وهو الآن %2. إن كان الوقت السابق صحيحاً فصحّح الوقت في ويندوز."},
    {Str::TimeWhich, "أيّ الوقتين صحيح؟"},
    {Str::TimeCapWall, "وقت الشاشة"},
    {Str::TimeCapWindows, "وقت ويندوز"},
    {Str::TimeKeepWall, "وقت الشاشة صحيح"},
    {Str::TimeTakeWindows, "وقت ويندوز صحيح"},
    {Str::TimeNeither, "كلاهما خاطئ"},
    // the same answers without their last word, for the one-row form where the long ones do not fit (ruling 706 b); the question above is «أيّ الوقتين صحيح؟»
    {Str::TimeKeepWallShort, "وقت الشاشة"},
    {Str::TimeTakeWindowsShort, "وقت ويندوز"},
    // the zone warning in its one-line name, while a time question is open (ruling 706 c); its step stays below the view
    {Str::TimeWarnZoneShort, "المنطقة الزمنية في ويندوز مختلفة"},
    {Str::TimeWarnZoneShorter, "المنطقة الزمنية مختلفة"},   // only where the line above does not fit on one line (measured when painted, as the short answers are)
    // the wait after a lapsed question, said in words where it is ten minutes (feature.cpp derives which wait applies from core's constants)
    {Str::TimeTenMinutes, "عشر دقائق"},
    {Str::TimeMoved, "تغيّرت الشاشة قبل لحظات. اقرأ الوقت مرة أخرى ثم اختر."},   // wherever the guard refuses a press (ruling 734): one sentence
    {Str::TimeStepPhone, "من جوال مقترن: افتح صفحة الجوال، واضغط «اقتراح وقت هذا الجوال»، ثم وافق على الاقتراح هنا."},
    {Str::TimeStepZone, "لتصحيح المنطقة الزمنية: افتح ضبط التاريخ والوقت، ثم غيّر المنطقة الزمنية إلى منطقة المسجد."},
    {Str::TimeOpen, "افتح ضبط التاريخ والوقت في ويندوز"},
    {Str::TimeOpenNote, "إن لم تفتح النافذة فاضغط زر ويندوز في لوحة المفاتيح، واكتب «التاريخ والوقت»، واضغط زر الإدخال (Enter). وقد يطلب ويندوز «نعم» أو كلمة سر المدير."},
    {Str::TimeOpenFailed, "تعذّر فتح ضبط التاريخ والوقت. افتحه كما هو مكتوب تحت الزر."},
    {Str::TimeThenYes, "بعد التصحيح ارجع إلى هنا واضغط «نعم، صحيحان»."},
    {Str::TimeThenChoose, "بعد التصحيح ارجع إلى هنا واختر الوقت الصحيح."},
    {Str::TimeBattery, "قد تكون بطارية ساعة الجهاز فارغة، ويلزم تغييرها."},   // whom to call stands under it (time.contact)
    {Str::TimePair, "إقران الجوال"},   // the menu's name of the screen it opens; in place of the phone step while no phone is paired (1.0.6, E-5)
    {Str::CalcHeader, "تفاصيل الحساب"},
    {Str::FajrAngle, "زاوية الفجر الفلكي"},

    {Str::DiagLastGoodConfig, "النسخة الاحتياطية الثانية للإعدادات لا تُحدَّث الآن، لكن إعداداتك محفوظة"},
    {Str::DiagLastGoodCustom, "النسخة الاحتياطية الثانية للأدعية المضافة لا تُحدَّث الآن، لكنها محفوظة"},

    {Str::ErrLocked, "الإعدادات مُقفلة"},
    {Str::ErrSave, "تعذّر حفظ التغيير"},
    {Str::ErrTooLong, "النص طويل جداً"},
    {Str::ErrFile, "تعذّر قراءة الملف أو كتابته"},
    {Str::ErrClock, "تعذّر تأكيد الوقت"},
    {Str::ErrLockedHint, "أغلق الإعدادات ثم افتحها من جديد وأدخل الرقم السري."},
    {Str::ErrSaveHint, "إعداداتك كما هي. حاول مرة أخرى، وإن تكرّر ذلك فأعد تشغيل التطبيق."},
    {Str::ErrFileHint, "تأكّد أن الملف أو المجلد موجود، وأن الفلاش أو القرص فيه مساحة، ثم حاول مرة أخرى."},
    {Str::ErrClockHint, "أعد تشغيل التطبيق ثم حاول مرة أخرى."},
    {Str::ImportInvalidHint, "اختر ملف النسخة الاحتياطية الذي حفظه التطبيق نفسه."},
    {Str::ImportCutShortHint, "ربما انقطع حفظها. اختر نسخة أخرى."},
    {Str::ImportNewerHint, "ثبّت أحدث إصدار من التطبيق ثم حاول مرة أخرى."},
    {Str::ImportOldHint, "اختر نسخة احتياطية أحدث، أو اضبط الإعدادات من جديد."},
    {Str::ImportTooBigHint, "اختر ملفاً أصغر، أو ملف النسخة الاحتياطية الذي حفظه التطبيق نفسه."},
    {Str::LogoNotPngHint, "اختر صورة شعار أخرى."},
    {Str::ImportNoTablesHint, "إعداداتك كما هي."},
    {Str::ImportWriteFirstHint, "حاول مرة أخرى، ولو تكرّر فتأكّد من وجود مساحة على القرص."},

    {Str::KeyUp, "الصف السابق"},
    {Str::KeyDown, "الصف التالي"},
    {Str::KeyMore, "زيادة الدقائق، أو فتح قائمة الصف"},
    {Str::KeyLess, "إنقاص الدقائق، أو فتح قائمة الصف"},
    {Str::KeyActivate, "فتح الصف أو تنفيذ الإجراء"},
    {Str::KeyNextTab, "القسم التالي"},
    {Str::KeyPrevTab, "القسم السابق"},
    {Str::KeyFirst, "أول الصفوف"},
    {Str::KeyLast, "آخر الصفوف"},
    {Str::TypeHint, "للتبديل إلى العربية اضغط زر البديل (Alt) مع زر التحويل (Shift)."},
    {Str::TypeHintLatin, "الحروف الظاهرة إنجليزية. اضغط زر البديل (Alt) مع زر التحويل (Shift)."},
    {Str::PhoneHintConnected, "يمكنك أيضاً كتابة الإعلان من الجوال: صفحة الجوال ثم «الإعدادات» ثم «شريط الإعلان»."},
    {Str::PhoneHintNone, "لكتابة الإعلان من الجوال أقرن جوالاً أولاً: «القائمة» ثم «إقران الجوال»."},
    {Str::PhoneHintOffline, "لا جوال متصل الآن. وصّل الجوال بنفس الواي فاي ثم افتح صفحة الجوال."},
    {Str::LimitReached, "وصلت إلى الحد الأقصى للنص. احذف شيئاً لتكتب غيره."},
    {Str::TextBadChars, "في النص رموز غير مقبولة. احذفها أو اكتب النص من جديد."},
    {Str::TextNoLetter, "اكتب حرفاً أو رقماً واحداً على الأقل."},
    {Str::NameEmpty, "اكتب اسم المسجد، أو اضغط «إلغاء»."},
    {Str::TextChanged, "تغيّر هذا النص من جوال أثناء كتابتك. اضغط «حفظ» مرة ثانية لتستبدله، أو «إلغاء»."},
    {Str::UpdHeldNotHere, "فُتح التطبيق بغير اختصاره، فلا يُثبَّت التحديث. أغلق التطبيق وافتحه من اختصاره."},   // ruling 855 Q8
    {Str::TimeSetOpen, "اضبط التاريخ والوقت هنا"},
    {Str::TimeSetTitle, "ضبط التاريخ والوقت"},
    {Str::TimeSetDay, "اليوم"},
    {Str::TimeSetMonth, "الشهر"},
    {Str::TimeSetYear, "السنة"},
    {Str::TimeSetHour, "الساعة"},
    {Str::TimeSetMinute, "الدقيقة"},
    {Str::TimeSetAm, "صباحاً"},
    {Str::TimeSetPm, "مساءً"},
    {Str::TimeSetOlder, "هذا الوقت أقدم من آخر وقت عرفته الشاشة. تأكّد من التاريخ."},
    {Str::TimeSetThisRun, "يلزم ضبط الوقت من جديد بعد كل انقطاع للكهرباء إلى أن تُغيَّر بطارية ساعة الجهاز."},
    {Str::TimeSetNoDate, "هذا الشهر ليس فيه هذا اليوم. اختر اليوم من جديد."},
    {Str::TimeSetNoHour, "هذه الساعة غير موجودة في هذا التاريخ، لأن الساعة تُقدَّم فيه. اختر ساعة بعدها."},
    {Str::TimeSetBeforeBuild, "هذا التاريخ أقدم من إصدار التطبيق فلا يمكن أن يكون صحيحاً. اختر التاريخ من جديد."},
    {Str::TimeSetVoid, "مضى وقت على ما اخترته، أو تغيّر وقت الجهاز. اقرأ التاريخ والوقت في «الوقت»، وإن كانا خاطئين فاضبطهما من جديد."},
    {Str::TimeSetEmpty, "أكمل التاريخ والوقت أولاً، ثم اضغط «التالي»."},
};

constexpr int kEntries = static_cast<int>(sizeof(kTable) / sizeof(kTable[0]));

}  // namespace

QString weekdayName(int weekday0) {
    static const char* const k[7] = {"الأحد", "الاثنين", "الثلاثاء", "الأربعاء", "الخميس", "الجمعة", "السبت"};
    return QString::fromUtf8(k[weekday0 < 0 ? 0 : weekday0 > 6 ? 6 : weekday0]);
}

QString monthName(int month1) {
    // ONE list of month names on the wall (D16, G40): the Gulf names the wall's own date line says (يناير ... ديسمبر), not a second list here.
    return wall::strings::gregorianMonthName(month1 < 1 ? 1 : month1 > 12 ? 12 : month1);
}

QString durationText(std::int64_t ms) {
    // the two largest non-zero units of the difference, rounded to the minute: «٣ ساعات و ١٠ دقائق», «ساعتين», «يومين و ٣ ساعات»
    const std::int64_t totalMin = (std::max<std::int64_t>(0, ms) + 30000) / 60000;
    const std::int64_t d = totalMin / 1440, h = (totalMin % 1440) / 60, m = totalMin % 60;
    QStringList parts;
    if (d > 0) {
        parts << countedUnit(Unit::Day, d);
        if (h > 0) parts << countedUnit(Unit::Hour, h);
    } else if (h > 0) {
        parts << countedUnit(Unit::Hour, h);
        if (m > 0) parts << countedUnit(Unit::Minute, m);
    } else {
        parts << countedUnit(Unit::Minute, std::max<std::int64_t>(1, m));
    }
    return parts.size() == 2 ? common::joinedCounts(parts.at(0), parts.at(1)) : parts.value(0);
}

QString str(Str id) {
    const int i = static_cast<int>(id);
    if (i < 0 || i >= kEntries || kTable[i].id != id) return QString();  // a table out of order shows nothing, and the test fails
    return QString::fromUtf8(kTable[i].utf8);
}

int stringCount() { return kEntries; }
Str stringIdAt(int index) { return kTable[index].id; }

QStringList allStrings() {
    QStringList out;
    for (int i = 0; i < kEntries; ++i) {
        QString s = QString::fromUtf8(kTable[i].utf8);
        s.replace(QStringLiteral("%1"), mithnah::text::toArabicIndic(QStringLiteral("10")));
        s.replace(QStringLiteral("%2"), mithnah::text::toArabicIndic(QStringLiteral("20")));
        out << s;
    }
    for (const Unit u : {Unit::Day, Unit::Hour, Unit::Minute, Unit::Second})
        for (const int n : {1, 2, 3, 11}) out << countedUnit(u, n);
    for (int d = 0; d < 7; ++d) out << weekdayName(d);
    for (int m = 1; m <= 12; ++m) out << monthName(m);
    return out;
}

}  // namespace mithnah::settings
