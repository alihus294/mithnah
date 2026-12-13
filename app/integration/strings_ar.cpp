#include "integration/strings_ar.h"

namespace mithnah::integration::strings {

QString importedTitle() { return QStringLiteral("نُقلت إعداداتك من النسخة السابقة"); }
QString importedHintAllFine() { return QStringLiteral("يمكنك مراجعتها من الإعدادات."); }
QString evictedTitle(const QString& deviceName) { return QStringLiteral("أُلغي اقتران الجوال «%1»").arg(deviceName); }
QString evictedHint() { return QStringLiteral("بلغ عدد الجوالات المقترنة حدّه، فحلّ الجوال الجديد محلّ الأقل استخدامًا. يمكن إقرانه من جديد."); }

QStringList all() { return {importedTitle(), importedHintAllFine(), evictedTitle(QString()), evictedHint()}; }

}  // namespace mithnah::integration::strings
