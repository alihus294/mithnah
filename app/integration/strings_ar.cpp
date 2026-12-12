#include "integration/strings_ar.h"

namespace mithnah::integration::strings {

QString restoreNotice() { return QStringLiteral("قد تكون إعدادات المسجد قديمة أو ناقصة. راجع المدينة وأوقات الصلاة — اضغط F3"); }
QString importedTitle() { return QStringLiteral("نُقلت إعداداتك من النسخة السابقة"); }
QString importedHintAllFine() { return QStringLiteral("يمكنك مراجعتها من الإعدادات."); }

QStringList all() { return {restoreNotice(), importedTitle(), importedHintAllFine()}; }

}  // namespace mithnah::integration::strings
